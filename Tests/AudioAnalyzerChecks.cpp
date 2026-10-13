#include "../Source/AudioAnalyzer.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace
{
int failures = 0;

void require(bool condition, const std::string& description)
{
    if (!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

std::array<float, 3> levels(const AudioAnalyzer& analyzer)
{
    return { analyzer.getBassMeterLevel(), analyzer.getMidMeterLevel(), analyzer.getTrebleMeterLevel() };
}

void feedTone(AudioAnalyzer& analyzer, double sampleRate, int blockSize, double frequency,
              float decibels, int channels = 2, float leftGain = 1.0f, float rightGain = 1.0f,
              double seconds = 1.0)
{
    const float amplitude = std::pow(10.0f, decibels / 20.0f);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    const int totalSamples = static_cast<int>(sampleRate * seconds);
    int position = 0;
    while (position < totalSamples)
    {
        const int count = juce::jmin(blockSize, totalSamples - position);
        buffer.setSize(channels, count, false, false, true);
        for (int sample = 0; sample < count; ++sample)
        {
            const float value = amplitude * static_cast<float>(std::sin(
                juce::MathConstants<double>::twoPi * frequency * (position + sample) / sampleRate));
            buffer.setSample(0, sample, value * leftGain);
            if (channels > 1)
                buffer.setSample(1, sample, value * rightGain);
        }
        analyzer.process(buffer);
        position += count;
    }
}

void prepare(AudioAnalyzer& analyzer, double sampleRate, int blockSize, int channels = 2)
{
    analyzer.prepare({ sampleRate, static_cast<juce::uint32>(blockSize), static_cast<juce::uint32>(channels) });
}
}

int main()
{
    constexpr std::array<float, 6> decibels { -60.0f, -45.0f, -39.0f, -24.0f, -6.0f, 0.0f };
    constexpr std::array<double, 3> frequencies { 140.0, 1400.0, 9000.0 };

    for (const double sampleRate : { 44100.0, 48000.0, 96000.0 })
        for (const int blockSize : { 32, 127, 512, 2048 })
            for (size_t band = 0; band < frequencies.size(); ++band)
            {
                // Bin-centred tones make strict calibration checks independent
                // of leakage near the edges of a band.
                const double frequency = std::round(frequencies[band] * 2048.0 / sampleRate) * sampleRate / 2048.0;
                float previous = -1.0f;
                for (const float levelDb : decibels)
                {
                    AudioAnalyzer analyzer;
                    prepare(analyzer, sampleRate, blockSize);
                    feedTone(analyzer, sampleRate, blockSize, frequency, levelDb);
                    const auto measured = levels(analyzer);
                    const float expected = (levelDb + 60.0f) / 60.0f;
                    const std::string context = "band " + std::to_string(band) + " at "
                        + std::to_string(levelDb) + " dB, " + std::to_string(sampleRate)
                        + " Hz, block " + std::to_string(blockSize);
                    require(std::isfinite(measured[band]) && std::abs(measured[band] - expected) < 0.006f,
                            "shared logarithmic calibration: " + context);
                    require(measured[band] > previous, "monotonic response: " + context);
                    require(measured[band] >= 0.0f && measured[band] <= 1.0f, "bounded response: " + context);
                    if (levelDb == -39.0f)
                        require(measured[band] < 0.4f, "quiet input must not fill the meter: " + context);
                    for (size_t otherBand = 0; otherBand < frequencies.size(); ++otherBand)
                        if (otherBand != band)
                            require(measured[otherBand] < 0.01f, "band isolation: " + context);
                    previous = measured[band];
                }
            }

    // Ordinary, non-bin-centred notes should keep the same scale as well.
    constexpr std::array<double, 3> musicalFrequencies { 110.0, 1000.0, 8000.0 };
    for (const double sampleRate : { 44100.0, 48000.0, 96000.0 })
        for (size_t band = 0; band < musicalFrequencies.size(); ++band)
        {
            AudioAnalyzer analyzer;
            prepare(analyzer, sampleRate, 127);
            feedTone(analyzer, sampleRate, 127, musicalFrequencies[band], -24.0f);
            require(std::abs(levels(analyzer)[band] - 0.6f) < 0.01f, "non-bin-centred tone calibration");
        }

    // Stereo processing must measure energy, not cancel opposite phases or
    // ignore right-only signals. Mono and identical stereo have equal levels.
    for (size_t band = 0; band < frequencies.size(); ++band)
    {
        const double frequency = std::round(frequencies[band] * 2048.0 / 48000.0) * 48000.0 / 2048.0;
        for (const int channels : { 1, 2 })
        {
            AudioAnalyzer analyzer;
            prepare(analyzer, 48000.0, 127, channels);
            feedTone(analyzer, 48000.0, 127, frequency, -24.0f, channels, 1.0f, -1.0f);
            require(std::abs(levels(analyzer)[band] - 0.6f) < 0.006f, "mono/antiphase stereo calibration");
        }

        AudioAnalyzer analyzer;
        prepare(analyzer, 48000.0, 127);
        feedTone(analyzer, 48000.0, 127, frequency, -24.0f, 2, 0.0f, 1.0f);
        const float rightOnlyExpected = (-24.0f - 3.0103f + 60.0f) / 60.0f;
        require(std::abs(levels(analyzer)[band] - rightOnlyExpected) < 0.006f, "right-only stereo power averaging");

        feedTone(analyzer, 48000.0, 127, frequency, -24.0f, 2, 0.0f, 0.0f, 3.0);
        for (const auto level : levels(analyzer))
            require(level == 0.0f, "silence decays to empty");

        feedTone(analyzer, 48000.0, 127, frequency, 6.0f);
        require(levels(analyzer)[band] == 1.0f, "over-range audio is bounded at full");
        prepare(analyzer, 96000.0, 512);
        for (const auto level : levels(analyzer))
            require(level == 0.0f, "prepare clears stale meter levels");
    }

    // A faulty plug-in before this one sends samples that are not numbers:
    // the levels stay numbers, and read the music again as soon as it is back.
    {
        AudioAnalyzer analyzer;
        prepare(analyzer, 48000.0, 512);
        const double frequency = std::round(1400.0 * 2048.0 / 48000.0) * 48000.0 / 2048.0;
        feedTone(analyzer, 48000.0, 512, frequency, -24.0f);
        const auto expected = levels(analyzer);
        juce::AudioBuffer<float> broken(2, 512);
        for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0e30f })
        {
            for (int channel = 0; channel < 2; ++channel)
                for (int sample = 0; sample < 512; ++sample)
                    broken.setSample(channel, sample, sample % 3 == 0 ? bad : 0.1f);
            for (int block = 0; block < 20; ++block)
                analyzer.process(broken);
            for (const auto level : levels(analyzer))
                require(std::isfinite(level) && level >= 0.0f && level <= 1.0f, "meter levels stay numbers through bad samples");
            for (const float level : { analyzer.getBassLevel(), analyzer.getMidLevel(), analyzer.getTrebleLevel(), analyzer.getRMS() })
                require(std::isfinite(level), "reactive levels stay numbers through bad samples");
        }
        feedTone(analyzer, 48000.0, 512, frequency, -24.0f, 2, 1.0f, 1.0f, 3.0);
        require(std::abs(levels(analyzer)[1] - expected[1]) < 0.006f, "the meters read the music again after bad samples");
        require(std::isfinite(analyzer.getMidLevel()) && analyzer.getMidLevel() > 0.0f, "the reactive levels follow the music again");
    }

    if (failures != 0)
        return 1;
    std::cout << "Audio meter calibration, stereo, silence, sample-rate and block-size checks passed\n";
    return 0;
}
