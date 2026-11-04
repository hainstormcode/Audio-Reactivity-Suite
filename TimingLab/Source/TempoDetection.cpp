#include "TempoDetection.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace TempoDetection
{
namespace
{
constexpr int fftOrder = 9, window = 1 << fftOrder, hop = 128;
constexpr double analysisRate = 11025.0;
constexpr double slowest = 55.0, fastest = 215.0;

// The envelope with its slow swell taken out (a moving mean, about 0.4 s),
// what is left above it: onsets.
std::vector<float> peaks(const std::vector<float>& envelope, double framesPerSecond)
{
    const int n = (int)envelope.size();
    const int half = juce::jmax(1, juce::roundToInt(framesPerSecond * 0.2));
    std::vector<double> sums((size_t)n + 1, 0.0);
    for (int i = 0; i < n; ++i) sums[(size_t)i + 1] = sums[(size_t)i] + envelope[(size_t)i];
    std::vector<float> result((size_t)n, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const int from = juce::jmax(0, i - half), to = juce::jmin(n, i + half + 1);
        const float mean = (float)((sums[(size_t)to] - sums[(size_t)from]) / (double)(to - from));
        result[(size_t)i] = juce::jmax(0.0f, envelope[(size_t)i] - mean);
    }
    return result;
}

float at(const std::vector<float>& values, double index)
{
    if (index < 0.0) return 0.0f;
    const int i = (int)index;
    if (i + 1 >= (int)values.size()) return 0.0f;
    const float f = (float)(index - i);
    return values[(size_t)i] * (1.0f - f) + values[(size_t)i + 1] * f;
}

// How well beats `period` frames apart, from `phase`, land on the onsets
// (the mean onset strength on them).
double combScore(const std::vector<float>& onsets, double period, double phase)
{
    double sum = 0.0;
    int count = 0;
    for (double t = phase; t < (double)onsets.size() - 1.0; t += period)
    {
        // A beat a hair early or late still counts (the best of three spots).
        sum += juce::jmax(at(onsets, t), at(onsets, t - 1.0) * 0.8f, at(onsets, t + 1.0) * 0.8f);
        ++count;
    }
    return count > 0 ? sum / count : 0.0;
}
}

Result fromEnvelope(const std::vector<float>& envelope, const std::vector<float>& lowEnvelope, double fps,
                    const std::vector<float>& loudEnvelope)
{
    Result result;
    const auto onsets = peaks(envelope, fps);
    const auto low = peaks(lowEnvelope, fps);
    const auto loud = loudEnvelope.size() == envelope.size() ? peaks(loudEnvelope, fps) : onsets;
    const int n = (int)onsets.size();
    const int lagMin = juce::jmax(2, (int)std::floor(60.0 * fps / fastest)), lagMax = (int)std::ceil(60.0 * fps / slowest);
    if (n < lagMax * 8) return result; // Under a few seconds: not enough to tell.

    // The period that repeats best, as people would tap it.
    std::vector<double> correlation((size_t)lagMax * 2 + 2, 0.0);
    for (int lag = 1; lag <= juce::jmin(lagMax * 2 + 1, n - 1); ++lag)
    {
        double sum = 0.0;
        for (int i = 0; i + lag < n; ++i) sum += (double)onsets[(size_t)i] * onsets[(size_t)i + lag];
        correlation[(size_t)lag] = sum / (double)(n - lag);
    }
    double bestScore = -1.0, total = 0.0;
    int bestLag = lagMin, scored = 0;
    for (int lag = lagMin; lag <= lagMax; ++lag)
    {
        const double bpm = 60.0 * fps / lag;
        const double octaves = std::log2(bpm / 120.0) / 0.9;
        const double prior = std::exp(-0.5 * octaves * octaves);
        const double score = (correlation[(size_t)lag] + 0.5 * correlation[(size_t)juce::jmin(lag * 2, lagMax * 2 + 1)]) * prior;
        total += score;
        ++scored;
        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }
    if (bestScore <= 0.0) return result;
    // Between whole frames: a parabola through the peak and its neighbours.
    double period = bestLag;
    if (bestLag > lagMin && bestLag < lagMax)
    {
        const double a = correlation[(size_t)bestLag - 1], b = correlation[(size_t)bestLag], c = correlation[(size_t)bestLag + 1];
        const double bend = a - 2.0 * b + c;
        if (std::abs(bend) > 1.0e-12) period += juce::jlimit(-0.5, 0.5, 0.5 * (a - c) / bend);
    }

    // Refined against the whole song with the beats' phase: a tempo a hair
    // off drifts off the beat over a song, so the one that stays on it wins
    // (steps of 0.2% over 2%, then of 0.02% around the best).
    struct Fit { double period = 0.0, phase = 0.0, score = -1.0; };
    const auto refine = [&](double around)
    {
        Fit fit;
        for (const double stepSize : { 0.002, 0.0002 })
        {
            const double centre = fit.score > 0.0 ? fit.period : around;
            for (int step = -10; step <= 10; ++step)
            {
                const double candidate = centre * (1.0 + step * stepSize);
                for (double phase = 0.0; phase < candidate; phase += 0.25)
                    if (const double score = combScore(onsets, candidate, phase); score > fit.score)
                        fit = { candidate, phase, score };
            }
        }
        return fit;
    };
    auto fit = refine(period);
    if (fit.score <= 0.0) return result;
    // Twice as fast, when the hits halfway between the beats are nearly as
    // loud as those on them (a backbeat there, not only hats).
    if (60.0 * fps / (fit.period * 0.5) <= fastest)
    {
        const double on = combScore(loud, fit.period, fit.phase);
        const double halfway = combScore(loud, fit.period, fit.phase + fit.period * 0.5);
        if (halfway > 0.6 * on)
            if (const auto faster = refine(fit.period * 0.5); faster.score > 0.0) fit = faster;
    }
    const double bestPeriod = fit.period, bestPhase = fit.phase, best = fit.score;
    double phaseTotal = 0.0;
    int phases = 0;
    for (double phase = 0.0; phase < bestPeriod; phase += 0.5, ++phases) phaseTotal += combScore(onsets, bestPeriod, phase);

    // Which beat of four starts the bar: the one whose beats have the
    // strongest low end (kicks), with the onsets' strength a little.
    // (Each measure against its mean over the four, so the two weigh as said.)
    const auto near = [](const std::vector<float>& values, double t)
    { return juce::jmax(at(values, t), at(values, t - 1.0), at(values, t + 1.0)); };
    double lowSums[4] {}, onsetSums[4] {};
    for (int r = 0; r < 4; ++r)
        for (double t = bestPhase + r * bestPeriod; t < n - 1.0; t += 4.0 * bestPeriod)
        {
            lowSums[r] += near(low, t);
            onsetSums[r] += near(onsets, t);
        }
    const double lowMean = juce::jmax(1.0e-9, (lowSums[0] + lowSums[1] + lowSums[2] + lowSums[3]) / 4.0);
    const double onsetMean = juce::jmax(1.0e-9, (onsetSums[0] + onsetSums[1] + onsetSums[2] + onsetSums[3]) / 4.0);
    double barBest = -1.0;
    int downbeat = 0;
    for (int r = 0; r < 4; ++r)
    {
        const double sum = lowSums[r] / lowMean + 0.35 * onsetSums[r] / onsetMean;
        if (sum > barBest)
        {
            barBest = sum;
            downbeat = r;
        }
    }
    result.found = true;
    result.bpm = 60.0 * fps / bestPeriod;
    const double beat = 60.0 / result.bpm, bar = beat * 4.0;
    result.firstBeat = (bestPhase + downbeat * bestPeriod) / fps;
    const double mean = phases > 0 ? phaseTotal / phases : 0.0;
    result.confidence = (float)juce::jlimit(0.0, 1.0, (best - mean) / juce::jmax(1.0e-9, best));
    juce::ignoreUnused(total, scored);
    return result;
}

Result analyse(juce::AudioFormatReader& reader, const std::function<bool()>& keepGoing, double maximumSeconds)
{
    if (reader.sampleRate <= 0.0 || reader.lengthInSamples <= 0) return {};
    const int factor = juce::jmax(1, juce::roundToInt(reader.sampleRate / analysisRate));
    const double rate = reader.sampleRate / factor;
    const auto total = juce::jmin(reader.lengthInSamples, (juce::int64)(maximumSeconds * reader.sampleRate));

    // The song mixed to one channel at about 11 kHz (averaged down: enough for onsets).
    std::vector<float> mono;
    mono.reserve((size_t)(total / factor) + 1);
    juce::AudioBuffer<float> block((int)juce::jmax(1u, reader.numChannels), 65536);
    double sum = 0.0;
    int summed = 0;
    for (juce::int64 position = 0; position < total; position += block.getNumSamples())
    {
        if (keepGoing && !keepGoing()) return {};
        const int count = (int)juce::jmin((juce::int64)block.getNumSamples(), total - position);
        reader.read(&block, 0, count, position, true, true);
        const int channels = block.getNumChannels();
        for (int i = 0; i < count; ++i)
        {
            float value = 0.0f;
            for (int c = 0; c < channels; ++c) value += block.getSample(c, i);
            sum += value / (float)channels;
            if (++summed == factor)
            {
                mono.push_back((float)(sum / factor));
                sum = 0.0;
                summed = 0;
            }
        }
    }

    // Spectral flux: how much louder each band got since the frame before
    // (all of it, and the low end below about 200 Hz).
    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> hann((size_t)window, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> frame((size_t)window * 2, 0.0f), previous((size_t)window / 2 + 1, 0.0f), current(previous.size(), 0.0f);
    // The low end's rise is of its loudness itself (not its log): a kick's
    // weight there, which a snare's noise spread over every band has not.
    const int lowBins = juce::jmax(2, (int)std::floor(160.0 / (rate / window)));
    std::vector<float> linearPrevious(previous.size(), 0.0f);
    std::vector<float> envelope, lowEnvelope, loudEnvelope;
    for (size_t start = 0; start + (size_t)window <= mono.size(); start += hop)
    {
        if ((envelope.size() & 511) == 0 && keepGoing && !keepGoing()) return {};
        std::fill(frame.begin(), frame.end(), 0.0f);
        std::copy(mono.begin() + (long)start, mono.begin() + (long)(start + window), frame.begin());
        hann.multiplyWithWindowingTable(frame.data(), (size_t)window);
        fft.performFrequencyOnlyForwardTransform(frame.data(), true);
        float flux = 0.0f, lowFlux = 0.0f, loudFlux = 0.0f;
        for (size_t bin = 1; bin < current.size(); ++bin)
        {
            current[bin] = std::log1p(1000.0f * frame[bin]);
            flux += juce::jmax(0.0f, current[bin] - previous[bin]);
            const float rise = juce::jmax(0.0f, frame[bin] - linearPrevious[bin]);
            linearPrevious[bin] = frame[bin];
            loudFlux += rise;
            if ((int)bin <= lowBins) lowFlux += rise;
        }
        std::swap(current, previous);
        envelope.push_back(flux);
        lowEnvelope.push_back(lowFlux);
        loudEnvelope.push_back(loudFlux);
    }
    const double fps = rate / hop;
    auto result = fromEnvelope(envelope, lowEnvelope, fps, loudEnvelope);
    if (!result.found) return result;
    // A sound starting shows in the flux once it is well inside a frame's
    // window: the frame (its start) is about three quarters of a window
    // ahead of it.
    result.firstBeat += (double)window * 0.75 / rate;
    // The earliest downbeat from the song's start (or a hair before it).
    const double bar = 240.0 / result.bpm;
    while (result.firstBeat - bar >= -0.05) result.firstBeat -= bar;
    while (result.firstBeat < -0.05) result.firstBeat += bar;
    return result;
}
}
