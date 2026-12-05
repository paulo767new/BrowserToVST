#pragma once

#include <juce_core/juce_core.h>

/**
    Receives everything that comes back out of Chromium: the raw stereo PCM
    stream (which is never sent to an OS audio device), audio-stream lifecycle
    events and address-bar changes.

    Deliberately CEF-free so that the audio processor header stays independent
    of the embedded browser headers.
*/
class CefAudioSink
{
public:
    virtual ~CefAudioSink() = default;

    /** Called on a CEF audio thread when Chromium starts streaming WebAudio. */
    virtual void cefStreamStarted (double sampleRate, int numChannels) = 0;

    /** Called on the CEF UI thread when Chromium stops the stream. */
    virtual void cefStreamStopped() = 0;

    /** Planar float PCM straight out of CefAudioHandler::OnAudioStreamPacket. */
    virtual void cefAudioPacket (const float* const* planarData,
                                 int numChannels,
                                 int numFrames,
                                 double sampleRate) = 0;

    /** Main-frame navigation finished/started; used to persist the active URL. */
    virtual void cefUrlChanged (const juce::String& url) = 0;
};
