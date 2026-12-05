#include "CefBrowserHandler.h"
#include "CefRuntimeManager.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <string>
#include <utility>

namespace
{
    /** Runs a callable on the CEF UI thread. Every CefBrowserHost method that we
        touch has to run there; with multi_threaded_message_loop the CEF UI
        thread is not the DAW's message thread.
    */
    class UiThreadTask final : public CefTask
    {
    public:
        explicit UiThreadTask (std::function<void()> fnToRun) : fn (std::move (fnToRun)) {}

        void Execute() override
        {
            if (fn != nullptr)
                fn();
        }

    private:
        std::function<void()> fn;

        IMPLEMENT_REFCOUNTING (UiThreadTask);
        DISALLOW_COPY_AND_ASSIGN (UiThreadTask);
    };

    void runOnUiThread (std::function<void()> fn)
    {
        CefPostTask (TID_UI, new UiThreadTask (std::move (fn)));
    }

    juce::String toJuceString (const CefString& text)
    {
        return juce::String::fromUTF8 (text.ToString().c_str());
    }

    CefString toCefString (const juce::String& text)
    {
        CefString result;
        result.FromWString (std::wstring (text.toWideCharPointer()));
        return result;
    }
}

CefBrowserHandler::CefBrowserHandler (CefAudioSink& sinkToUse)
    : sink (&sinkToUse)
{
}

bool CefBrowserHandler::createBrowser (void* parentWindowHandle,
                                       const juce::String& initialUrl,
                                       juce::Rectangle<int> physicalBounds)
{
    if (parentWindowHandle == nullptr || closing.load (std::memory_order_acquire))
        return false;

    if (! CefRuntimeManager::getInstance().acquire())
        return false;

    runtimeHeld.store (true, std::memory_order_release);

    {
        const std::lock_guard<std::mutex> lock (boundsLock);
        lastBounds = CefRect (physicalBounds.getX(),
                              physicalBounds.getY(),
                              juce::jmax (1, physicalBounds.getWidth()),
                              juce::jmax (1, physicalBounds.getHeight()));
    }

    const auto url = initialUrl.isNotEmpty() ? initialUrl
                                             : juce::String (CefRuntimeManager::defaultUrl);

    runOnUiThread ([this, parentWindowHandle, url, physicalBounds]
    {
        createBrowserOnUiThread (reinterpret_cast<CefWindowHandle> (parentWindowHandle),
                                 CefRect (physicalBounds.getX(),
                                          physicalBounds.getY(),
                                          juce::jmax (1, physicalBounds.getWidth()),
                                          juce::jmax (1, physicalBounds.getHeight())),
                                 toCefString (url));
    });

    return true;
}

void CefBrowserHandler::createBrowserOnUiThread (CefWindowHandle parent, CefRect bounds, CefString url)
{
    if (browser != nullptr || closing.load (std::memory_order_acquire))
        return;

    CefWindowInfo windowInfo;
    windowInfo.SetAsChild (parent, bounds);

    // CefAudioHandler (the entire audio hijack) is only implemented for
    // Alloy-style browsers. SetAsChild leaves runtime_style at DEFAULT, which
    // resolves to the Chrome runtime, and Chrome style silently never calls
    // GetAudioParameters/OnAudioStreamPacket - the page plays, but no PCM is
    // ever delivered. Alloy style still renders into the same child HWND.
    windowInfo.runtime_style = CEF_RUNTIME_STYLE_ALLOY;

    CefBrowserSettings browserSettings;
    CefBrowserHost::CreateBrowser (windowInfo, this, url, browserSettings, nullptr, nullptr);
}

void CefBrowserHandler::setBrowserBounds (juce::Rectangle<int> physicalBounds)
{
    const CefRect rect (physicalBounds.getX(),
                        physicalBounds.getY(),
                        juce::jmax (1, physicalBounds.getWidth()),
                        juce::jmax (1, physicalBounds.getHeight()));

    {
        const std::lock_guard<std::mutex> lock (boundsLock);
        lastBounds = rect;
    }

    if (auto* hwnd = static_cast<HWND> (browserHwnd.load (std::memory_order_acquire)))
    {
        SetWindowPos (hwnd, nullptr,
                      rect.x, rect.y,
                      rect.width, rect.height,
                      SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void CefBrowserHandler::setBrowserVisible (bool shouldBeVisible)
{
    if (auto* hwnd = static_cast<HWND> (browserHwnd.load (std::memory_order_acquire)))
        ShowWindow (hwnd, shouldBeVisible ? SW_SHOWNA : SW_HIDE);
}

void CefBrowserHandler::shutDown()
{
    // Stop feeding the audio thread before the browser goes away, so a packet
    // arriving mid-teardown cannot touch a dangling sink.
    sink.store (nullptr, std::memory_order_release);
    closing.store (true, std::memory_order_release);

    if (auto* hwnd = static_cast<HWND> (browserHwnd.load (std::memory_order_acquire)))
        ShowWindow (hwnd, SW_HIDE);

    runOnUiThread ([this]
    {
        if (browser != nullptr)
            browser->GetHost()->CloseBrowser (true);
    });

    browserHwnd.store (nullptr, std::memory_order_release);

    if (runtimeHeld.exchange (false, std::memory_order_acq_rel))
        CefRuntimeManager::getInstance().release();
}

void CefBrowserHandler::focusBrowser()
{
    if (auto* hwnd = static_cast<HWND> (browserHwnd.load (std::memory_order_acquire)))
        SetFocus (hwnd);
}

void CefBrowserHandler::loadUrl (const juce::String& url)
{
    if (url.isEmpty())
        return;

    const auto cefUrl = toCefString (url);

    runOnUiThread ([this, cefUrl]
    {
        if (browser != nullptr)
            browser->GetMainFrame()->LoadURL (cefUrl);
    });
}

void CefBrowserHandler::goBack()
{
    runOnUiThread ([this]
    {
        if (browser != nullptr)
            browser->GoBack();
    });
}

void CefBrowserHandler::goForward()
{
    runOnUiThread ([this]
    {
        if (browser != nullptr)
            browser->GoForward();
    });
}

void CefBrowserHandler::reload()
{
    runOnUiThread ([this]
    {
        if (browser != nullptr)
            browser->Reload();
    });
}

void CefBrowserHandler::updateNavigationFlags()
{
    if (browser != nullptr)
    {
        canGoBackFlag.store (browser->CanGoBack(), std::memory_order_relaxed);
        canGoForwardFlag.store (browser->CanGoForward(), std::memory_order_relaxed);
    }
}

//==============================================================================
void CefBrowserHandler::OnAfterCreated (CefRefPtr<CefBrowser> newBrowser)
{
    browser = newBrowser;

    auto* hwnd = newBrowser != nullptr ? newBrowser->GetHost()->GetWindowHandle() : nullptr;
    browserHwnd.store (hwnd, std::memory_order_release);

    if (hwnd != nullptr)
    {
        CefRect bounds;
        {
            const std::lock_guard<std::mutex> lock (boundsLock);
            bounds = lastBounds;
        }

        if (bounds.width > 0 && bounds.height > 0)
        {
            SetWindowPos (hwnd, nullptr,
                          bounds.x, bounds.y, bounds.width, bounds.height,
                          SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    updateNavigationFlags();
}

bool CefBrowserHandler::DoClose (CefRefPtr<CefBrowser>)
{
    // The browser lives inside the plugin editor's child HWND; CEF may destroy
    // that window itself.
    return false;
}

void CefBrowserHandler::OnBeforeClose (CefRefPtr<CefBrowser>)
{
    browserHwnd.store (nullptr, std::memory_order_release);
    browser = nullptr;
    canGoBackFlag.store (false, std::memory_order_relaxed);
    canGoForwardFlag.store (false, std::memory_order_relaxed);
}

//==============================================================================
void CefBrowserHandler::OnAddressChange (CefRefPtr<CefBrowser>,
                                         CefRefPtr<CefFrame> frame,
                                         const CefString& url)
{
    if (frame == nullptr || ! frame->IsMain())
        return;

    if (auto* target = sink.load (std::memory_order_acquire))
        target->cefUrlChanged (toJuceString (url));

    updateNavigationFlags();
}

void CefBrowserHandler::OnLoadError (CefRefPtr<CefBrowser>,
                                     CefRefPtr<CefFrame> frame,
                                     ErrorCode errorCode,
                                     const CefString& errorText,
                                     const CefString& failedUrl)
{
    if (frame == nullptr || ! frame->IsMain() || errorCode == ERR_ABORTED)
        return;

    juce::Logger::writeToLog ("BrowserToVST: load failed (" + juce::String ((int) errorCode)
                                + ") for " + toJuceString (failedUrl)
                                + ": " + toJuceString (errorText));
}

void CefBrowserHandler::OnLoadEnd (CefRefPtr<CefBrowser> loadingBrowser,
                                   CefRefPtr<CefFrame> frame,
                                   int)
{
    if (frame != nullptr && frame->IsMain())
    {
        browser = loadingBrowser;
        updateNavigationFlags();
    }
}

//==============================================================================
bool CefBrowserHandler::GetAudioParameters (CefRefPtr<CefBrowser>,
                                            CefAudioParameters& params)
{
    // Stereo, at whatever rate the DAW is running. Chromium resamples its own
    // audio graph to this rate, so the FIFO in the processor normally runs
    // 1:1 with processBlock.
    params.channel_layout = CEF_CHANNEL_LAYOUT_STEREO;

    const double rate = hostSampleRate.load (std::memory_order_relaxed);

    if (rate >= 8000.0 && rate <= 384000.0)
        params.sample_rate = (int) std::lround (rate);

    return true;
}

void CefBrowserHandler::OnAudioStreamStarted (CefRefPtr<CefBrowser>,
                                              const CefAudioParameters& params,
                                              int channels)
{
    streamChannels.store (juce::jlimit (1, 2, channels), std::memory_order_relaxed);
    streamSampleRate.store (params.sample_rate > 0 ? (double) params.sample_rate
                                                   : hostSampleRate.load (std::memory_order_relaxed),
                            std::memory_order_relaxed);

    if (auto* target = sink.load (std::memory_order_acquire))
        target->cefStreamStarted (streamSampleRate.load (std::memory_order_relaxed),
                                  streamChannels.load (std::memory_order_relaxed));
}

void CefBrowserHandler::OnAudioStreamPacket (CefRefPtr<CefBrowser>,
                                             const float** data,
                                             int frames,
                                             int64_t)
{
    if (data == nullptr || frames <= 0)
        return;

    if (auto* target = sink.load (std::memory_order_acquire))
        target->cefAudioPacket (data,
                                streamChannels.load (std::memory_order_relaxed),
                                frames,
                                streamSampleRate.load (std::memory_order_relaxed));
}

void CefBrowserHandler::OnAudioStreamStopped (CefRefPtr<CefBrowser>)
{
    if (auto* target = sink.load (std::memory_order_acquire))
        target->cefStreamStopped();
}

void CefBrowserHandler::OnAudioStreamError (CefRefPtr<CefBrowser>, const CefString& message)
{
    juce::Logger::writeToLog ("BrowserToVST: CEF audio stream error: "
                                + toJuceString (message));

    if (auto* target = sink.load (std::memory_order_acquire))
        target->cefStreamStopped();
}
