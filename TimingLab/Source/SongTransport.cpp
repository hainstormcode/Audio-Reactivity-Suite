#include "SongTransport.h"

// What the app uses of juce::AudioTransportSource (JUCE 8.0.15), done the
// same way, so that playback through an audio device is unchanged: only the
// gain (always 1 here) and the change messages (nothing listens) are left out.

SongTransport::~SongTransport()
{
    setSource(nullptr);
    releaseResources();
}

void SongTransport::setSource(juce::PositionableAudioSource* newSource, int readAheadSize,
                              juce::TimeSliceThread* readAheadThread, double newSourceSampleRate, int maxNumChannels)
{
    if (source == newSource)
    {
        if (source == nullptr) return;
        setSource(nullptr); // Deselected and selected again, so that its resources are not released wrongly.
    }

    std::unique_ptr<juce::BufferingAudioSource> newBufferingSource;
    std::unique_ptr<juce::ResamplingAudioSource> newResamplerSource;
    juce::PositionableAudioSource* newPositionableSource = nullptr;
    juce::AudioSource* newMasterSource = nullptr;
    if (newSource != nullptr)
    {
        newPositionableSource = newSource;
        if (readAheadSize > 0)
        {
            jassert(readAheadThread != nullptr); // Reading ahead needs a thread to read on.
            newBufferingSource = std::make_unique<juce::BufferingAudioSource>(newPositionableSource, *readAheadThread, false,
                                                                              readAheadSize, maxNumChannels);
            newPositionableSource = newBufferingSource.get();
        }
        newPositionableSource->setNextReadPosition(0);
        newMasterSource = newPositionableSource;
        if (newSourceSampleRate > 0.0)
        {
            newResamplerSource = std::make_unique<juce::ResamplingAudioSource>(newPositionableSource, false, maxNumChannels);
            newMasterSource = newResamplerSource.get();
        }
        if (isPrepared)
        {
            if (newResamplerSource != nullptr && sampleRate > 0.0)
                newResamplerSource->setResamplingRatio(newSourceSampleRate / sampleRate);
            newMasterSource->prepareToPlay(blockSize, sampleRate);
        }
    }

    auto* const oldMasterSource = masterSource;
    {
        const juce::ScopedLock sl(callbackLock);
        source = newSource;
        std::swap(bufferingSource, newBufferingSource);
        std::swap(resamplerSource, newResamplerSource);
        positionableSource = newPositionableSource;
        masterSource = newMasterSource;
        sourceSampleRate = newSourceSampleRate;
        playing = false;
    }
    if (oldMasterSource != nullptr) oldMasterSource->releaseResources();
    // (The previous song's resampler and read-ahead are deleted here, now that the audio thread cannot reach them.)
}

void SongTransport::start()
{
    if (!playing && masterSource != nullptr)
    {
        const juce::ScopedLock sl(callbackLock);
        playing = true;
        stopped = false;
    }
}

void SongTransport::stop(bool waitForAudioThread)
{
    if (!playing) return;
    if (!waitForAudioThread)
    {
        const juce::ScopedLock sl(callbackLock); // (Once a block being pulled, if any, is done.)
        playing = false;
        stopped = true;
        return;
    }
    // The audio thread's next block is the last, faded out (getNextAudioBlock).
    playing = false;
    int n = 500;
    while (--n >= 0 && !stopped)
        juce::Thread::sleep(2);
}

void SongTransport::setPosition(double seconds)
{
    if (sampleRate > 0.0) setNextReadPosition((juce::int64)(seconds * sampleRate));
}

double SongTransport::getCurrentPosition() const
{
    return sampleRate > 0.0 ? (double)getNextReadPosition() / sampleRate : 0.0;
}

// Positions are at the output's rate; the song's own are at its rate.
void SongTransport::setNextReadPosition(juce::int64 newPosition)
{
    if (positionableSource == nullptr) return;
    if (sampleRate > 0.0 && sourceSampleRate > 0.0)
        newPosition = (juce::int64)((double)newPosition * sourceSampleRate / sampleRate);
    positionableSource->setNextReadPosition(newPosition);
    if (resamplerSource != nullptr) resamplerSource->flushBuffers();
}

juce::int64 SongTransport::getNextReadPosition() const
{
    const juce::ScopedLock sl(callbackLock);
    if (positionableSource == nullptr) return 0;
    const double ratio = sampleRate > 0.0 && sourceSampleRate > 0.0 ? sampleRate / sourceSampleRate : 1.0;
    return (juce::int64)((double)positionableSource->getNextReadPosition() * ratio);
}

bool SongTransport::hasStreamFinished() const
{
    if (positionableSource == nullptr) return true;
    if (positionableSource->isLooping()) return false;
    return positionableSource->getNextReadPosition() >= positionableSource->getTotalLength();
}

void SongTransport::prepareToPlay(int samplesPerBlockExpected, double newSampleRate)
{
    const juce::ScopedLock sl(callbackLock);
    sampleRate = newSampleRate;
    blockSize = samplesPerBlockExpected;
    if (masterSource != nullptr) masterSource->prepareToPlay(samplesPerBlockExpected, sampleRate);
    if (resamplerSource != nullptr && sourceSampleRate > 0.0) resamplerSource->setResamplingRatio(sourceSampleRate / sampleRate);
    isPrepared = true;
}

void SongTransport::releaseResources()
{
    const juce::ScopedLock sl(callbackLock);
    if (masterSource != nullptr) masterSource->releaseResources();
    isPrepared = false;
}

void SongTransport::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    const juce::ScopedLock sl(callbackLock);
    if (masterSource != nullptr && !stopped)
    {
        masterSource->getNextAudioBlock(info);
        if (!playing)
        {
            // Just stopped: the last block fades out.
            for (int channel = info.buffer->getNumChannels(); --channel >= 0;)
                info.buffer->applyGainRamp(channel, info.startSample, juce::jmin(256, info.numSamples), 1.0f, 0.0f);
            if (info.numSamples > 256)
                info.buffer->clear(info.startSample + 256, info.numSamples - 256);
        }
        if (hasStreamFinished()) playing = false;
        stopped = !playing;
    }
    else
    {
        info.clearActiveBufferRegion();
        stopped = true;
    }
}
