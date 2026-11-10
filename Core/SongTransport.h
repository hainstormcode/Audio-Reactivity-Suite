#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>

// The app's song transport: JUCE's AudioTransportSource as the app uses it
// (the song read ahead on a background thread and resampled to the output's
// rate; a stop fades the last block out), except that a stop need not wait
// for an audio thread. JUCE's stop() waits for the audio thread to play that
// faded block, up to a second in 2 ms sleeps. With no audio thread playing
// the transport (no output device, one that never called back, or the tests,
// which render on the thread that pauses) every pause took the whole second,
// and tens of seconds when macOS throttled the sleeps.
class SongTransport final : public juce::AudioSource
{
public:
    SongTransport() = default;
    ~SongTransport() override;

    // As AudioTransportSource::setSource: the song (nullptr for none; the
    // caller keeps it while it is set), read ahead `readAheadSize` samples on
    // `readAheadThread` and resampled from `sourceSampleRate` to the output's
    // rate (none for 0). Stops playback and goes to the song's start.
    void setSource(juce::PositionableAudioSource* newSource, int readAheadSize = 0,
                   juce::TimeSliceThread* readAheadThread = nullptr, double sourceSampleRate = 0.0,
                   int maxNumChannels = 2);

    void start();
    // Stops playback. While an audio thread is playing the transport, pass
    // `waitForAudioThread`: it returns once that thread has played the last
    // block, faded out, as JUCE's stop() does (giving up after a second).
    // Otherwise it stops at once, where it is: no block is pulled to fade
    // out, and any pulled later is silence.
    void stop(bool waitForAudioThread);
    bool isPlaying() const noexcept { return playing.load(); }

    // The playback position, in seconds.
    void setPosition(double seconds);
    double getCurrentPosition() const;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override;

private:
    juce::PositionableAudioSource* source = nullptr;
    std::unique_ptr<juce::BufferingAudioSource> bufferingSource;
    std::unique_ptr<juce::ResamplingAudioSource> resamplerSource;
    juce::PositionableAudioSource* positionableSource = nullptr; // The read-ahead, or the song.
    juce::AudioSource* masterSource = nullptr;                    // The resampler, or that.
    juce::CriticalSection callbackLock;                           // Held while a block is pulled.
    std::atomic<bool> playing { false }, stopped { true };
    double sampleRate = 44100.0, sourceSampleRate = 0.0;
    int blockSize = 128;
    bool isPrepared = false;

    void setNextReadPosition(juce::int64 newPosition);
    juce::int64 getNextReadPosition() const;
    bool hasStreamFinished() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SongTransport)
};
