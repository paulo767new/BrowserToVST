#include "CefRuntimeManager.h"

#include "CefIncludes.h"

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <string>

namespace
{
    // Kept alive for the whole process: CEF must never be unloaded while the
    // DAW is still running.
    HMODULE chromeElfHandle = nullptr;
    HMODULE libcefHandle = nullptr;
    CefRefPtr<CefApp> cefAppInstance;

    constexpr const char* cacheFolderName = "BrowserToVST";

    /** Unpacked uBlock Lite in the bundle, resolved before CefInitialize so the
        extension can be passed on the Chromium command line.
    */
    juce::File extensionDirectory;

    /** Absolute folder of the .vst3 module itself (NOT the host executable). */
    juce::File getModuleDirectory()
    {
        HMODULE module = nullptr;

        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                  | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR> (&getModuleDirectory),
                                &module) == 0)
            return {};

        wchar_t path[4096] = {};

        if (GetModuleFileNameW (module, path, (DWORD) std::size (path)) == 0)
            return {};

        return juce::File (juce::String (path)).getParentDirectory();
    }

    void assignPath (cef_string_t& target, const juce::File& file)
    {
        const juce::String path (file.getFullPathName());
        CefString (&target).FromWString (std::wstring (path.toWideCharPointer()));
    }

    void appendUtf8 (cef_string_t& target, const juce::String& text)
    {
        CefString (&target).FromWString (std::wstring (text.toWideCharPointer()));
    }

    /** A CefApp whose only job is to reshape Chromium's command line. */
    class BrowserToVSTCefApp final : public CefApp,
                                  public CefBrowserProcessHandler
    {
    public:
        BrowserToVSTCefApp() = default;

        CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }

        void OnBeforeCommandLineProcessing (const CefString& processType,
                                            CefRefPtr<CefCommandLine> commandLine) override
        {
            juce::ignoreUnused (processType);

            if (commandLine == nullptr)
                return;

            // Songsterr starts playing on its own after a page load; do not make
            // the WebAudio graph wait for a user gesture.
            commandLine->AppendSwitchWithValue ("autoplay-policy", "no-user-gesture-required");

            // The audio output path is what breaks under REAPER + WASAPI
            // Exclusive Mode: Chromium would try to open a soundcard that the
            // DAW has locked exclusively, the AudioContext stays suspended and
            // Songsterr never renders a single PCM packet for us.
            //
            // --disable-audio-output keeps the whole WebAudio pipeline (decoding,
            // mixing, resampling, CefAudioHandler callbacks) running while never
            // touching the OS device. --use-fake-device-for-media-stream keeps
            // getUserMedia-based paths happy for the same reason.
            //
            // NOTE: AudioServiceOutOfProcess is deliberately left enabled.
            // Disabling it crashes modern Windows CEF builds during startup.
            commandLine->AppendSwitch ("disable-audio-output");
            commandLine->AppendSwitch ("use-fake-device-for-media-stream");

            // Plugin embedding: no first-run bubbles, no background throttling of
            // the renderer while the DAW window is in the background.
            commandLine->AppendSwitch ("disable-background-timer-throttling");
            commandLine->AppendSwitch ("disable-renderer-backgrounding");
            commandLine->AppendSwitch ("disable-backgrounding-occluded-windows");

            // Clicking back into REAPER makes Windows report the plugin window as
            // occluded. Chromium then marks the page hidden, which suspends media
            // and JS timers - Songsterr's transport keeps moving but the audio
            // stream dies. Native occlusion tracking is what feeds that state, so
            // switch it off together with background media suspension and the
            // intensive timer wake-up throttle.
            commandLine->AppendSwitch ("disable-background-media-suspend");
            commandLine->AppendSwitchWithValue ("disable-features",
                                               "CalculateNativeWinOcclusion,IntensiveWakeUpThrottling");

            // uBlock Lite (MV3). CEF 150 no longer exposes the extension API, so
            // the unpacked extension is handed to Chromium directly. Its blocking
            // lives in declarativeNetRequest static rulesets, which are installed
            // at the request-context level and therefore still apply to an
            // Alloy-style browser (the only style that delivers CefAudioHandler
            // callbacks).
            if (extensionDirectory != juce::File())
            {
                CefString extensionPath;
                extensionPath.FromWString (
                    std::wstring (extensionDirectory.getFullPathName().toWideCharPointer()));
                commandLine->AppendSwitchWithValue ("load-extension", extensionPath);
            }
        }

    private:
        IMPLEMENT_REFCOUNTING (BrowserToVSTCefApp);
        DISALLOW_COPY_AND_ASSIGN (BrowserToVSTCefApp);
    };
}

CefRuntimeManager& CefRuntimeManager::getInstance()
{
    static CefRuntimeManager manager;
    return manager;
}

juce::File CefRuntimeManager::getRuntimeDirectory() const
{
    const std::lock_guard<std::mutex> lock (mutex);
    return runtimeDirectory;
}

juce::File CefRuntimeManager::getCacheDirectory() const
{
    juce::File directory;

    {
        const std::lock_guard<std::mutex> lock (mutex);
        directory = cacheDirectory;
    }

    if (directory == juce::File())
        directory = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile (cacheFolderName);

    return directory;
}

juce::File CefRuntimeManager::resolveRuntimeDirectory() const
{
    // The CEF assets are resolved relative to the running executable first (as
    // required for hosts that unpack the plugin), then relative to the .vst3
    // module itself. In a DAW the "current executable" is reaper.exe, so the
    // module fallback is what actually finds the bundle - but checking the host
    // folder first keeps the plugin working for hosts that copy the runtime next
    // to their own binary.
    const auto executableDirectory =
        juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();

    const auto moduleDirectory = getModuleDirectory();

    const juce::File candidates[] = {
        executableDirectory,
        executableDirectory.getChildFile ("Contents").getChildFile ("x86_64-win"),
        moduleDirectory,
        moduleDirectory.getChildFile ("Contents").getChildFile ("x86_64-win")
    };

    for (const auto& candidate : candidates)
    {
        if (candidate == juce::File())
            continue;

        if (candidate.getChildFile ("libcef.dll").existsAsFile())
            return candidate;
    }

    return moduleDirectory;
}

bool CefRuntimeManager::acquire()
{
    const std::lock_guard<std::mutex> lock (mutex);

    if (initialisationFailed)
        return false;

    if (! initialised.load (std::memory_order_acquire))
    {
        if (! initialiseOnCallingThread())
        {
            initialisationFailed = true;
            return false;
        }

        initialised.store (true, std::memory_order_release);
    }

    refCount.fetch_add (1, std::memory_order_acq_rel);
    return true;
}

void CefRuntimeManager::release()
{
    const std::lock_guard<std::mutex> lock (mutex);

    const int remaining = refCount.fetch_sub (1, std::memory_order_acq_rel) - 1;

    if (remaining > 0)
        return;

    if (remaining < 0)
        refCount.store (0, std::memory_order_release);

    // CEF stays initialised on purpose. Chromium cannot be re-initialised after
    // CefShutdown, and REAPER destroys/recreates editors constantly; calling
    // CefShutdown here would crash on the next window open.
}

bool CefRuntimeManager::initialiseOnCallingThread()
{
    runtimeDirectory = resolveRuntimeDirectory();

    if (runtimeDirectory == juce::File()
        || ! runtimeDirectory.getChildFile ("libcef.dll").existsAsFile())
    {
        juce::Logger::writeToLog ("BrowserToVST: libcef.dll not found next to the plugin module.");
        return false;
    }

    cacheDirectory = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                         .getChildFile (cacheFolderName);

    if (! cacheDirectory.createDirectory())
    {
        juce::Logger::writeToLog ("BrowserToVST: could not create cache directory "
                                    + cacheDirectory.getFullPathName());
    }

    // chrome_elf.dll has to be resident before libcef.dll is loaded; it is
    // resolved from the bundle instead of the host executable's directory.
    const auto loadFromBundle = [this] (const juce::String& fileName) -> HMODULE
    {
        const auto path = runtimeDirectory.getChildFile (fileName).getFullPathName();

        if (! juce::File (path).existsAsFile())
            return nullptr;

        return LoadLibraryExW (path.toWideCharPointer(),
                               nullptr,
                               LOAD_WITH_ALTERED_SEARCH_PATH);
    };

    if (chromeElfHandle == nullptr)
        chromeElfHandle = loadFromBundle ("chrome_elf.dll");

    if (libcefHandle == nullptr)
    {
        libcefHandle = loadFromBundle ("libcef.dll");

        if (libcefHandle == nullptr)
        {
            juce::Logger::writeToLog ("BrowserToVST: LoadLibraryExW(libcef.dll) failed with error "
                                        + juce::String ((int) GetLastError()));
            return false;
        }
    }

    extensionDirectory = runtimeDirectory.getChildFile ("extensions")
                                          .getChildFile ("uBOLite");

    if (! extensionDirectory.getChildFile ("manifest.json").existsAsFile())
        extensionDirectory = juce::File();

    const auto helperExe = runtimeDirectory.getChildFile ("BrowserToVSTCefHelper.exe");
    const auto resourcesDir = runtimeDirectory;

    CefSettings settings;
    settings.no_sandbox = true;
    settings.multi_threaded_message_loop = true;
    settings.windowless_rendering_enabled = false;
    settings.persist_session_cookies = true;
    settings.log_severity = LOGSEVERITY_WARNING;

    assignPath (settings.browser_subprocess_path, helperExe);
    assignPath (settings.resources_dir_path, resourcesDir);
    assignPath (settings.locales_dir_path, resourcesDir.getChildFile ("locales"));
    assignPath (settings.cache_path, cacheDirectory);
    assignPath (settings.root_cache_path, cacheDirectory);
    assignPath (settings.log_file, cacheDirectory.getChildFile ("cef_debug.log"));

    // Chromium needs a writable profile folder; make sure it exists before init.
    cacheDirectory.createDirectory();

    cefAppInstance = new BrowserToVSTCefApp();

    CefMainArgs mainArgs (GetModuleHandleW (nullptr));

    if (! CefInitialize (mainArgs, settings, cefAppInstance, nullptr))
    {
        juce::Logger::writeToLog ("BrowserToVST: CefInitialize failed. See cef_debug.log in "
                                    + cacheDirectory.getFullPathName());
        cefAppInstance = nullptr;
        return false;
    }

    juce::Logger::writeToLog ("BrowserToVST: CEF initialised from "
                                + runtimeDirectory.getFullPathName());
    return true;
}

//==============================================================================
namespace
{
    juce::String normaliseExtensionPath (const juce::String& path)
    {
        return path.replaceCharacter ('/', '\\')
                   .trimCharactersAtEnd ("\\")
                   .toLowerCase();
    }

    /** Unpacked extensions are recorded in the Chromium profile with the path
        they were loaded from, which gives us the ID Chromium assigned them.
    */
    juce::String findRecordedExtensionId (const juce::File& cacheDirectory,
                                         const juce::File& extensionDir)
    {
        const auto target = normaliseExtensionPath (extensionDir.getFullPathName());

        const juce::File candidates[] = {
            cacheDirectory.getChildFile ("Default").getChildFile ("Preferences"),
            cacheDirectory.getChildFile ("Default").getChildFile ("Secure Preferences")
        };

        for (const auto& file : candidates)
        {
            if (! file.existsAsFile())
                continue;

            if (auto* root = juce::JSON::parse (file.loadFileAsString()).getDynamicObject())
            {
                auto* extensions = root->getProperty ("extensions").getDynamicObject();

                if (extensions == nullptr)
                    continue;

                auto* settings = extensions->getProperty ("settings").getDynamicObject();

                if (settings == nullptr)
                    continue;

                for (const auto& property : settings->getProperties())
                {
                    auto* entry = property.value.getDynamicObject();

                    if (entry == nullptr)
                        continue;

                    const auto recordedPath = entry->getProperty ("path").toString();

                    if (recordedPath.isNotEmpty()
                        && normaliseExtensionPath (recordedPath) == target)
                    {
                        const auto id = property.name.toString();

                        if (id.length() == 32)
                            return id;
                    }
                }
            }
        }

        return {};
    }

    /** Chromium derives the ID of a path-loaded extension from the absolute path
        it was loaded from: the first 16 bytes of its SHA-256, written as hex with
        0-9a-f mapped to a-p. Used until the profile records the extension.
    */
    juce::String computeUnpackedExtensionId (const juce::File& directory)
    {
        auto path = directory.getFullPathName().replaceCharacter ('/', '\\')
                                                .trimCharactersAtEnd ("\\");

        // Chromium uppercases the drive letter before hashing.
        if (path.length() > 1 && path[1] == ':')
            path = path.substring (0, 1).toUpperCase() + path.substring (1);

        const std::wstring nativePath (path.toWideCharPointer());

        // MSVC wchar_t is UTF-16, which is the byte form Chromium hashes.
        const juce::SHA256 hash (nativePath.data(), nativePath.size() * sizeof (wchar_t));
        const auto hex = hash.toHexString();

        juce::String id;

        for (int i = 0; i < 32; ++i)
        {
            const auto digit = hex[i];
            const int value = digit >= '0' && digit <= '9'
                                  ? digit - '0'
                                  : juce::CharacterFunctions::toLowerCase (digit) - 'a' + 10;

            id << (juce::juce_wchar) ('a' + juce::jlimit (0, 15, value));
        }

        return id;
    }
}

juce::String CefRuntimeManager::getUblockLitePageUrl (const juce::String& page) const
{
    if (extensionDirectory == juce::File() || page.isEmpty())
        return {};

    auto id = findRecordedExtensionId (getCacheDirectory(), extensionDirectory);

    if (id.isEmpty())
        id = computeUnpackedExtensionId (extensionDirectory);

    if (id.isEmpty())
        return {};

    return "chrome-extension://" + id + "/" + page;
}
