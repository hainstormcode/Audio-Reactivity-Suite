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

    // Display-only meters: shared -60 to 0 dBFS scale, with a full-scale sine
    // reading 0 dB. The legacy levels above still drive the existing looks.
    float getBassMeterLevel() const { return meterLevels[0].load(); }
    float getMidMeterLevel() const { return meterLevels[1].load(); }
    float getTrebleMeterLevel() const { return meterLevels[2].load(); }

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
    // Derived from the times above and the sample rate; set in updateCoefficients().
    float attackCoeff = 0.0f, releaseCoeff = 0.0f;
    void updateCoefficients();

    // A separate, slightly longer transform gives the low band enough frequency
    // resolution at high sample rates without changing the reactive renderer.
    static constexpr int meterFftOrder = 11;
    static constexpr int meterFftSize = 1 << meterFftOrder;
    juce::dsp::FFT meterFft { meterFftOrder };
    juce::dsp::WindowingFunction<float> meterWindow {
        meterFftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<std::array<float, meterFftSize>, 2> meterFifo {};
    std::array<float, meterFftSize * 2> meterFftData {};
    std::array<double, 3> meterSmoothedPower {};
    std::array<std::atomic<float>, 3> meterLevels {};
    double meterWindowPower = 1.0;
    int meterFifoIndex = 0;
    int meterChannelCount = 0;
    
    void calculateLevels();
    void processMeters(const juce::AudioBuffer<float>& buffer);
    void calculateMeterLevels();
    float getAverageLevel(float startFreq, float endFreq);
    float smooth(float current, float target, float attackCoeff, float releaseCoeff);
};
