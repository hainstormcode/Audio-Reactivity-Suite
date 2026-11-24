#include "AudioAnalyzer.h"

namespace
{
// A sample as it is analysed. A faulty plug-in before this one can send NaN or
// infinity: left in, it would stay in the smoothed levels for good.
float analysed(float sample)
{
    return std::isfinite(sample) ? juce::jlimit(-64.0f, 64.0f, sample) : 0.0f;
}
}

AudioAnalyzer::AudioAnalyzer() 
    : fft(std::make_unique<juce::dsp::FFT>(fftOrder)),
      window(fftSize, juce::dsp::WindowingFunction<float>::hann)
{
    std::fill(fifo.begin(), fifo.end(), 0.0f);
    std::fill(fftData.begin(), fftData.end(), 0.0f);

    // JUCE can normalize its window's coherent gain. Measure the actual sum of
    // squared coefficients, rather than assuming an unnormalized Hann window.
    std::array<float, meterFftSize> windowCoefficients;
    windowCoefficients.fill(1.0f);
    meterWindow.multiplyWithWindowingTable(windowCoefficients.data(), meterFftSize);
    meterWindowPower = 0.0;
    for (const auto coefficient : windowCoefficients)
        meterWindowPower += static_cast<double>(coefficient) * coefficient;
    updateCoefficients();
}

void AudioAnalyzer::updateCoefficients()
{
    attackCoeff = std::exp(-1.0f / (attackTime * sampleRate));
    releaseCoeff = std::exp(-1.0f / (releaseTime * sampleRate));
}

AudioAnalyzer::~AudioAnalyzer()
{
}

void AudioAnalyzer::prepare(const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate > 0.0 ? (float)spec.sampleRate : 44100.0f;
    attackTime = 0.01f;
    releaseTime = 0.15f;
    updateCoefficients();
    // A new stream: nothing of the last one (an export starts from silence,
    // not from whatever the preview played last).
    fifoIndex = 0;
    std::fill(fifo.begin(), fifo.end(), 0.0f);
    for (auto* level : { &bassLevel, &midLevel, &trebleLevel, &rmsLevel, &smoothedBass, &smoothedMid, &smoothedTreble, &smoothedRMS })
        level->store(0.0f);
    meterFifoIndex = 0;
    meterChannelCount = 0;
    meterSmoothedPower.fill(0.0);
    for (auto& level : meterLevels)
        level.store(0.0f);
}

void AudioAnalyzer::process(const juce::AudioBuffer<float>& buffer)
{
    auto numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() == 0 || numSamples == 0)
        return;

    processMeters(buffer);
    // Both channels, as one (a sound on the right alone is heard too; the
    // same sound on both reads as it always did).
    const auto* left = buffer.getReadPointer(0);
    const auto* right = buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        fifo[fifoIndex] = analysed(0.5f * (left[i] + right[i]));
        fifoIndex++;

        if (fifoIndex == fftSize)
        {
            // The copy fills the first half; only the rest needs clearing.
            std::copy(fifo.begin(), fifo.end(), fftData.begin());
            std::fill(fftData.begin() + fftSize, fftData.end(), 0.0f);
            
            window.multiplyWithWindowingTable(fftData.data(), fftSize);
            fft->performFrequencyOnlyForwardTransform(fftData.data());
            
            calculateLevels();
            fifoIndex = 0;
        }
    }
    
    // Both channels (their mean power), as the bands are: the left alone read
    // a sound on the right as silence. The same sound on both is unchanged.
    float rms = buffer.getRMSLevel(0, 0, numSamples);
    if (buffer.getNumChannels() > 1)
    {
        const float right = buffer.getRMSLevel(1, 0, numSamples);
        rms = std::sqrt(0.5f * (rms * rms + right * right));
    }
    rmsLevel.store(analysed(rms));
    
    smoothedBass.store(smooth(smoothedBass.load(), bassLevel.load(), attackCoeff, releaseCoeff));
    smoothedMid.store(smooth(smoothedMid.load(), midLevel.load(), attackCoeff, releaseCoeff));
    smoothedTreble.store(smooth(smoothedTreble.load(), trebleLevel.load(), attackCoeff, releaseCoeff));
    smoothedRMS.store(smooth(smoothedRMS.load(), rmsLevel.load(), attackCoeff, releaseCoeff));
}

void AudioAnalyzer::processMeters(const juce::AudioBuffer<float>& buffer)
{
    const int channels = juce::jmin(2, buffer.getNumChannels());
    if (channels != meterChannelCount)
    {
        meterChannelCount = channels;
        meterFifoIndex = 0;
    }

    const auto* left = buffer.getReadPointer(0);
    const auto* right = channels > 1 ? buffer.getReadPointer(1) : nullptr;
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        meterFifo[0][meterFifoIndex] = analysed(left[sample]);
        if (right != nullptr)
            meterFifo[1][meterFifoIndex] = analysed(right[sample]);

        if (++meterFifoIndex == meterFftSize)
        {
            calculateMeterLevels();
            meterFifoIndex = 0;
        }
    }
}

void AudioAnalyzer::calculateMeterLevels()
{
    std::array<double, 3> bandEnergy {};
    for (int channel = 0; channel < meterChannelCount; ++channel)
    {
        std::copy(meterFifo[channel].begin(), meterFifo[channel].end(), meterFftData.begin());
        std::fill(meterFftData.begin() + meterFftSize, meterFftData.end(), 0.0f);
        meterWindow.multiplyWithWindowingTable(meterFftData.data(), meterFftSize);
        meterFft.performFrequencyOnlyForwardTransform(meterFftData.data(), true);

        for (int bin = 1; bin <= meterFftSize / 2; ++bin)
        {
            const double frequency = static_cast<double>(bin) * sampleRate / meterFftSize;
            if (frequency < 20.0 || frequency >= 20000.0)
                continue;

            const int band = frequency < 250.0 ? 0 : (frequency < 4000.0 ? 1 : 2);
            const double magnitude = meterFftData[bin];
            // A real FFT stores one half of the spectrum. Nyquist is unique;
            // every other positive-frequency bin has a negative-frequency twin.
            const double symmetry = bin == meterFftSize / 2 ? 1.0 : 2.0;
            bandEnergy[band] += symmetry * magnitude * magnitude;
        }
    }

    // Parseval plus window-power normalization produces band RMS power.
    // Average stereo power (not samples), so out-of-phase audio stays visible.
    // The extra factor of two converts sine RMS to the usual peak dBFS scale.
    const double normalization = 2.0 / (meterFftSize * meterWindowPower * meterChannelCount);
    const double elapsedSeconds = static_cast<double>(meterFftSize) / sampleRate;
    const double attackRetention = std::exp(-elapsedSeconds / 0.03);
    const double releaseRetention = std::exp(-elapsedSeconds / 0.18);
    for (size_t band = 0; band < bandEnergy.size(); ++band)
    {
        const double targetPower = bandEnergy[band] * normalization;
        auto& power = meterSmoothedPower[band];
        const double retention = targetPower > power ? attackRetention : releaseRetention;
        power = targetPower + retention * (power - targetPower);

        const double decibels = 10.0 * std::log10(juce::jmax(1.0e-12, power));
        meterLevels[band].store(static_cast<float>(juce::jlimit(0.0, 1.0, (decibels + 60.0) / 60.0)));
    }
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
    
    // (Never bin 0: a recording's DC offset is not bass.)
    startBin = std::clamp(startBin, 1, fftSize / 2);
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
