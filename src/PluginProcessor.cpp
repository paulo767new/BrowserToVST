#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr double fadeSeconds = 0.005; // 5 ms de-click ramp
}

BrowserToVSTAudioProcessor::BrowserToVSTAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    ringLeft.assign ((size_t) fifoCapacitySamples, 0.0f);
    ringRight.assign ((size_t) fifoCapacitySamples, 0.0f);

    favorites = getDefaultFavorites();
}

BrowserToVSTAudioProcessor::~BrowserToVSTAudioProcessor() = default;

void BrowserToVSTAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (sampleRate);

    const int maxBlock = juce::jmax (64, samplesPerBlock);

    // Enough room for the worst case resampling ratio (4:1) plus the
    // interpolator's look-ahead.
    pullBuffer.setSize (2, juce::jmax (4096, maxBlock * 4 + 32), false, true, false);
    pullBuffer.clear();

    audioFifo.reset();
    resetStreamState();

    interpolatorLeft.reset();
    interpolatorRight.reset();
}

void BrowserToVSTAudioProcessor::releaseResources()
{
    audioFifo.reset();
    resetStreamState();
}

bool BrowserToVSTAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo output bus only: the plugin is an instrument fed by Chromium.
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::disabled();
}

void BrowserToVSTAudioProcessor::resetStreamState() noexcept
{
    streamPrimed = false;
    fadeGain = 0.0f;
    fifoFlushRequested.store (true, std::memory_order_release);
}

//==============================================================================
void BrowserToVSTAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                               juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    midiMessages.clear();

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    buffer.clear();

    if (numSamples <= 0 || numChannels == 0)
        return;

    const double hostRate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    const float fadeStep = (float) (1.0 / juce::jmax (1.0, hostRate * fadeSeconds));

    if (fifoFlushRequested.exchange (false, std::memory_order_acq_rel))
    {
        audioFifo.reset();
        streamPrimed = false;
        fadeGain = 0.0f;
    }

    if (! streamActive.load (std::memory_order_acquire))
    {
        fadeTowardsSilence (numSamples, hostRate);
        return;
    }

    const int ready = audioFifo.getNumReady();

    if (! streamPrimed)
    {
        // Pre-roll: wait for ~10 ms of audio before starting so the first block
        // does not immediately underrun.
        if (ready < preRollSamples)
        {
            fadeTowardsSilence (numSamples, hostRate);
            return;
        }

        streamPrimed = true;
        interpolatorLeft.reset();
        interpolatorRight.reset();
    }

    if (ready <= 0)
    {
        fadeTowardsSilence (numSamples, hostRate);
        return;
    }

    const double cefRate = cefSampleRate.load (std::memory_order_relaxed);
    const bool needsResampling = std::abs (cefRate - hostRate) > 0.5;
    const double ratio = needsResampling ? juce::jlimit (0.25, 4.0, cefRate / hostRate) : 1.0;
    const int framesNeeded = needsResampling
                                 ? (int) std::ceil ((double) numSamples * ratio) + 4
                                 : numSamples;

    if (framesNeeded > pullBuffer.getNumSamples())
    {
        fadeTowardsSilence (numSamples, hostRate);
        return;
    }

    const int toRead = juce::jmin (ready, framesNeeded);

    float* srcLeft = pullBuffer.getWritePointer (0);
    float* srcRight = pullBuffer.getWritePointer (1);

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    audioFifo.prepareToRead (toRead, start1, size1, start2, size2);

    if (size1 > 0)
    {
        std::copy (ringLeft.begin() + start1, ringLeft.begin() + start1 + size1, srcLeft);
        std::copy (ringRight.begin() + start1, ringRight.begin() + start1 + size1, srcRight);
    }

    if (size2 > 0)
    {
        std::copy (ringLeft.begin() + start2, ringLeft.begin() + start2 + size2, srcLeft + size1);
        std::copy (ringRight.begin() + start2, ringRight.begin() + start2 + size2, srcRight + size1);
    }

    audioFifo.finishedRead (size1 + size2);

    if (toRead < framesNeeded)
    {
        juce::zeromem (srcLeft + toRead, sizeof (float) * (size_t) (framesNeeded - toRead));
        juce::zeromem (srcRight + toRead, sizeof (float) * (size_t) (framesNeeded - toRead));
    }

    auto* outLeft = buffer.getWritePointer (0);
    auto* outRight = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    if (needsResampling)
    {
        // Chromium is rendering at a rate that differs from the DAW's.
        interpolatorLeft.process (ratio, srcLeft, outLeft, numSamples);

        if (outRight != nullptr)
            interpolatorRight.process (ratio, srcRight, outRight, numSamples);
    }
    else
    {
        const int copyCount = juce::jmin (numSamples, toRead);
        juce::FloatVectorOperations::copy (outLeft, srcLeft, copyCount);

        if (outRight != nullptr)
            juce::FloatVectorOperations::copy (outRight, srcRight, copyCount);
    }

    // Short fade-in on resume (and fade-out on underflow, below) keeps start and
    // stop free of clicks.
    for (int i = 0; i < numSamples; ++i)
    {
        fadeGain = juce::jmin (1.0f, fadeGain + fadeStep);
        outLeft[i] *= fadeGain;

        if (outRight != nullptr)
            outRight[i] *= fadeGain;
    }
}

void BrowserToVSTAudioProcessor::fadeTowardsSilence (int numSamples, double hostRate) noexcept
{
    const float step = (float) (1.0 / juce::jmax (1.0, hostRate * fadeSeconds));

    for (int i = 0; i < numSamples; ++i)
        fadeGain = juce::jmax (0.0f, fadeGain - step);

    streamPrimed = false;
}

//==============================================================================
void BrowserToVSTAudioProcessor::cefStreamStarted (double sampleRate, int numChannels)
{
    if (sampleRate > 0.0)
        cefSampleRate.store (sampleRate, std::memory_order_relaxed);

    cefChannelCount.store (juce::jlimit (1, 2, numChannels), std::memory_order_relaxed);
    streamActive.store (true, std::memory_order_release);

    // The audio thread performs the actual reset, so we never touch the FIFO
    // while processBlock is reading from it.
    fifoFlushRequested.store (true, std::memory_order_release);
}

void BrowserToVSTAudioProcessor::cefStreamStopped()
{
    streamActive.store (false, std::memory_order_release);
}

void BrowserToVSTAudioProcessor::cefAudioPacket (const float* const* planarData,
                                                 int numChannels,
                                                 int numFrames,
                                                 double sampleRate)
{
    if (planarData == nullptr || numFrames <= 0 || numChannels <= 0)
        return;

    if (! streamActive.load (std::memory_order_acquire))
        return;

    const float* left = planarData[0];

    if (left == nullptr)
        return;

    const float* right = numChannels > 1 ? planarData[1] : left;

    if (right == nullptr)
        right = left;

    if (sampleRate > 0.0)
        cefSampleRate.store (sampleRate, std::memory_order_relaxed);

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    audioFifo.prepareToWrite (numFrames, start1, size1, start2, size2);

    if (size1 > 0)
    {
        std::copy (left, left + size1, ringLeft.begin() + start1);
        std::copy (right, right + size1, ringRight.begin() + start1);
    }

    if (size2 > 0)
    {
        std::copy (left + size1, left + size1 + size2, ringLeft.begin() + start2);
        std::copy (right + size1, right + size1 + size2, ringRight.begin() + start2);
    }

    audioFifo.finishedWrite (size1 + size2);
}

void BrowserToVSTAudioProcessor::cefUrlChanged (const juce::String& url)
{
    if (url.isEmpty())
        return;

    {
        const juce::ScopedLock lock (urlLock);
        currentUrl = url;
    }

    addHistoryEntry (url);
}

//==============================================================================
juce::String BrowserToVSTAudioProcessor::getCurrentUrl() const
{
    const juce::ScopedLock lock (urlLock);
    return currentUrl.isEmpty() ? juce::String (defaultUrl) : currentUrl;
}

void BrowserToVSTAudioProcessor::setCurrentUrl (const juce::String& newUrl)
{
    const juce::ScopedLock lock (urlLock);
    currentUrl = newUrl.trim().isEmpty() ? juce::String (defaultUrl) : newUrl.trim();
}

//==============================================================================
juce::StringArray BrowserToVSTAudioProcessor::getDefaultFavorites()
{
    return { "https://google.com", "https://songsterr.com", "https://youtube.com" };
}

juce::String BrowserToVSTAudioProcessor::normalizeUrlForComparison (const juce::String& url)
{
    auto text = url.trim();
    const auto lower = text.toLowerCase();

    if (lower.startsWith ("https://"))
        text = text.substring (8);
    else if (lower.startsWith ("http://"))
        text = text.substring (7);

    if (text.toLowerCase().startsWith ("www."))
        text = text.substring (4);

    const int slash = text.indexOfChar ('/');
    auto host = slash >= 0 ? text.substring (0, slash) : text;
    auto path = slash >= 0 ? text.substring (slash) : juce::String();

    // Only the host is case-insensitive; paths and query strings are not.
    host = host.toLowerCase();
    path = path.trimCharactersAtEnd ("/");

    return host + path;
}

juce::StringArray BrowserToVSTAudioProcessor::getFavorites() const
{
    const juce::ScopedLock lock (favoritesLock);
    return favorites;
}

bool BrowserToVSTAudioProcessor::isFavoriteUrl (const juce::String& url) const
{
    const auto key = normalizeUrlForComparison (url);

    if (key.isEmpty())
        return false;

    const juce::ScopedLock lock (favoritesLock);

    for (const auto& favorite : favorites)
        if (normalizeUrlForComparison (favorite) == key)
            return true;

    return false;
}

bool BrowserToVSTAudioProcessor::toggleFavorite (const juce::String& url)
{
    const auto key = normalizeUrlForComparison (url);

    if (key.isEmpty())
        return false;

    const juce::ScopedLock lock (favoritesLock);

    for (int i = 0; i < favorites.size(); ++i)
    {
        if (normalizeUrlForComparison (favorites[i]) == key)
        {
            favorites.remove (i);
            return false;
        }
    }

    favorites.add (url.trim());
    return true;
}

//==============================================================================
void BrowserToVSTAudioProcessor::addHistoryEntry (const juce::String& url)
{
    const auto trimmed = url.trim();
    const auto lower = trimmed.toLowerCase();

    if (trimmed.isEmpty()
        || lower.startsWith ("chrome-extension://")
        || lower.startsWith ("data:")
        || lower.startsWith ("about:")
        || lower.startsWith ("devtools:"))
        return;

    const auto key = normalizeUrlForComparison (trimmed);

    if (key.isEmpty())
        return;

    const juce::ScopedLock lock (historyLock);

    for (int i = 0; i < history.size(); ++i)
    {
        if (normalizeUrlForComparison (history[i]) == key)
        {
            history.remove (i);
            break;
        }
    }

    history.insert (0, trimmed);

    while (history.size() > maxHistoryEntries)
        history.remove (history.size() - 1);
}

juce::StringArray BrowserToVSTAudioProcessor::getHistory() const
{
    const juce::ScopedLock lock (historyLock);
    return history;
}

void BrowserToVSTAudioProcessor::clearHistory()
{
    const juce::ScopedLock lock (historyLock);
    history.clear();
}

//==============================================================================
juce::AudioProcessorEditor* BrowserToVSTAudioProcessor::createEditor()
{
    return new BrowserToVSTAudioProcessorEditor (*this);
}

//==============================================================================
// Entry point used by JUCE's VST3 wrapper.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BrowserToVSTAudioProcessor();
}

void BrowserToVSTAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement state ("BrowserToVSTState");
    state.setAttribute ("url", getCurrentUrl());

    auto* favoritesXml = state.createNewChildElement ("favorites");

    for (const auto& favorite : getFavorites())
        favoritesXml->createNewChildElement ("url")->setAttribute ("value", favorite);

    auto* historyXml = state.createNewChildElement ("history");

    for (const auto& visited : getHistory())
        historyXml->createNewChildElement ("url")->setAttribute ("value", visited);

    copyXmlToBinary (state, destData);
}

void BrowserToVSTAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::String restoredUrl (defaultUrl);
    juce::StringArray restoredFavorites = getDefaultFavorites();
    juce::StringArray restoredHistory;
    bool hasStoredFavorites = false;

    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName ("BrowserToVSTState"))
        {
            restoredUrl = xml->getStringAttribute ("url", defaultUrl).trim();

            if (auto* favoritesXml = xml->getChildByName ("favorites"))
            {
                hasStoredFavorites = true;
                restoredFavorites.clear();

                for (auto* element : favoritesXml->getChildWithTagNameIterator ("url"))
                {
                    const auto value = element->getStringAttribute ("value").trim();

                    if (value.isNotEmpty())
                        restoredFavorites.addIfNotAlreadyThere (value);
                }
            }

            if (auto* historyXml = xml->getChildByName ("history"))
            {
                for (auto* element : historyXml->getChildWithTagNameIterator ("url"))
                {
                    const auto value = element->getStringAttribute ("value").trim();

                    if (value.isNotEmpty())
                        restoredHistory.addIfNotAlreadyThere (value);
                }
            }
        }
    }

    if (restoredUrl.isEmpty())
        restoredUrl = defaultUrl;

    if (! hasStoredFavorites || restoredFavorites.isEmpty())
        restoredFavorites = getDefaultFavorites();

    setCurrentUrl (restoredUrl);

    {
        const juce::ScopedLock lock (favoritesLock);
        favorites = restoredFavorites;
    }

    {
        const juce::ScopedLock lock (historyLock);
        history = restoredHistory;
    }
}
