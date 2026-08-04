#include "AudioAnalyzer.h"

AudioAnalyzer::AudioAnalyzer() 
    : fft(std::make_unique<juce::dsp::FFT>(fftOrder)),
      window(fftSize, juce::dsp::WindowingFunction<float>::hann)
{
    std::fill(fifo.begin(), fifo.end(), 0.0f);
    std::fill(fftData.begin(), fftData.end(), 0.0f);
}

AudioAnalyzer::~AudioAnalyzer()
{
}

void AudioAnalyzer::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = (float)spec.sampleRate;
    attackTime = 0.01f;
    releaseTime = 0.15f;
}

void AudioAnalyzer::process(const juce::AudioBuffer<float>& buffer)
{
    auto numSamples = buffer.getNumSamples();
    auto* channelData = buffer.getReadPointer(0); // Analyze left channel for simplicity

    for (int i = 0; i < numSamples; ++i)
    {
        fifo[fifoIndex] = channelData[i];
        fifoIndex++;

        if (fifoIndex == fftSize)
        {
            std::fill(fftData.begin(), fftData.end(), 0.0f);
            std::copy(fifo.begin(), fifo.end(), fftData.begin());
            
            window.multiplyWithWindowingTable(fftData.data(), fftSize);
            fft->performFrequencyOnlyForwardTransform(fftData.data());
            
            calculateLevels();
            fifoIndex = 0;
        }
    }
    
    rmsLevel.store(buffer.getRMSLevel(0, 0, numSamples));
    
    float attackCoeff = std::exp(-1.0f / (attackTime * sampleRate));
    float releaseCoeff = std::exp(-1.0f / (releaseTime * sampleRate));
    
    smoothedBass.store(smooth(smoothedBass.load(), bassLevel.load(), attackCoeff, releaseCoeff));
    smoothedMid.store(smooth(smoothedMid.load(), midLevel.load(), attackCoeff, releaseCoeff));
    smoothedTreble.store(smooth(smoothedTreble.load(), trebleLevel.load(), attackCoeff, releaseCoeff));
    smoothedRMS.store(smooth(smoothedRMS.load(), rmsLevel.load(), attackCoeff, releaseCoeff));
}

void AudioAnalyzer::calculateLevels()
{
    // Simple frequency bands
    // Bass: 20 - 250 Hz
    // Mid: 250 - 4000 Hz
    // Treble: 4000 - 20000 Hz
    
    bassLevel.store(getAverageLevel(20.0f, 250.0f));
    midLevel.store(getAverageLevel(250.0f, 4000.0f));
    trebleLevel.store(getAverageLevel(4000.0f, 20000.0f));
}

float AudioAnalyzer::getAverageLevel(float startFreq, float endFreq)
{
    int startBin = (int)(startFreq * fftSize / sampleRate);
    int endBin = (int)(endFreq * fftSize / sampleRate);
    
    startBin = std::clamp(startBin, 0, fftSize / 2);
    endBin = std::clamp(endBin, startBin + 1, fftSize / 2);
    
    float sum = 0.0f;
    for (int i = startBin; i < endBin; ++i)
    {
        sum += fftData[i];
    }
    
    return sum / (float)(endBin - startBin);
}

float AudioAnalyzer::smooth(float current, float target, float attackCoeff, float releaseCoeff)
{
    float coeff = (target > current) ? attackCoeff : releaseCoeff;
    return current + coeff * (target - current);
}
