#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <mutex>

/**
    Owns the single process-wide CEF instance.

    Closing and reopening the plugin window in REAPER must never tear CEF down
    and start it again: Chromium only supports one CefInitialize/CefShutdown
    cycle per process, and shutting down from inside a DAW's editor lifecycle is
    a well known source of crashes. The manager therefore initialises CEF lazily
    on the first acquire(), keeps it alive for the remainder of the process, and
    uses a thread-safe reference count to know how many editors are using it.
*/
class CefRuntimeManager
{
public:
    static CefRuntimeManager& getInstance();

    /** Initialises CEF if needed and increments the user count.
        Must be called from the message/UI thread. Returns false on failure.
    */
    bool acquire();

    /** Decrements the user count. CEF itself intentionally stays initialised. */
    void release();

    bool isInitialised() const noexcept { return initialised.load (std::memory_order_acquire); }
    int getReferenceCount() const noexcept { return refCount.load (std::memory_order_acquire); }

    /** Folder containing libcef.dll, the helper exe and the .pak files. */
    juce::File getRuntimeDirectory() const;

    /** Per-user folder holding the Chromium cache, cookies and cef_debug.log. */
    juce::File getCacheDirectory() const;

    /** Address of a page inside the bundled uBlock Lite extension, for example
        "dashboard.html", or an empty string when the extension is not bundled.
    */
    juce::String getUblockLitePageUrl (const juce::String& page) const;

    static constexpr const char* defaultUrl = "https://google.com";

private:
    CefRuntimeManager() = default;
    ~CefRuntimeManager() = default;

    bool initialiseOnCallingThread();
    juce::File resolveRuntimeDirectory() const;

    mutable std::mutex mutex;
    std::atomic<int> refCount { 0 };
    std::atomic<bool> initialised { false };
    bool initialisationFailed = false;
    juce::File runtimeDirectory;
    juce::File cacheDirectory;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CefRuntimeManager)
};
