#include "TempoDetection.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace TempoDetection
{
namespace
{
constexpr int fftOrder = 9, window = 1 << fftOrder, hop = 128;
constexpr double analysisRate = 11025.0;
constexpr double slowest = 55.0, fastest = 215.0;

bool debugging() { return juce::SystemStats::getEnvironmentVariable("TEMPO_DEBUG", {}).isNotEmpty(); }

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

// The strongest value within two frames of a moment (a hit a hair early or late).
float around(const std::vector<float>& values, double index)
{
    float best = 0.0f;
    for (int d = -2; d <= 2; ++d) best = juce::jmax(best, at(values, index + d));
    return best;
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

// How alike the song is with itself a bar later, and more bars later as far
// as the song allows (to 32: the further, the finer a bar's length shows):
// the bar's length in frames.
double barRepetition(const std::vector<float>& onsets, double bar)
{
    const int n = (int)onsets.size();
    double total = 0.0;
    for (const int k : { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 })
    {
        const double lag = bar * k;
        const int whole = (int)lag;
        if (whole + 2 >= (int)(n * 0.7)) break;
        const float f = (float)(lag - whole);
        double sum = 0.0;
        for (int i = 0; i + whole + 1 < n; ++i)
            sum += (double)onsets[(size_t)i] * (onsets[(size_t)(i + whole)] * (1.0f - f) + onsets[(size_t)(i + whole + 1)] * f);
        total += sum / (double)(n - whole - 1);
    }
    return total;
}

struct Fit
{
    double period = 0.0, phase = 0.0, score = -1.0;
};

// The phase that fits a period best.
Fit phaseFor(const std::vector<float>& onsets, double period)
{
    Fit fit { period, 0.0, -1.0 };
    for (double phase = 0.0; phase < period; phase += 0.25)
        if (const double score = combScore(onsets, period, phase); score > fit.score)
        {
            fit.phase = phase;
            fit.score = score;
        }
    return fit;
}

// Refined against the whole song with the beats' phase: a tempo a hair off
// drifts off the beat over a song, so the one that stays on it wins (steps
// of 0.2% over 2%, then of 0.02% around the best).
Fit refine(const std::vector<float>& onsets, double around)
{
    Fit fit;
    for (const double stepSize : { 0.002, 0.0002 })
    {
        const double centre = fit.score > 0.0 ? fit.period : around;
        for (int step = -10; step <= 10; ++step)
            if (const auto candidate = phaseFor(onsets, centre * (1.0 + step * stepSize)); candidate.score > fit.score)
                fit = candidate;
    }
    return fit;
}

// How much the beats take turns between the low end (kicks) and the highs
// (snares, claps): a backbeat on every other beat. -1 to 1 (the correlation
// of each beat's share of highs with the next beat's, negated).
double alternation(const std::vector<float>& low, const std::vector<float>& high, const Fit& fit)
{
    std::vector<double> lows, highs;
    for (double t = fit.phase; t < (double)low.size() - 3.0; t += fit.period)
    {
        lows.push_back(around(low, t));
        highs.push_back(around(high, t));
    }
    const size_t n = lows.size();
    if (n < 6) return 0.0;
    double lowMean = 0.0, highMean = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        lowMean += lows[i] / (double)n;
        highMean += highs[i] / (double)n;
    }
    std::vector<double> share(n);
    double mean = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double l = lows[i] / juce::jmax(1.0e-9, lowMean), h = highs[i] / juce::jmax(1.0e-9, highMean);
        share[i] = h / (h + l + 1.0e-9);
        mean += share[i] / (double)n;
    }
    double together = 0.0, a2 = 0.0, b2 = 0.0;
    for (size_t i = 0; i + 1 < n; ++i)
    {
        const double a = share[i] - mean, b = share[i + 1] - mean;
        together += a * b;
        a2 += a * a;
        b2 += b * b;
    }
    return -together / std::sqrt(a2 * b2 + 1.0e-18);
}
}

Result fromEnvelopes(const Envelopes& e, double fps)
{
    Result result;
    const auto onsets = peaks(e.onsets, fps);
    const auto low = e.low.size() == e.onsets.size() ? peaks(e.low, fps) : onsets;
    const auto high = e.high.size() == e.onsets.size() ? peaks(e.high, fps) : onsets;
    const auto loud = e.loud.size() == e.onsets.size() ? peaks(e.loud, fps) : onsets;
    const int n = (int)onsets.size();
    const int lagMin = juce::jmax(2, (int)std::floor(60.0 * fps / fastest)), lagMax = (int)std::ceil(60.0 * fps / slowest);
    if (n < lagMax * 8) return result; // Under a few seconds: not enough to tell.
    const bool debug = debugging();

    // The period that repeats best, as people would tap it.
    std::vector<double> correlation((size_t)lagMax * 2 + 2, 0.0);
    for (int lag = 1; lag <= juce::jmin(lagMax * 2 + 1, n - 1); ++lag)
    {
        double sum = 0.0;
        for (int i = 0; i + lag < n; ++i) sum += (double)onsets[(size_t)i] * onsets[(size_t)i + lag];
        correlation[(size_t)lag] = sum / (double)(n - lag);
    }
    // Each tempo's strength there, with a preference for tempos near 120
    // BPM (as people tap them).
    const auto strength = [&](int lag)
    {
        const double bpm = 60.0 * fps / lag;
        const double octaves = std::log2(bpm / 120.0) / 0.9;
        return (correlation[(size_t)lag] + 0.5 * correlation[(size_t)juce::jmin(lag * 2, lagMax * 2 + 1)]) * std::exp(-0.5 * octaves * octaves);
    };
    // How alike the song is with itself `lag` frames later (1 the same),
    // between whole frames too.
    double energy = 0.0;
    for (const auto value : onsets) energy += (double)value * value;
    energy /= (double)n;
    const auto alike = [&](double lag)
    {
        const int whole = (int)lag;
        if (whole + 2 >= (int)(n * 0.7) || energy <= 0.0) return -1.0;
        const float f = (float)(lag - whole);
        double sum = 0.0;
        for (int i = 0; i + whole + 1 < n; ++i)
            sum += (double)onsets[(size_t)i] * (onsets[(size_t)(i + whole)] * (1.0f - f) + onsets[(size_t)(i + whole + 1)] * f);
        return sum / (double)(n - whole - 1) / energy;
    };
    // The strongest few (each the peak of its neighbourhood), between whole
    // frames (a parabola through the peak and its neighbours)...
    struct Candidate { double lag, strength, score; };
    std::vector<Candidate> candidates;
    for (int lag = lagMin + 1; lag < lagMax; ++lag)
    {
        const double here = strength(lag);
        if (here <= 0.0 || here < strength(lag - 1) || here < strength(lag + 1)) continue;
        const double a = correlation[(size_t)lag - 1], b = correlation[(size_t)lag], c = correlation[(size_t)lag + 1];
        const double bend = a - 2.0 * b + c;
        const double exact = lag + (std::abs(bend) > 1.0e-12 ? juce::jlimit(-0.5, 0.5, 0.5 * (a - c) / bend) : 0.0);
        candidates.push_back({ exact, here, here });
    }
    if (candidates.empty()) return result;
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& x, const Candidate& y) { return x.strength > y.strength; });
    if (candidates.size() > 6) candidates.resize(6);
    // ...then the one whose bars come round best: a song repeats bar by bar
    // (or two by two), where a tempo that only fits some hits does not.
    for (auto& candidate : candidates)
    {
        const double repeats = juce::jmax(alike(candidate.lag * 4.0), alike(candidate.lag * 8.0));
        if (repeats > 0.0) candidate.score = candidate.strength * repeats;
        if (debug)
            std::printf("    candidate %.1f BPM: strength %.1f, its bars repeat %.3f\n", 60.0 * fps / candidate.lag, candidate.strength, repeats);
    }
    // (Too short to hear a bar come round: by strength alone.)
    const bool barsHeard = std::all_of(candidates.begin(), candidates.end(), [](const Candidate& x) { return x.score != x.strength; });
    const auto chosen = std::max_element(candidates.begin(), candidates.end(), [barsHeard](const Candidate& x, const Candidate& y)
                                         { return barsHeard ? x.score < y.score : x.strength < y.strength; });
    // A bar coming round cannot tell a tempo from its double (two bars at
    // one are four at the other): between the two, the stronger.
    auto pick = *chosen;
    for (const auto& other : candidates)
    {
        const double ratio = other.lag / chosen->lag;
        const bool octave = std::abs(ratio - 2.0) < 0.06 || std::abs(ratio - 0.5) < 0.015;
        if (octave && other.strength > pick.strength) pick = other;
    }
    const double period = pick.lag;

    auto fit = refine(onsets, period);
    if (fit.score <= 0.0) return result;
    if (debug) std::printf("    tempo %.3f BPM (repeats best at %.3f)\n", 60.0 * fps / fit.period, 60.0 * fps / period);

    // Twice as fast, when the hits halfway between the beats are nearly as
    // loud as those on them and it is the faster beats that take turns
    // between kick and snare (a backbeat halfway, as drum and bass has; not
    // a slow groove's busy eighths).
    if (60.0 * fps / (fit.period * 0.5) <= fastest)
    {
        const double on = combScore(loud, fit.period, fit.phase);
        const double halfway = combScore(loud, fit.period, fit.phase + fit.period * 0.5);
        if (halfway > 0.6 * on)
        {
            const auto faster = refine(onsets, fit.period * 0.5);
            const double slowTurns = alternation(low, high, fit), fastTurns = alternation(low, high, faster);
            if (debug)
                std::printf("    halfway %.2f of on: turns %.2f, twice as fast %.2f\n", halfway / juce::jmax(1.0e-9, on), slowTurns, fastTurns);
            if (faster.score > 0.0 && fastTurns > slowTurns + 0.2) fit = faster;
        }
    }

    // The tempo to a hundredth: the bar length the song repeats at best, a
    // bar later and up to four (a played beat's single hits wander; its
    // bars come round on time), within 1.5% of the beats found. Of the low
    // end's onsets (the kick keeps time best), or of all of them when the
    // song has little low end to go by.
    {
        const auto& lowOnsets = e.lowOnsets.size() == e.onsets.size() ? e.lowOnsets : e.onsets;
        const auto kicks = peaks(lowOnsets, fps);
        const double found = 60.0 * fps / fit.period;
        const auto scan = [&](const std::vector<float>& values, double& bestBpm, double& contrast)
        {
            double best = -1.0, total = 0.0;
            int count = 0;
            for (double bpm = found * 0.985; bpm <= found * 1.015; bpm += 0.01, ++count)
            {
                const double score = barRepetition(values, 240.0 * fps / bpm);
                total += score;
                if (score > best)
                {
                    best = score;
                    bestBpm = bpm;
                }
            }
            contrast = best / juce::jmax(1.0e-12, total / juce::jmax(1, count));
            return best;
        };
        double lowBpm = found, allBpm = found, lowContrast = 0.0, allContrast = 0.0;
        const double lowBest = scan(kicks, lowBpm, lowContrast);
        const double allBest = scan(onsets, allBpm, allContrast);
        const bool byKicks = lowBest > 0.0 && lowContrast >= 0.6 * allContrast;
        const auto& keeper = byKicks ? kicks : onsets;
        const double precise = byKicks ? lowBpm : allBpm, preciseScore = byKicks ? lowBest : allBest;
        if (debug)
            std::printf("    to a hundredth: kicks %.2f (stand out %.2f), all %.2f (%.2f): %.2f\n", lowBpm, lowContrast, allBpm, allContrast, precise);

        // Songs are made at a whole tempo: the whole BPM nearest, when its
        // bars come round nearly as well (a short song's bars cannot tell
        // a few tenths apart; a long one's can, so a song truly between two
        // whole tempos keeps its own).
        double bpm = precise;
        const double whole = std::round(precise);
        if (preciseScore > 0.0)
        {
            const double wholeScore = barRepetition(keeper, 240.0 * fps / whole);
            if (debug) std::printf("    whole %.0f BPM repeats %.3f as well\n", whole, wholeScore / preciseScore);
            if (wholeScore >= 0.6 * preciseScore) bpm = whole;
        }
        if (std::abs(bpm - found) > 1.0e-9) fit = phaseFor(onsets, 60.0 * fps / bpm);
    }
    const double bestPeriod = fit.period, bestPhase = fit.phase, best = fit.score;
    double phaseTotal = 0.0;
    int phases = 0;
    for (double phase = 0.0; phase < bestPeriod; phase += 0.5, ++phases) phaseTotal += combScore(onsets, bestPeriod, phase);

    // Which beat of four starts the bar. Each bar votes twice: for the beat
    // with its strongest kick, and for the beat where its sound changes most
    // from the beat before (chords change as a bar starts): every bar has
    // its say, so a few loud ones do not outweigh the rest, and a song whose
    // kick wanders is still found by its chords, or the other way round.
    const auto near = [](const std::vector<float>& values, double t)
    { return juce::jmax(at(values, t), at(values, t - 1.0), at(values, t + 1.0)); };
    constexpr int bands = Envelopes::colourBands;
    const bool hasColour = e.colour.size() == (size_t)n * bands;
    // A beat's mean colour (from frame `from` to `to`).
    const auto colourOf = [&](double from, double to)
    {
        std::vector<double> mean((size_t)bands, 0.0);
        const int a = juce::jlimit(0, n, (int)std::ceil(from)), b = juce::jlimit(0, n, (int)std::ceil(to));
        for (int i = a; i < b; ++i)
            for (int k = 0; k < bands; ++k) mean[(size_t)k] += e.colour[(size_t)i * bands + (size_t)k];
        return mean;
    };
    const auto change = [](const std::vector<double>& x, const std::vector<double>& y)
    {
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (size_t k = 0; k < x.size(); ++k)
        {
            xy += x[k] * y[k];
            xx += x[k] * x[k];
            yy += y[k] * y[k];
        }
        return xx > 0.0 && yy > 0.0 ? 1.0 - xy / std::sqrt(xx * yy) : 0.0;
    };
    int votes[4] {};
    double kickSums[4] {};
    std::vector<double> before;
    for (double barStart = bestPhase; barStart + 4.0 * bestPeriod < n - 1.0; barStart += 4.0 * bestPeriod)
    {
        double kicks[4] {}, changes[4] {};
        for (int r = 0; r < 4; ++r)
        {
            const double t = barStart + r * bestPeriod;
            kicks[r] = near(low, t);
            kickSums[r] += kicks[r];
            if (hasColour)
            {
                auto now = colourOf(t, t + bestPeriod);
                changes[r] = before.empty() ? -1.0 : change(before, now);
                before = std::move(now);
            }
        }
        const auto strongest = [](const double* values)
        {
            int best = 0;
            for (int r = 1; r < 4; ++r) if (values[r] > values[best]) best = r;
            return values[best] > 0.0 ? best : -1;
        };
        if (const int r = strongest(kicks); r >= 0) ++votes[r];
        if (hasColour)
            if (const int r = strongest(changes); r >= 0) ++votes[r];
    }
    // Each beat's share of the votes and its share of all the kicks' weight:
    // a song with one big kick a bar is found by it even when its other
    // bars' votes scatter.
    const int allVotes = votes[0] + votes[1] + votes[2] + votes[3];
    const double allKicks = kickSums[0] + kickSums[1] + kickSums[2] + kickSums[3];
    int downbeat = 0;
    double bestShare = -1.0;
    for (int r = 0; r < 4; ++r)
    {
        const double share = (allVotes > 0 ? (double)votes[r] / allVotes : 0.0) + (allKicks > 0.0 ? kickSums[r] / allKicks : 0.0);
        if (share > bestShare)
        {
            bestShare = share;
            downbeat = r;
        }
    }
    if (debug)
        for (int r = 0; r < 4; ++r)
            std::printf("    beat %d (%.3f s): %d votes, kicks %.1f\n", r + 1, (bestPhase + r * bestPeriod) / fps, votes[r], kickSums[r]);
    result.found = true;
    result.bpm = 60.0 * fps / bestPeriod;
    result.firstBeat = (bestPhase + downbeat * bestPeriod) / fps;
    const double mean = phases > 0 ? phaseTotal / phases : 0.0;
    result.confidence = (float)juce::jlimit(0.0, 1.0, (best - mean) / juce::jmax(1.0e-9, best));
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

    // Spectral flux: how much louder each band got since the frame before.
    // The onsets are of its log (quiet hits count too); the low end (below
    // about 160 Hz: kicks), the highs (above about 1.5 kHz: snares, claps,
    // hats) and the whole are of the loudness itself.
    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> hann((size_t)window, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> frame((size_t)window * 2, 0.0f), previous((size_t)window / 2 + 1, 0.0f), current(previous.size(), 0.0f);
    const int lowBins = juce::jmax(2, (int)std::floor(160.0 / (rate / window)));
    const int kickBins = juce::jmax(2, (int)std::floor(150.0 / (rate / window)));
    const int highFrom = juce::jlimit(1, (int)previous.size() - 1, (int)std::floor(1500.0 / (rate / window)));
    std::vector<float> linearPrevious(previous.size(), 0.0f);
    Envelopes e;
    // The colour's bands: log-spaced from 60 Hz to 2 kHz, each at least a bin.
    std::vector<int> bandEdges;
    for (int k = 0; k <= Envelopes::colourBands; ++k)
    {
        const double hz = 60.0 * std::pow(2000.0 / 60.0, (double)k / Envelopes::colourBands);
        bandEdges.push_back(juce::jlimit(1, (int)previous.size() - 1, (int)std::round(hz / (rate / window))));
    }
    for (int k = 1; k <= Envelopes::colourBands; ++k) bandEdges[(size_t)k] = juce::jmax(bandEdges[(size_t)k], bandEdges[(size_t)k - 1] + 1);
    e.colour.reserve(mono.size() / hop * Envelopes::colourBands + 64);
    for (size_t start = 0; start + (size_t)window <= mono.size(); start += hop)
    {
        if ((e.onsets.size() & 511) == 0 && keepGoing && !keepGoing()) return {};
        std::fill(frame.begin(), frame.end(), 0.0f);
        std::copy(mono.begin() + (long)start, mono.begin() + (long)(start + window), frame.begin());
        hann.multiplyWithWindowingTable(frame.data(), (size_t)window);
        fft.performFrequencyOnlyForwardTransform(frame.data(), true);
        float flux = 0.0f, kickFlux = 0.0f, lowFlux = 0.0f, highFlux = 0.0f, loudFlux = 0.0f;
        for (size_t bin = 1; bin < current.size(); ++bin)
        {
            current[bin] = std::log1p(1000.0f * frame[bin]);
            const float logRise = juce::jmax(0.0f, current[bin] - previous[bin]);
            flux += logRise;
            if ((int)bin <= kickBins) kickFlux += logRise;
            const float rise = juce::jmax(0.0f, frame[bin] - linearPrevious[bin]);
            linearPrevious[bin] = frame[bin];
            loudFlux += rise;
            if ((int)bin <= lowBins) lowFlux += rise;
            if ((int)bin >= highFrom) highFlux += rise;
        }
        std::swap(current, previous);
        // The first frame has nothing before it to have risen from (against
        // silence, the song's start would be a hit of its own).
        if (start == 0) flux = kickFlux = lowFlux = highFlux = loudFlux = 0.0f;
        e.onsets.push_back(flux);
        for (int k = 0; k < Envelopes::colourBands; ++k)
        {
            float band = 0.0f;
            for (int bin = bandEdges[(size_t)k]; bin < bandEdges[(size_t)k + 1] && bin < (int)previous.size(); ++bin) band += frame[(size_t)bin];
            e.colour.push_back(std::log1p(100.0f * band));
        }
        e.lowOnsets.push_back(kickFlux);
        e.low.push_back(lowFlux);
        e.high.push_back(highFlux);
        e.loud.push_back(loudFlux);
    }
    const double fps = rate / hop;
    auto result = fromEnvelopes(e, fps);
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
