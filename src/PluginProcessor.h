#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>

#include "CefAudioSink.h"

class BrowserToVSTAudioProcessor final : public juce::AudioProcessor,
                                         public CefAudioSink
{
public:
    /** New-tab page. */
    static constexpr const char* defaultUrl = "https://google.com";

    /** Ring buffer capacity in frames (4096 frames per channel). */
    static constexpr int fifoCapacitySamples = 4096;

    /** ~10 ms at 48 kHz: enough to ride out Chromium's packet jitter without
        audible latency. */
    static constexpr int preRollSamples = 512;

    BrowserToVSTAudioProcessor();
    ~BrowserToVSTAudioProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "BrowserToVST"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    /** The address bar / saved URL, updated from CefDisplayHandler. */
    juce::String getCurrentUrl() const;
    void setCurrentUrl (const juce::String& newUrl);

    double getCefSampleRate() const noexcept { return cefSampleRate.load (std::memory_order_relaxed); }

    //==========================================================================
    // Favourites (persisted with the plugin state)
    static juce::StringArray getDefaultFavorites();

    /** Host/path form used to decide whether two URLs point at the same page. */
    static juce::String normalizeUrlForComparison (const juce::String& url);

    juce::StringArray getFavorites() const;
    bool isFavoriteUrl (const juce::String& url) const;

    /** Adds the page, or removes it when it already is a favourite.
        Returns true when the page was added, false when it was removed.
    */
    bool toggleFavorite (const juce::String& url);

    //==========================================================================
    // History (persisted with the plugin state, newest first)

    /** Oldest entries are dropped once this many pages are recorded. */
    static constexpr int maxHistoryEntries = 200;

    /** Records a visited page at the top of the history. Browser internals
        (chrome-extension://, data:, about:, devtools:) are ignored, and a page
        already in the list moves back to the top instead of being repeated.
    */
    void addHistoryEntry (const juce::String& url);

    juce::StringArray getHistory() const;

    /** Removes every recorded page. */
    void clearHistory();

private:
    //==========================================================================
    // CefAudioSink
    void cefStreamStarted (double sampleRate, int numChannels) override;
    void cefStreamStopped() override;
    void cefAudioPacket (const float* const* planarData,
                         int numChannels,
                         int numFrames,
                         double sampleRate) override;
    void cefUrlChanged (const juce::String& url) override;

    void fadeTowardsSilence (int numSamples, double hostRate) noexcept;
    void resetStreamState() noexcept;

    juce::AbstractFifo audioFifo { fifoCapacitySamples };
    std::vector<float> ringLeft;
    std::vector<float> ringRight;

    std::atomic<double> cefSampleRate { 48000.0 };
    std::atomic<int> cefChannelCount { 2 };
    std::atomic<bool> streamActive { false };
    std::atomic<bool> fifoFlushRequested { true };

    juce::AudioBuffer<float> pullBuffer;
    juce::LagrangeInterpolator interpolatorLeft;
    juce::LagrangeInterpolator interpolatorRight;

    // Audio thread only.
    bool streamPrimed = false;
    float fadeGain = 0.0f;

    mutable juce::CriticalSection urlLock;
    juce::String currentUrl { defaultUrl };

    mutable juce::CriticalSection favoritesLock;
    juce::StringArray favorites;

    mutable juce::CriticalSection historyLock;
    juce::StringArray history;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserToVSTAudioProcessor)
};
