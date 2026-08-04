#pragma once

#include <juce_dsp/juce_dsp.h>
#include <atomic>

class AudioAnalyzer
{
public:
    AudioAnalyzer();
    ~AudioAnalyzer();

    void prepare(const juce::dsp::ProcessSpec& spec);
    void process(const juce::AudioBuffer<float>& buffer);

    float getBassLevel() const { return smoothedBass.load(); }
    float getMidLevel() const { return smoothedMid.load(); }
    float getTrebleLevel() const { return smoothedTreble.load(); }
    float getRMS() const { return smoothedRMS.load(); }

private:
    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;
    
    std::unique_ptr<juce::dsp::FFT> fft;
    juce::dsp::WindowingFunction<float> window;
    
    std::array<float, fftSize> fifo;
    std::array<float, fftSize * 2> fftData;
    int fifoIndex = 0;

    // Raw levels from FFT
    std::atomic<float> bassLevel{0.0f};
    std::atomic<float> midLevel{0.0f};
    std::atomic<float> trebleLevel{0.0f};
    std::atomic<float> rmsLevel{0.0f};

    // Smoothed levels for visual output
    std::atomic<float> smoothedBass{0.0f};
    std::atomic<float> smoothedMid{0.0f};
    std::atomic<float> smoothedTreble{0.0f};
    std::atomic<float> smoothedRMS{0.0f};

    float sampleRate = 44100.0f;

    // Smoothing ballistics (attack/release in seconds)
    float attackTime = 0.01f;   // Fast attack
    float releaseTime = 0.15f;  // Slow release
    
    void calculateLevels();
    float getAverageLevel(float startFreq, float endFreq);
    float smooth(float current, float target, float attackCoeff, float releaseCoeff);
};
