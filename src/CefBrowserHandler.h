#pragma once

#include "CefIncludes.h"
#include "CefAudioSink.h"

#include <atomic>
#include <mutex>

#include <juce_graphics/juce_graphics.h>

/**
    CefClient implementation that owns the embedded browser window and hijacks
    Chromium's decoded audio stream.

    Windowed rendering (windowless_rendering_enabled = false) is used so that we
    get a real child HWND inside the plugin editor: mouse, keyboard, focus and
    IME all behave like a normal browser tab, and the SONGTSTER transport reacts
    to the spacebar without any custom input plumbing.
*/
class CefBrowserHandler final : public CefClient,
                                public CefLifeSpanHandler,
                                public CefDisplayHandler,
                                public CefLoadHandler,
                                public CefAudioHandler
{
public:
    explicit CefBrowserHandler (CefAudioSink& sinkToUse);

    /** Creates the browser asynchronously on the CEF UI thread.
        physicalBounds are in physical (HiDPI scaled) pixels relative to the
        parent window's client area.
    */
    bool createBrowser (void* parentWindowHandle,
                        const juce::String& initialUrl,
                        juce::Rectangle<int> physicalBounds);

    void setBrowserBounds (juce::Rectangle<int> physicalBounds);

    /** Shows or hides the native browser window. Used while the favourites
        overlay is open: a native child HWND always paints above the JUCE
        components inside its parent, so the browser has to step aside.
    */
    void setBrowserVisible (bool shouldBeVisible);

    void shutDown();
    void focusBrowser();

    void loadUrl (const juce::String& url);
    void goBack();
    void goForward();
    void reload();

    bool canGoBack() const noexcept { return canGoBackFlag.load (std::memory_order_relaxed); }
    bool canGoForward() const noexcept { return canGoForwardFlag.load (std::memory_order_relaxed); }

    void* getBrowserWindowHandle() const noexcept { return browserHwnd.load (std::memory_order_acquire); }
    bool isBrowserCreated() const noexcept { return getBrowserWindowHandle() != nullptr; }

    void setHostSampleRate (double newSampleRate) noexcept
    {
        if (newSampleRate > 0.0)
            hostSampleRate.store (newSampleRate, std::memory_order_relaxed);
    }

    //==========================================================================
    // CefClient
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
    CefRefPtr<CefAudioHandler> GetAudioHandler() override { return this; }

    //==========================================================================
    // CefLifeSpanHandler
    void OnAfterCreated (CefRefPtr<CefBrowser> browser) override;
    bool DoClose (CefRefPtr<CefBrowser> browser) override;
    void OnBeforeClose (CefRefPtr<CefBrowser> browser) override;

    //==========================================================================
    // CefDisplayHandler
    void OnAddressChange (CefRefPtr<CefBrowser> browser,
                          CefRefPtr<CefFrame> frame,
                          const CefString& url) override;

    //==========================================================================
    // CefLoadHandler
    void OnLoadError (CefRefPtr<CefBrowser> browser,
                      CefRefPtr<CefFrame> frame,
                      ErrorCode errorCode,
                      const CefString& errorText,
                      const CefString& failedUrl) override;

    void OnLoadEnd (CefRefPtr<CefBrowser> browser,
                    CefRefPtr<CefFrame> frame,
                    int httpStatusCode) override;

    //==========================================================================
    // CefAudioHandler
    bool GetAudioParameters (CefRefPtr<CefBrowser> browser,
                             CefAudioParameters& params) override;

    void OnAudioStreamStarted (CefRefPtr<CefBrowser> browser,
                               const CefAudioParameters& params,
                               int channels) override;

    void OnAudioStreamPacket (CefRefPtr<CefBrowser> browser,
                              const float** data,
                              int frames,
                              int64_t pts) override;

    void OnAudioStreamStopped (CefRefPtr<CefBrowser> browser) override;

    void OnAudioStreamError (CefRefPtr<CefBrowser> browser,
                             const CefString& message) override;

private:
    void createBrowserOnUiThread (CefWindowHandle parent, CefRect bounds, CefString url);
    void updateNavigationFlags();

    std::atomic<CefAudioSink*> sink;
    CefRefPtr<CefBrowser> browser;

    std::atomic<void*> browserHwnd { nullptr };
    std::atomic<bool> closing { false };
    std::atomic<bool> runtimeHeld { false };
    std::atomic<bool> canGoBackFlag { false };
    std::atomic<bool> canGoForwardFlag { false };
    std::atomic<double> hostSampleRate { 48000.0 };
    std::atomic<double> streamSampleRate { 48000.0 };
    std::atomic<int> streamChannels { 2 };

    std::mutex boundsLock;
    CefRect lastBounds { 0, 0, 0, 0 };

    IMPLEMENT_REFCOUNTING (CefBrowserHandler);
    DISALLOW_COPY_AND_ASSIGN (CefBrowserHandler);
};
