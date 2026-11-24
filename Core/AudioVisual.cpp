#include "AudioVisual.h"
#include "MaterialMath.h"
#include "RenderKit.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <map>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;

float toLufs(double meanSquare)
{
    return meanSquare > 1.0e-12 ? (float)(-0.691 + 10.0 * std::log10(meanSquare)) : -70.0f;
}

// A sample as the visualizations take it. A faulty plug-in before this one
// can send NaN or infinity: left in, it would stay in the loudness filters
// and the waveform's band splits until the next prepare.
float shown(float sample)
{
    return std::isfinite(sample) ? juce::jlimit(-64.0f, 64.0f, sample) : 0.0f;
}
}

void AudioVisualFeed::prepare(double rate)
{
    const juce::SpinLock::ScopedLockType guard(lock);
    sampleRate = rate > 0.0 ? rate : 44100.0;
    columnLength = juce::jmax(1, juce::roundToInt(sampleRate / 100.0));
    blockLength = juce::jmax(1, juce::roundToInt(sampleRate / 10.0));
    // One-pole splits for the colour-coded waveform: lows < 200 Hz, highs > 2.5 kHz.
    lowCoeff = (float)std::exp(-2.0 * pi * 200.0 / sampleRate);
    highCoeff = (float)std::exp(-2.0 * pi * 2500.0 / sampleRate);
    // ITU-R BS.1770 K-weighting: high shelf then high pass.
    {
        const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan(pi * f0 / sampleRate);
        const double vh = std::pow(10.0, gain / 20.0), vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        for (auto& f : shelf)
        {
            f.b0 = (vh + vb * k / q + k * k) / a0;
            f.b1 = 2.0 * (k * k - vh) / a0;
            f.b2 = (vh - vb * k / q + k * k) / a0;
            f.a1 = 2.0 * (k * k - 1.0) / a0;
            f.a2 = (1.0 - k / q + k * k) / a0;
        }
    }
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan(pi * f0 / sampleRate);
        const double a0 = 1.0 + k / q + k * k;
        for (auto& f : highPass)
        {
            f.b0 = 1.0; f.b1 = -2.0; f.b2 = 1.0;
            f.a1 = 2.0 * (k * k - 1.0) / a0;
            f.a2 = (1.0 - k / q + k * k) / a0;
        }
    }
    scopeWrite = columnWrite = columnCount = columnFill = blockFill = blockCount = 0;
    std::fill(scopeLeft.begin(), scopeLeft.end(), 0.0f);
    std::fill(scopeRight.begin(), scopeRight.end(), 0.0f);
    current = {};
    lowState = highState = 0.0f;
    blockEnergy = 0.0;
    for (int c = 0; c < 2; ++c) { shelf[c].z1 = shelf[c].z2 = highPass[c].z1 = highPass[c].z2 = 0.0; }
}

void AudioVisualFeed::reset()
{
    prepare(sampleRate);
}

void AudioVisualFeed::process(const float* left, const float* right, int numSamples)
{
    if (left == nullptr || numSamples <= 0) return;
    if (right == nullptr) right = left;
    const juce::SpinLock::ScopedLockType guard(lock);
    for (int i = 0; i < numSamples; ++i)
    {
        const float l = shown(left[i]), r = shown(right[i]);
        scopeLeft[(size_t)scopeWrite] = l;
        scopeRight[(size_t)scopeWrite] = r;
        scopeWrite = (scopeWrite + 1) % scopeSamples;

        const float mono = 0.5f * (l + r);
        lowState = mono + (lowState - mono) * lowCoeff;
        highState = mono + (highState - mono) * highCoeff;
        const float high = mono - highState;
        const float mid = highState - lowState;
        current.peak = juce::jmax(current.peak, std::abs(mono));
        current.peakL = juce::jmax(current.peakL, std::abs(l));
        current.peakR = juce::jmax(current.peakR, std::abs(r));
        current.rmsL += l * l;
        current.rmsR += r * r;
        current.low += lowState * lowState;
        current.mid += mid * mid;
        current.high += high * high;
        if (++columnFill >= columnLength)
        {
            const float n = (float)columnFill;
            current.low = std::sqrt(current.low / n);
            current.mid = std::sqrt(current.mid / n);
            current.high = std::sqrt(current.high / n);
            current.rmsL = std::sqrt(current.rmsL / n);
            current.rmsR = std::sqrt(current.rmsR / n);
            columnRing[(size_t)columnWrite] = current;
            columnWrite = (columnWrite + 1) % maxColumns;
            columnCount = juce::jmin(columnCount + 1, maxColumns);
            current = {};
            columnFill = 0;
        }

        const float kl = highPass[0].process(shelf[0].process(l));
        const float kr = highPass[1].process(shelf[1].process(r));
        blockEnergy += (double)kl * kl + (double)kr * kr;
        if (++blockFill >= blockLength)
        {
            blocks[(size_t)(blockCount % (int)blocks.size())] = blockEnergy / (double)blockFill;
            ++blockCount;
            blockEnergy = 0.0;
            blockFill = 0;
        }
    }
}

std::shared_ptr<const AudioVisualFrame> AudioVisualFeed::snapshot() const
{
    auto frame = std::make_shared<AudioVisualFrame>();
    // Everything is allocated before the lock: the audio thread waits on it.
    frame->left.resize(scopeSamples);
    frame->right.resize(scopeSamples);
    frame->columns.resize(maxColumns);
    std::vector<double> energies;
    energies.reserve(blocks.size());
    {
        const juce::SpinLock::ScopedLockType guard(lock);
        frame->sampleRate = sampleRate;
        // Oldest first: the part after the write position, then the part before.
        const size_t tail = (size_t)(scopeSamples - scopeWrite);
        std::copy(scopeLeft.begin() + scopeWrite, scopeLeft.end(), frame->left.begin());
        std::copy(scopeLeft.begin(), scopeLeft.begin() + scopeWrite, frame->left.begin() + (long)tail);
        std::copy(scopeRight.begin() + scopeWrite, scopeRight.end(), frame->right.begin());
        std::copy(scopeRight.begin(), scopeRight.begin() + scopeWrite, frame->right.begin() + (long)tail);
        frame->columns.resize((size_t)columnCount);
        for (int i = 0; i < columnCount; ++i)
            frame->columns[(size_t)i] = columnRing[(size_t)((columnWrite - columnCount + i + maxColumns) % maxColumns)];
        frame->historyEnd = blockCount;
        frame->historyPhase = blockLength > 0 ? (float)blockFill / (float)blockLength : 0.0f;
        const int stored = juce::jmin(blockCount, (int)blocks.size());
        energies.resize((size_t)stored);
        for (int i = 0; i < stored; ++i)
            energies[(size_t)i] = blocks[(size_t)((blockCount - stored + i) % (int)blocks.size())];
    }
    const auto meanOfLast = [&](int count)
    {
        count = juce::jmin(count, (int)energies.size());
        if (count <= 0) return 0.0;
        double sum = 0.0;
        for (int i = (int)energies.size() - count; i < (int)energies.size(); ++i) sum += energies[(size_t)i];
        return sum / count;
    };
    frame->momentary = toLufs(meanOfLast(4));   // 400 ms
    {
        constexpr int historyBlocks = 600, window = 10;
        const int count = (int)energies.size();
        for (int i = juce::jmax(0, count - historyBlocks); i < count; ++i)
        {
            double sum = 0.0;
            int used = 0;
            for (int k = juce::jmax(0, i - window + 1); k <= i; ++k) { sum += energies[(size_t)k]; ++used; }
            frame->history.push_back(toLufs(used > 0 ? sum / used : 0.0));
        }
    }
    frame->shortTerm = toLufs(meanOfLast(30));  // 3 s
    // Integrated: 400 ms windows every 100 ms, absolute gate -70 LUFS, then a
    // relative gate 10 LU below the gated mean.
    std::vector<double> windows;
    for (size_t i = 3; i < energies.size(); ++i)
    {
        const double window = (energies[i] + energies[i - 1] + energies[i - 2] + energies[i - 3]) * 0.25;
        if (toLufs(window) > -70.0f) windows.push_back(window);
    }
    if (!windows.empty())
    {
        double sum = 0.0;
        for (auto w : windows) sum += w;
        const float relativeGate = toLufs(sum / (double)windows.size()) - 10.0f;
        double gated = 0.0;
        int kept = 0;
        for (auto w : windows)
            if (toLufs(w) > relativeGate) { gated += w; ++kept; }
        frame->integrated = kept > 0 ? toLufs(gated / kept) : -70.0f;
    }
    return frame;
}

namespace AudioVisual
{
std::shared_ptr<const AudioVisualFrame> demoFrame()
{
    static const auto frame = []
    {
        constexpr double rate = 48000.0;
        AudioVisualFeed feed;
        feed.prepare(rate);
        std::vector<float> left((size_t)(rate * 4.0)), right(left.size());
        juce::Random random(7);
        const double twoPi = juce::MathConstants<double>::twoPi;
        for (size_t i = 0; i < left.size(); ++i)
        {
            const double t = (double)i / rate;
            const double beat = std::fmod(t, 0.5);                       // 120 BPM
            const double kick = std::exp(-beat * 18.0) * std::sin(twoPi * (55.0 + 90.0 * std::exp(-beat * 30.0)) * beat);
            const double chord = (std::sin(twoPi * 220.0 * t) + std::sin(twoPi * 277.2 * t) + std::sin(twoPi * 329.6 * t)) / 3.0;
            const double hat = std::fmod(t + 0.25, 0.5) < 0.03 ? random.nextFloat() * 2.0 - 1.0 : 0.0;
            left[i] = (float)(0.55 * kick + 0.22 * chord + 0.12 * hat);
            right[i] = (float)(0.55 * kick + 0.18 * chord * std::cos(twoPi * 0.3 * t) - 0.1 * hat);
        }
        feed.process(left.data(), right.data(), (int)left.size());
        return feed.snapshot();
    }();
    return frame;
}

bool active(const CreativeEffects& e, Layer layer)
{
    // Bypassed pages do not count: nothing of theirs is drawn or fed.
    const auto on = [](float amount, float bypass) { return amount > 0.0f && bypass < 1.0f; };
    const bool tube = on(e.scAmount, e.bypViz) || on(e.wfAmount, e.bypViz) || on(e.luAmount, e.bypLoud);
    const bool overlay = on(e.vmAmount, e.bypMeter) || on(e.spAmount, e.bypSpec) || on(e.stAmount, e.bypStereo)
                      || on(e.skAmount, e.bypLoud) || on(e.auAmount, e.bypLoud);
    return layer == Layer::tube ? tube : layer == Layer::overlay ? overlay : tube || overlay;
}

namespace
{
float toDb(float amplitude) { return amplitude > 1.0e-6f ? 20.0f * std::log10(amplitude) : -120.0f; }
}

ChannelLevels levels(const AudioVisualFrame& frame, bool right)
{
    ChannelLevels result;
    const auto& columns = frame.columns;
    const int count = (int)columns.size();
    for (int k = juce::jmax(0, count - 300); k < count; ++k)
    {
        const auto& column = columns[(size_t)k];
        const float age = (float)(count - 1 - k) * 0.01f;
        const float peak = toDb(right ? column.peakR : column.peakL);
        result.peak = juce::jmax(result.peak, peak - 24.0f * age);         // 24 dB/s fall.
        if (age <= 1.5f) result.hold = juce::jmax(result.hold, peak);
    }
    return result;
}

std::vector<float> spectrum(const AudioVisualFrame& frame, int fftOrder, float smoothing, float tilt, int points)
{
    std::vector<float> result((size_t)juce::jmax(2, points), -120.0f);
    fftOrder = juce::jlimit(8, 13, fftOrder);
    const int size = 1 << fftOrder;
    const int available = (int)juce::jmin(frame.left.size(), frame.right.size());
    if (available < size || frame.sampleRate <= 0.0) return result;

    // One FFT and window per size and thread (renders run on several threads).
    thread_local std::map<int, std::unique_ptr<juce::dsp::FFT>> ffts;
    thread_local std::map<int, std::vector<float>> windows;
    auto& fft = ffts[fftOrder];
    if (fft == nullptr) fft = std::make_unique<juce::dsp::FFT>(fftOrder);
    auto& window = windows[fftOrder];
    if ((int)window.size() != size)
    {
        window.resize((size_t)size);
        for (int i = 0; i < size; ++i)
            window[(size_t)i] = 0.5f - 0.5f * (float)std::cos(2.0 * pi * i / (size - 1));
    }

    // Smoothing averages windows going back in time (newest weighs most).
    const int hop = size / 4;
    const int windowCount = juce::jmin(16, 1 + (available - size) / hop);
    const float decay = smoothing <= 0.0f ? 0.0f : 0.92f * std::pow(juce::jlimit(0.0f, 1.0f, smoothing), 0.6f);
    const int bins = size / 2 + 1;
    std::vector<double> power((size_t)bins, 0.0);
    std::vector<float> buffer((size_t)size * 2);
    double weightSum = 0.0, weight = 1.0;
    for (int k = 0; k < windowCount && weight > 0.02; ++k, weight *= decay)
    {
        const int start = available - size - k * hop;
        for (int i = 0; i < size; ++i)
            buffer[(size_t)i] = 0.5f * (frame.left[(size_t)(start + i)] + frame.right[(size_t)(start + i)]) * window[(size_t)i];
        std::fill(buffer.begin() + size, buffer.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform(buffer.data(), true);
        for (int b = 0; b < bins; ++b) power[(size_t)b] += weight * (double)buffer[(size_t)b] * buffer[(size_t)b];
        weightSum += weight;
        if (decay <= 0.0f) break;
    }
    // A full-scale sine peaks at size / 4 through a Hann window.
    const double reference = (double)size * 0.25;
    const auto binAt = [&](double hz) { return hz * size / frame.sampleRate; };
    const auto powerAt = [&](double bin)
    {
        bin = juce::jlimit(0.0, (double)(bins - 1), bin);
        const int lo = (int)std::floor(bin);
        const int hi = juce::jmin(bins - 1, lo + 1);
        const double t = bin - lo;
        return power[(size_t)lo] * (1.0 - t) + power[(size_t)hi] * t;
    };
    const int count = (int)result.size();
    for (int i = 0; i < count; ++i)
    {
        const double position = (double)i / (count - 1);
        const double hz = 20.0 * std::pow(1000.0, position);
        // Where a point spans several bins (highs), take the strongest.
        const double below = 20.0 * std::pow(1000.0, position - 0.5 / (count - 1));
        const double above = 20.0 * std::pow(1000.0, position + 0.5 / (count - 1));
        double p = powerAt(binAt(hz));
        for (int b = (int)std::ceil(binAt(below)); b <= (int)std::floor(binAt(above)) && b < bins; ++b)
            p = juce::jmax(p, power[(size_t)b]);
        p /= juce::jmax(1.0e-9, weightSum);
        const double db = p > 1.0e-20 ? 10.0 * std::log10(p) - 20.0 * std::log10(reference) : -120.0;
        result[(size_t)i] = (float)(db + tilt * std::log2(hz / 1000.0));
    }
    return result;
}

namespace
{
juce::Colour tint(float hue, float amount, float alpha)
{
    return juce::Colours::white.interpolatedWith(juce::Colour::fromHSV(hue / 360.0f, 0.8f, 1.0f, 1.0f), amount)
        .withAlpha(juce::jlimit(0.0f, 1.0f, alpha));
}

// Past either end of a row of `count` things (bars, towers, spectrum points)
// the row carries on as its mirror image, so it continues without a seam.
int reflected(int index, int count)
{
    if (count < 2) return 0;
    const int period = 2 * (count - 1);
    index = ((index % period) + period) % period;
    return index < count ? index : period - index;
}

void drawScope(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha,
               float overscan)
{
    constexpr int points = 512;
    const int available = (int)f.left.size();
    if (available < points) return;
    const float width = w * e.scSize;
    const juce::Point<float> centre { w * 0.5f, h * 0.5f + e.scY * h * 0.4f };
    const float amplitude = h * 0.22f * e.scGain;
    const float radius = juce::jmin(w, h) * 0.25f * (0.4f + e.scSize);
    const float thickness = 1.0f + e.scWidth * h * 0.012f;
    const int trails = 1 + juce::roundToInt(e.scTrails * 5.0f);
    // Circle bends the trace into a ring whose two ends meet at the top. They
    // would join with a jump, so the last stretch is pulled (with Circle)
    // towards the samples just before the first: the ring closes as one
    // continuous loop.
    constexpr int seam = 64;
    const float closing = juce::jlimit(0.0f, 1.0f, e.scCircle);
    for (int trail = trails - 1; trail >= 0; --trail)
    {
        // Older windows fade out behind the newest, like phosphor persistence.
        const int end = available - trail * 96;
        if (end - points * 2 - seam * 2 < 0) continue;
        juce::Path path;
        // A straight trace that reaches the frame's edges carries on past
        // them as its mirror image (a circle or an XY figure is whole).
        const bool straight = e.scCircle <= 0.0f && e.scXY <= 0.0f && width >= w * 0.98f;
        const int extra = straight ? juce::jmax(0, (int)std::ceil(((w - width) * -0.5f + overscan) / width * (float)(points - 1))) : 0;
        for (int step = -extra; step < points + extra; ++step)
        {
            const int k = reflected(step, points);
            const int index = end - points * 2 + k * 2;
            float l = f.left[(size_t)index], r = f.right[(size_t)index];
            if (closing > 0.0f && k >= points - seam)
            {
                const float u = (float)(k - (points - seam) + 1) / (float)seam; // up to 1 at the last point
                const float pull = closing * 0.5f * (1.0f - std::cos(u * juce::MathConstants<float>::pi));
                const int before = index - points * 2; // the last point takes the sample before the first
                l += (f.left[(size_t)before] - l) * pull;
                r += (f.right[(size_t)before] - r) * pull;
            }
            l *= e.scGain;
            r *= e.scGain;
            const float t = (float)step / (float)(points - 1);
            const juce::Point<float> line { centre.x + (t - 0.5f) * width, centre.y - (l + r) * 0.5f * amplitude };
            // Around the ring the last point sits one step before the first.
            const float angle = (float)k / (float)points * juce::MathConstants<float>::twoPi - juce::MathConstants<float>::halfPi;
            const float ringRadius = radius * (1.0f + (l + r) * 0.25f);
            const juce::Point<float> ring { centre.x + std::cos(angle) * ringRadius, centre.y + std::sin(angle) * ringRadius };
            const juce::Point<float> xy { centre.x + (l - r) * 0.7071f * radius * 1.4f,
                                          centre.y - (l + r) * 0.7071f * radius * 1.4f };
            auto p = line + (ring - line) * e.scCircle;
            p = p + (xy - p) * e.scXY;
            if (step == -extra) path.startNewSubPath(p); else path.lineTo(p);
        }
        if (closing >= 0.999f) path.closeSubPath();
        g.setColour(tint(e.scHue, e.scColour, alpha * e.scAmount * (1.0f - (float)trail / (float)(trails + 1))));
        g.strokePath(path, juce::PathStrokeType(thickness * (trail == 0 ? 1.0f : 0.7f), juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }
}

void drawWaveform(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha,
                  float overscan)
{
    const int wanted = juce::jlimit(10, (int)f.columns.size(), juce::roundToInt(e.wfSeconds * 100.0f));
    if ((int)f.columns.size() < 2) return;
    const int first = (int)f.columns.size() - wanted;
    const float bandY = h * 0.5f + e.wfY * h * 0.45f;
    const float bandHeight = h * 0.25f * e.wfHeight;
    const juce::Point<float> centre { w * 0.5f, h * 0.5f };
    const float ringRadius = juce::jmin(w, h) * (0.22f + 0.12f * (e.wfY + 1.0f) * 0.5f);
    const float ringLength = juce::jmin(w, h) * 0.3f * e.wfHeight;
    const bool mirror = e.wfMirror >= 0.5f;
    const float barWidth = juce::jmax(1.0f, w / (float)wanted * 0.9f);
    // The band continues past the frame's edges (not the ring, which is whole).
    const int extra = e.wfRing < 0.999f ? (int)std::ceil(overscan / w * (float)(wanted - 1)) : 0;
    for (int i = -extra; i < wanted + extra; ++i)
    {
        // Left of the frame is the sound before it, if there was any; the
        // rest carries on as the band's mirror image.
        const bool beyond = i < 0 || i >= wanted;
        const auto& column = f.columns[(size_t)(i < 0 && first + i >= 0 ? first + i : first + reflected(i, wanted))];
        const float level = juce::jlimit(0.0f, 1.0f, column.peak * 1.2f);
        const float t = (float)i / (float)(wanted - 1);
        // Band bar and ring spoke; Ring morphs one into the other.
        const float x = t * w;
        juce::Point<float> a0 { x, bandY - level * bandHeight }, a1 { x, mirror ? bandY + level * bandHeight : bandY };
        const float angle = t * juce::MathConstants<float>::twoPi - juce::MathConstants<float>::halfPi;
        const juce::Point<float> dir { std::cos(angle), std::sin(angle) };
        juce::Point<float> b0 = centre + dir * (ringRadius + level * ringLength);
        juce::Point<float> b1 = centre + dir * (mirror ? ringRadius - level * ringLength * 0.5f : ringRadius);
        const auto p0 = a0 + (b0 - a0) * e.wfRing, p1 = a1 + (b1 - a1) * e.wfRing;
        const float top = juce::jmax(column.low, juce::jmax(column.mid, column.high), 1.0e-6f);
        const auto coded = juce::Colour::fromFloatRGBA(column.low / top, column.mid / top, column.high / top, 1.0f);
        g.setColour(juce::Colours::white.interpolatedWith(coded, e.wfColour)
                        .withAlpha(juce::jlimit(0.0f, 1.0f, alpha * e.wfAmount * (beyond ? 1.0f - e.wfRing : 1.0f))));
        g.drawLine({ p0, p1 }, barWidth);
    }
}

juce::Colour rgb(float r, float g, float b, float alpha)
{
    return juce::Colour::fromFloatRGBA(r, g, b, juce::jlimit(0.0f, 1.0f, alpha));
}

juce::Colour hued(float hue, float alpha, float saturation = 0.85f)
{
    return juce::Colour::fromHSV(std::fmod(hue + 360.0f, 360.0f) / 360.0f, saturation, 1.0f, juce::jlimit(0.0f, 1.0f, alpha));
}

// Classic meter colours: green, yellow at -18 dB, red at 0 dB.
juce::Colour meterColour(float db, float alpha)
{
    const float hue = db <= -24.0f ? 120.0f : db <= -18.0f ? juce::jmap(db, -24.0f, -18.0f, 120.0f, 60.0f)
                                             : juce::jmap(juce::jmin(db, 0.0f), -18.0f, 0.0f, 60.0f, 0.0f);
    return hued(hue, alpha, 0.9f);
}

void drawLevelMeters(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f,
                     float alpha, double time)
{
    const float a = alpha * e.vmAmount;
    const float length = h * e.vmLength, top = (h - length) * 0.5f, bottom = top + length;
    const float meterWidth = w * (0.01f + 0.035f * e.vmWidth), margin = w * 0.03f;
    const float floorDb = juce::jmin(-6.0f, e.vmFloor);
    const auto fraction = [&](float db) { return juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb); };
    const int style = juce::jlimit(0, 2, (int)std::lround(e.vmStyle));
    for (int channel = 0; channel < 2; ++channel)
    {
        const float x = channel == 0 ? margin : w - margin - meterWidth;
        const auto level = levels(f, channel == 1);
        const float lit = fraction(level.peak), hold = fraction(level.hold);
        const juce::Rectangle<float> track(x, top, meterWidth, length);
        if (style == 0)
        {
            // LED segments.
            constexpr int segments = 32;
            const float gap = juce::jmax(1.0f, length * 0.006f);
            const float segment = (length - gap * (segments - 1)) / segments;
            const int holdSegment = juce::jlimit(0, segments - 1, (int)std::floor(hold * segments - 0.001f));
            for (int k = 0; k < segments; ++k)
            {
                const float db = floorDb + (k + 0.5f) / segments * -floorDb;
                const bool on = lit >= (k + 0.5f) / segments;
                const bool held = e.vmHold >= 0.5f && k == holdSegment && hold > 0.0f;
                const float y = bottom - (k + 1) * segment - k * gap;
                g.setColour(meterColour(db, a * (on || held ? 1.0f : 0.12f)));
                g.fillRect(x, y, meterWidth, segment);
            }
        }
        else if (style == 1)
        {
            g.setColour(rgb(1, 1, 1, a * 0.08f));
            g.fillRect(track);
            juce::ColourGradient gradient(hued(e.vmBottomHue, a), x, bottom, hued(e.vmTopHue, a), x, top, false);
            g.setGradientFill(gradient);
            g.fillRect(x, bottom - lit * length, meterWidth, lit * length);
            if (e.vmHold >= 0.5f && hold > 0.0f)
            {
                g.setGradientFill(gradient);
                g.fillRect(x, bottom - hold * length - 1.5f, meterWidth, 3.0f);
            }
        }
        else
        {
            // Background: neutral light moves the background toward the words'
            // colour, so it brightens a dark background and darkens a light one.
            const bool hologram = e.vmHologram >= 0.5f;
            const float flicker = hologram ? 0.9f + 0.1f * (float)std::sin(time * 47.0 + channel * 1.7) : 1.0f;
            g.setColour(rgb(1, 1, 1, a * 0.06f));
            g.fillRect(track);
            const juce::Rectangle<float> bar(x, bottom - lit * length, meterWidth, lit * length);
            if (hologram)
            {
                g.setColour(rgb(1, 1, 1, a * 0.05f));
                g.fillRect(bar.expanded(meterWidth * 0.35f, 0.0f));   // A soft halo.
                const float pitch = juce::jmax(2.0f, h / 240.0f);
                for (float y = bar.getY(); y < bar.getBottom(); y += pitch * 2.0f)
                {
                    g.setColour(rgb(1, 1, 1, a * 0.42f * flicker));
                    g.fillRect(x, y, meterWidth, juce::jmin(pitch, bar.getBottom() - y));
                    g.setColour(rgb(1, 1, 1, a * 0.2f * flicker));
                    g.fillRect(x, y + pitch, meterWidth, juce::jmax(0.0f, juce::jmin(pitch, bar.getBottom() - y - pitch)));
                }
                // Colour fringe on the edges, as if projected.
                const float fringe = juce::jmax(1.0f, meterWidth * 0.08f);
                g.setColour(rgb(1.0f, 0.25f, 0.4f, a * 0.45f * flicker));
                g.fillRect(bar.getX() - fringe, bar.getY(), fringe, bar.getHeight());
                g.setColour(rgb(0.25f, 0.9f, 1.0f, a * 0.45f * flicker));
                g.fillRect(bar.getRight(), bar.getY(), fringe, bar.getHeight());
                g.setColour(rgb(1, 1, 1, a * 0.7f * flicker));
                g.drawRect(track, 1.0f);
            }
            else
            {
                g.setColour(rgb(1, 1, 1, a * 0.38f));
                g.fillRect(bar);
            }
            if (e.vmHold >= 0.5f && hold > 0.0f)
            {
                g.setColour(rgb(1, 1, 1, a * 0.8f * flicker));
                g.fillRect(x, bottom - hold * length - 1.5f, meterWidth, 3.0f);
            }
        }
        // Scale: a tick every 6 dB on the inner side, and the channel.
        g.setColour(rgb(1, 1, 1, a * 0.35f));
        const float tickX = channel == 0 ? x + meterWidth + 2.0f : x - 2.0f - meterWidth * 0.25f;
        for (float db = 0.0f; db >= floorDb; db -= 6.0f)
            g.fillRect(tickX, bottom - fraction(db) * length - 0.5f, meterWidth * 0.25f, 1.0f);
        g.setColour(rgb(1, 1, 1, a * 0.6f));
        g.setFont(juce::FontOptions(juce::jmax(8.0f, h * 0.022f), juce::Font::bold));
        g.drawText(channel == 0 ? "L" : "R", juce::Rectangle<float>(x - meterWidth, bottom + 2.0f, meterWidth * 3.0f, h * 0.03f),
                   juce::Justification::centredTop, false);
    }
}

void drawLoudness(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const auto level = [](float lufs) { return juce::jlimit(0.0f, 1.0f, (lufs + 60.0f) / 60.0f); };
    const float momentary = level(f.momentary), shortTerm = level(f.shortTerm), target = level(e.luTarget);
    const float excess = juce::jmax(0.0f, f.momentary - e.luTarget); // LU above the target
    // Style turns the sun into the moon: one fades out as the other fades in.
    const float sun = alpha * e.luAmount * (1.0f - e.luStyle);
    const float moon = alpha * e.luAmount * e.luStyle;
    const auto colour = [&](float a) { return tint(e.luHue, e.luColour, a); };
    const juce::Point<float> centre { w * 0.5f, h * 0.5f };
    const float full = juce::jmin(w, h) * 0.45f * (0.4f + e.luSize);
    const float radius = full * momentary;
    if (sun > 0.001f)
    {
        // The sun's light fills the disc (momentary loudness); Glow sets how
        // brightly it shines and how soft it is: 50% is the usual light, 100%
        // twice as much; towards 0% it becomes a dimmer, crisp disc. The sun
        // never disappears.
        if (radius > 1.0f)
        {
            const float soft = juce::jmin(1.0f, 2.0f * e.luGlow);
            const float centreLight = e.luGlow <= 0.5f ? 0.2f + 0.7f * e.luGlow : 0.55f + 1.1f * (e.luGlow - 0.5f);
            const float edgeLight = 0.2f * (1.0f - soft);
            juce::ColourGradient light(colour(sun * centreLight), centre.x, centre.y,
                                       colour(sun * edgeLight), centre.x + radius, centre.y, true);
            g.setGradientFill(light);
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        }
        // The ring (short-term loudness, so it holds its size): Edge glow sets its
        // brightness and the soft light around it, from a faint line at 0%.
        const float ring = full * shortTerm;
        if (e.luEdge > 0.001f && ring > 1.0f)
        {
            const float spread = ring * (0.04f + 0.16f * e.luEdge), outer = ring + spread;
            const float peak = sun * 0.65f * juce::square(e.luEdge);
            juce::ColourGradient halo(colour(0.0f), centre.x, centre.y, colour(0.0f), centre.x + outer, centre.y, true);
            halo.addColour((ring - spread) / outer, colour(0.0f));
            halo.addColour((ring - spread * 0.5f) / outer, colour(peak * 0.3f));
            halo.addColour(ring / outer, colour(peak));
            halo.addColour((ring + spread * 0.5f) / outer, colour(peak * 0.3f));
            g.setGradientFill(halo);
            g.fillEllipse(juce::Rectangle<float>(outer * 2.0f, outer * 2.0f).withCentre(centre));
        }
        g.setColour(colour(sun * (0.2f + 0.6f * e.luEdge)));
        g.drawEllipse(juce::Rectangle<float>(ring * 2.0f, ring * 2.0f).withCentre(centre), 1.5f);
        // The target ring, dashed; past it, rays flare out.
        const float targetRadius = full * target;
        for (int d = 0; d < 48; d += 2)
        {
            const float a0 = (float)d / 48.0f * juce::MathConstants<float>::twoPi;
            const float a1 = (float)(d + 1) / 48.0f * juce::MathConstants<float>::twoPi;
            g.setColour(colour(sun * (0.14f + 0.42f * e.luEdge)));
            g.drawLine(centre.x + std::cos(a0) * targetRadius, centre.y + std::sin(a0) * targetRadius,
                       centre.x + std::cos(a1) * targetRadius, centre.y + std::sin(a1) * targetRadius, 1.0f);
        }
        if (excess > 0.0f)
            for (int ray = 0; ray < 24; ++ray)
            {
                const float a = (float)ray / 24.0f * juce::MathConstants<float>::twoPi;
                const float length = targetRadius + full * juce::jmin(0.6f, excess / 12.0f) * (ray % 2 == 0 ? 1.0f : 0.6f);
                g.setColour(colour(sun * 0.6f));
                g.drawLine(centre.x + std::cos(a) * targetRadius, centre.y + std::sin(a) * targetRadius,
                           centre.x + std::cos(a) * length, centre.y + std::sin(a) * length, 2.0f);
            }
    }
    if (moon > 0.001f && radius > 1.0f)
    {
        // A crescent moon: the disc minus a shadow disc offset to the lower
        // right, with faint earthshine on the rest, a few craters and a halo
        // that brightens past the target.
        // Edge glow: 1 at 50% (the classic halo), 2 at 100%; below 50% it falls
        // off quadratically, so low settings hug the disc.
        const float glowScale = e.luEdge <= 0.5f ? juce::square(2.0f * e.luEdge) : 2.0f * e.luEdge;
        const float halo = moon * (0.22f + 0.4f * juce::jmin(1.0f, excess / 8.0f)) * glowScale;
        const float haloReach = radius * (1.0f + 0.9f * glowScale);
        if (halo > 0.001f)
        {
            // The halo is light around the moon's edge: nothing at the centre (a
            // peak there would shine through the shadow as a bloom), strongest
            // at the rim, fading out to its reach.
            juce::ColourGradient glow(colour(0.0f), centre.x, centre.y, colour(0.0f), centre.x + haloReach, centre.y, true);
            glow.addColour(juce::jmin(0.98f, radius * 0.75f / haloReach), colour(0.0f));
            glow.addColour(juce::jmin(0.99f, radius / haloReach), colour(halo));
            g.setGradientFill(glow);
            g.fillEllipse(juce::Rectangle<float>(haloReach * 2.0f, haloReach * 2.0f).withCentre(centre));
        }
        // Glow sets how brightly the moon shines: 50% is the usual light, 100%
        // nearly twice as much, 0% a faint moon.
        const float shine = e.luGlow <= 0.5f ? 0.35f + 1.3f * e.luGlow : 1.0f + 1.6f * (e.luGlow - 0.5f);
        g.setColour(colour(moon * 0.12f * shine));
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        const juce::Point<float> towards { 0.8f, 0.6f };
        const float offset = radius * 0.62f;
        const float half = offset * 0.5f / radius; // cos of the intersection angle
        const float theta0 = std::acos(juce::jlimit(-1.0f, 1.0f, half));
        const float base = std::atan2(towards.y, towards.x);
        const juce::Point<float> shadowCentre = centre + towards * offset;
        juce::Path crescent;
        constexpr int steps = 48;
        for (int k = 0; k <= steps; ++k)
        {
            // The lit edge: the far side of the disc.
            const float a = base + theta0 + (juce::MathConstants<float>::twoPi - 2.0f * theta0) * (float)k / steps;
            const auto p = centre + juce::Point<float>(std::cos(a), std::sin(a)) * radius;
            if (k == 0) crescent.startNewSubPath(p); else crescent.lineTo(p);
        }
        for (int k = 0; k <= steps; ++k)
        {
            // The terminator: the shadow disc's edge facing the centre.
            const float a = base + juce::MathConstants<float>::pi + theta0 - 2.0f * theta0 * (float)k / steps;
            crescent.lineTo(shadowCentre + juce::Point<float>(std::cos(a), std::sin(a)) * radius);
        }
        crescent.closeSubPath();
        juce::ColourGradient body(colour(juce::jmin(1.0f, moon * 0.95f * shine)), centre.x - radius * 0.6f, centre.y - radius * 0.5f,
                                  colour(juce::jmin(1.0f, moon * 0.55f * shine)), centre.x + radius * 0.3f, centre.y + radius * 0.4f, false);
        g.setGradientFill(body);
        g.fillPath(crescent);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(crescent);
            g.setColour(colour(moon * 0.22f));
            const float craters[][3] { { -0.55f, -0.2f, 0.16f }, { -0.3f, 0.35f, 0.1f }, { -0.7f, 0.25f, 0.08f }, { -0.2f, -0.6f, 0.07f } };
            for (const auto& c : craters)
                g.fillEllipse(juce::Rectangle<float>(radius * c[2] * 2.0f, radius * c[2] * 2.0f)
                                  .withCentre(centre + juce::Point<float>(c[0], c[1]) * radius));
        }
        g.setColour(colour(moon * 0.35f));
        g.drawEllipse(juce::Rectangle<float>(full * shortTerm * 2.0f, full * shortTerm * 2.0f).withCentre(centre), 1.0f);
    }
}


// 0-1 for a loudness in LUFS, weighted towards loud audio: 0 at 20 LU
// below the target, rising slowly, and only 1 at 8 LU above it. A song
// mastered near the target (-12 LUFS at a -14 target) sits around the
// middle, so its loudest moments still stand out.
float loudnessLevel(float lufs, float target)
{
    const float linear = juce::jlimit(0.0f, 1.0f, (lufs - (target - 20.0f)) / 28.0f);
    return std::pow(linear, 2.2f);
}

// The colour for this song so far: quiet to loud by integrated loudness
// (from 12 LU below the target to the target), or the quiet colour alone.
juce::Colour loudnessColour(float quietHue, float loudHue, bool shift, const AudioVisualFrame& f, float target)
{
    if (!shift || f.integrated <= -69.9f) return hued(quietHue, 1.0f);
    const float t = juce::jlimit(0.0f, 1.0f, (f.integrated - (target - 12.0f)) / 12.0f);
    // Along the shorter way round the colour wheel.
    const float delta = std::remainder(loudHue - quietHue, 360.0f);
    return hued(quietHue + delta * t, 1.0f);
}

// Band levels for this moment (0-1): bass, mids and treble, from the last
// 50 ms of the waveform columns, weighted towards loud audio.
std::array<float, 3> bandLevels(const AudioVisualFrame& f)
{
    std::array<double, 3> energy {};
    const int count = (int)f.columns.size();
    int used = 0;
    for (int k = juce::jmax(0, count - 5); k < count; ++k, ++used)
    {
        const auto& column = f.columns[(size_t)k];
        energy[0] += column.low * column.low;
        energy[1] += column.mid * column.mid;
        energy[2] += column.high * column.high;
    }
    std::array<float, 3> result {};
    for (int b = 0; b < 3; ++b)
    {
        const double rms = used > 0 ? std::sqrt(energy[(size_t)b] / used) : 0.0;
        const float db = rms > 1.0e-7 ? 20.0f * (float)std::log10(rms) : -140.0f;
        // -40 .. -6 dBFS: below -40 counts as silence (the band filters let a
        // little of the neighbouring bands through).
        result[(size_t)b] = std::pow(juce::jlimit(0.0f, 1.0f, (db + 40.0f) / 34.0f), 1.6f);
    }
    return result;
}

void drawSkyline(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha,
                 double time, float overscan, float below, const std::array<float, 3>& bands)
{
    // A night skyline in the style of a stylised city screensaver: dark,
    // softly graded towers against a horizon glow, a dimmer row behind,
    // rooftop details, and warm windows that flicker with the music.
    const float a = alpha * e.skAmount;
    const int count = (int)f.history.size();
    if (count < 2) return;
    const float moment = loudnessLevel(f.momentary, e.luTarget);
    const int flickerStep = (int)std::floor(time * 12.0);
    constexpr int blocksPerBuilding = 5; // Half a second each.
    const int buildings = juce::jlimit(4, 120, juce::roundToInt(e.skSeconds * 2.0f));
    const float buildingWidth = w / (float)buildings;
    const auto colour = loudnessColour(e.skQuietHue, e.skLoudHue, e.skShift >= 0.5f, f, e.luTarget);
    const float hue = colour.getHue();
    const auto shade = [&](float saturation, float value, float opacity)
    {
        return juce::Colour::fromHSV(hue, saturation, value, juce::jlimit(0.0f, 1.0f, opacity));
    };
    const float scroll = ((float)(f.historyEnd % blocksPerBuilding) + f.historyPhase) / (float)blocksPerBuilding;
    const int newest = f.historyEnd / blocksPerBuilding;
    const float baseline = h;
    const float maxHeight = h * 0.6f * e.skHeight;

    // Horizon glow: the city lights up the sky behind it.
    {
        const float top = baseline - maxHeight * 1.5f;
        juce::ColourGradient sky(shade(0.55f, 0.9f, a * (0.22f + 0.18f * moment)), 0.0f, baseline,
                                 shade(0.55f, 0.9f, 0.0f), 0.0f, top, false);
        g.setGradientFill(sky);
        g.fillRect(-overscan, top, w + overscan * 2.0f, baseline - top + below);
    }

    // Back row: a slower, dimmer silhouette (parallax), breathing a little
    // with the last few seconds of loudness.
    {
        const float shortLevel = loudnessLevel(f.shortTerm, e.luTarget);
        const float backWidth = buildingWidth * 1.35f;
        const float travelled = ((float)newest + scroll) * buildingWidth * 0.4f;
        const int first = (int)std::floor((travelled - overscan) / backWidth);
        for (int k = 0; k <= (int)((w + overscan * 2.0f) / backWidth) + 1; ++k)
        {
            const int index = first + k;
            const float x = (float)index * backWidth - travelled;
            const float height = maxHeight * (0.35f + 0.55f * MaterialMath::hash(index, 211)) * (0.75f + 0.25f * shortLevel);
            const float inset = backWidth * 0.08f * MaterialMath::hash(index, 223);
            const juce::Rectangle<float> body(x + inset, baseline - height, backWidth - inset * 2.0f, height + below);
            juce::ColourGradient fill(shade(0.45f, 0.26f, a * 0.9f), 0.0f, body.getY(), shade(0.5f, 0.14f, a * 0.9f), 0.0f, baseline, false);
            g.setGradientFill(fill);
            g.fillRect(body);
        }
    }

    // Front row: one tower per half second of loudness. Past the frame's
    // left edge stand the towers of the loudness before that; its right edge
    // is now, so nothing is built past it yet (the back row and the glow
    // carry on there).
    const int extra = (int)std::ceil(overscan / buildingWidth);
    for (int k = 0; k <= buildings + extra; ++k)
    {
        const int building = newest - k;
        const int endBlock = building * blocksPerBuilding - 1 - (f.historyEnd - count);
        if (endBlock < 0 || endBlock >= count) continue;
        float lufs = -70.0f;
        for (int b = juce::jmax(0, endBlock - blocksPerBuilding + 1); b <= endBlock; ++b) lufs = juce::jmax(lufs, f.history[(size_t)b]);
        const float level = loudnessLevel(lufs, e.luTarget);
        if (level <= 0.01f) continue;
        const float right = w - ((float)k - 1.0f + scroll) * buildingWidth;
        const float gap = juce::jmax(1.0f, buildingWidth * 0.06f);
        // (The tower goes on under the frame's bottom edge, with its windows.)
        const juce::Rectangle<float> body(right - buildingWidth + gap * 0.5f, baseline - level * maxHeight,
                                          buildingWidth - gap, level * maxHeight + below);
        const float kind = MaterialMath::hash(building, 7);
        // The tower, darkest at street level, with a faint rim of light on top.
        juce::ColourGradient fill(shade(0.5f, 0.2f, a), 0.0f, body.getY(), shade(0.55f, 0.07f, a), 0.0f, baseline, false);
        g.setGradientFill(fill);
        g.fillRect(body);
        // Setback: a narrower crown on some towers.
        float roofY = body.getY();
        const float towerHeight = level * maxHeight; // Above the street.
        if (kind < 0.35f && towerHeight > maxHeight * 0.3f)
        {
            const auto crown = juce::Rectangle<float>(body.getX() + body.getWidth() * 0.2f, body.getY() - towerHeight * 0.12f,
                                                      body.getWidth() * 0.6f, towerHeight * 0.12f);
            g.setGradientFill(juce::ColourGradient(shade(0.5f, 0.23f, a), 0.0f, crown.getY(), shade(0.5f, 0.2f, a), 0.0f, crown.getBottom(), false));
            g.fillRect(crown);
            roofY = crown.getY();
            g.setColour(shade(0.4f, 0.55f, a * 0.5f));
            g.fillRect(crown.withHeight(1.0f));
        }
        g.setColour(shade(0.4f, 0.55f, a * 0.45f));
        g.fillRect(body.withHeight(1.0f));
        const float cx = body.getCentreX();
        if (kind >= 0.35f && kind < 0.6f)
        {
            // Antenna with a blinking light.
            const float mastHeight = maxHeight * 0.12f;
            g.setColour(shade(0.3f, 0.35f, a * 0.8f));
            g.fillRect(cx - 0.5f, roofY - mastHeight, 1.0f, mastHeight);
            const bool blink = std::fmod(time + MaterialMath::hash(building, 19) * 2.0, 1.6) < 0.35;
            if (blink)
            {
                const auto light = juce::Rectangle<float>(5.0f, 5.0f).withCentre({ cx, roofY - mastHeight });
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xffff5040).withAlpha(a), light.getCentre(),
                                                       juce::Colour(0xffff5040).withAlpha(0.0f), light.getCentre().translated(6.0f, 0.0f), true));
                g.fillEllipse(light.expanded(4.0f));
            }
        }
        else if (kind >= 0.6f && kind < 0.75f && body.getWidth() > 10.0f)
        {
            // Water tower on legs.
            const float tank = body.getWidth() * 0.35f;
            const juce::Rectangle<float> vessel(cx - tank * 0.5f, roofY - tank * 1.4f, tank, tank * 0.9f);
            g.setColour(shade(0.4f, 0.16f, a));
            g.fillRect(vessel.getX() + tank * 0.1f, vessel.getBottom(), 1.0f, tank * 0.5f);
            g.fillRect(vessel.getRight() - tank * 0.1f - 1.0f, vessel.getBottom(), 1.0f, tank * 0.5f);
            g.setColour(shade(0.45f, 0.22f, a));
            g.fillRoundedRectangle(vessel, tank * 0.2f);
            juce::Path cone;
            cone.addTriangle(vessel.getX() - 1.0f, vessel.getY(), vessel.getRight() + 1.0f, vessel.getY(), cx, vessel.getY() - tank * 0.4f);
            g.fillPath(cone);
        }
        // Windows: dim until the music lights them; each flickers on its own.
        if (e.skWindows >= 0.5f)
        {
            const float cell = juce::jmax(2.5f, body.getWidth() * 0.16f);
            // Window colour diversity: yellow buildings light with the bass,
            // orange ones with the mids; otherwise all with the loudness.
            const bool diverse = e.skDiverse >= 0.5f;
            const bool yellow = MaterialMath::hash(building, 53) < e.skYellow;
            const float drive = diverse ? (yellow ? bands[0] : bands[1]) : moment;
            const float share = diverse ? drive * (0.35f + 0.55f * level) + (drive > 0.85f ? 0.1f : 0.0f)
                                        : moment * moment * (0.3f + 0.6f * level) + (lufs > e.luTarget + 6.0f ? 0.15f : 0.0f);
            int index = 0;
            for (float y = body.getY() + cell * 1.2f; y < body.getBottom() - cell * 1.5f; y += cell * 1.7f)
                for (float x = body.getX() + cell * 0.7f; x < body.getRight() - cell; x += cell * 1.6f, ++index)
                {
                    const int window = building * 97 + index;
                    const float tendency = MaterialMath::hash(window, 13);
                    const float flicker = MaterialMath::hash(window + flickerStep * 7919, 29);
                    const bool lit = drive > 0.05f && tendency * 0.6f + flicker * 0.4f < share;
                    if (lit)
                    {
                        const float glow = 0.6f + 0.4f * MaterialMath::hash(window + flickerStep * 104729, 41);
                        const float hue = diverse ? (yellow ? 0.15f : 0.075f) + 0.015f * MaterialMath::hash(window, 5)
                                                  : 0.12f + 0.03f * MaterialMath::hash(window, 5);
                        const auto warm = juce::Colour::fromHSV(hue, diverse ? (yellow ? 0.6f : 0.8f) : 0.45f, 1.0f,
                                                                juce::jlimit(0.0f, 1.0f, a * glow));
                        g.setColour(warm.withMultipliedAlpha(0.25f));
                        g.fillRect(x - 1.0f, y - 1.0f, cell * 0.8f + 2.0f, cell + 2.0f);
                        g.setColour(warm);
                        g.fillRect(x, y, cell * 0.8f, cell);
                    }
                    else
                    {
                        g.setColour(shade(0.35f, 0.26f, a * 0.8f));
                        g.fillRect(x, y, cell * 0.8f, cell);
                    }
                }
        }
    }
}

void drawAurora(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha,
                double time, float overscan, const std::array<float, 3>& bands)
{
    const float a = alpha * e.auAmount;
    const float level = loudnessLevel(f.shortTerm, e.luTarget);
    const float moment = loudnessLevel(f.momentary, e.luTarget);
    const auto colour = loudnessColour(e.auQuietHue, e.auLoudHue, e.auShift >= 0.5f, f, e.luTarget);
    const float reach = h * 0.75f * e.auHeight * (0.15f + 0.85f * level);
    const float speed = 0.3f + 2.2f * e.auShimmer * (0.4f + moment);
    const float t = (float)time;
    // Reactive glow: the curtains brighten with each hit (bass and mids of
    // the last 50 ms, plus the moment's loudness).
    const float pulse = juce::jlimit(0.0f, 1.0f, 0.6f * juce::jmax(bands[0], bands[1]) + 0.4f * moment);
    const float boost = 1.0f + 1.8f * e.auGlow * pulse;
    constexpr int curtains = 3;
    // Thin overlapping rays: bright near their lower edge, fading upward.
    // Each ray is a vertical gradient (clear at its top, brightest 85% of the
    // way down, clear at its bottom) over a strip a few pixels wide. There
    // are thousands of them a frame: they are laid into one image here, rows
    // shared among the render threads, in the order they were once filled
    // one by one, and that image is drawn once.
    struct Ray { float x0, x1, top, bottom, brightness; };
    std::array<std::vector<Ray>, curtains> rays;
    std::array<juce::Colour, curtains> tones;
    const float strip = juce::jmax(1.0f, w / 700.0f);
    for (int c = 0; c < curtains; ++c)
    {
        tones[(size_t)c] = hued(colour.getHue() * 360.0f + (float)(c - 1) * 16.0f, 1.0f, 0.7f);
        const float offset = (float)c * 1.7f;
        // The curtains carry on past the frame, in rays twice as wide there
        // (the tube's curvature shows that part smaller).
        for (float x = -overscan, step = strip; x < w + overscan; x += step)
        {
            step = x < 0.0f || x >= w ? strip * 2.0f : strip;
            const float u = x / w;
            const float fold = 0.5f + 0.5f * std::sin(u * (4.0f + c * 1.5f) + t * 0.22f * (1.0f + c * 0.3f) + offset);
            const float ripple = 0.5f + 0.5f * std::sin(u * 38.0f * (0.6f + e.auShimmer) + t * speed * 3.0f + offset * 2.0f);
            // Irregular rays: incommensurate waves, drifting slowly.
            const float rays01 = juce::jlimit(0.0f, 1.0f, 0.55f + 0.2f * std::sin(u * 173.0f + fold * 7.0f + offset * 5.0f + t * 0.3f)
                                                          + 0.15f * std::sin(u * 61.3f - t * 0.17f + offset)
                                                          + 0.1f * std::sin(u * 419.0f + fold * 3.0f));
            const float bottom = h * (0.06f + 0.05f * (float)c) + reach * (0.55f + 0.45f * fold) * (0.9f + 0.1f * ripple);
            const float length = reach * (0.7f + 0.3f * rays01);
            const float brightness = a * rays01 * (0.14f + 0.2f * ripple * e.auShimmer + 0.12f * moment) * (1.0f - 0.2f * (float)c) * boost;
            if (length > 0.0f && brightness > 0.0f)
                rays[(size_t)c].push_back({ x, x + step, bottom - length, bottom, juce::jlimit(0.0f, 1.0f, brightness) });
        }
    }
    const auto area = g.getClipBounds();
    if (!area.isEmpty())
    {
        juce::Image layer(juce::Image::ARGB, area.getWidth(), area.getHeight(), false, RenderKit::LayerImageType());
        {
            juce::Image::BitmapData pixels(layer, juce::Image::BitmapData::writeOnly);
            const int width = area.getWidth();
            RenderKit::runRowsParallel([&](int row)
            {
                // Premultiplied colour and alpha of the row so far, from clear.
                static thread_local std::vector<float> premultiplied;
                premultiplied.assign((size_t)width * 4, 0.0f);
                const float y0 = (float)(area.getY() + row), y1 = y0 + 1.0f;
                for (int c = 0; c < curtains; ++c)
                {
                    const auto& tone = tones[(size_t)c];
                    const float red = tone.getFloatRed(), green = tone.getFloatGreen(), blue = tone.getFloatBlue();
                    for (const auto& ray : rays[(size_t)c])
                    {
                        const float down = juce::jmin(y1, ray.bottom) - juce::jmax(y0, ray.top); // Of this row, covered.
                        if (down <= 0.0f) continue;
                        const float along = juce::jlimit(0.0f, 1.0f, (y0 + 0.5f - ray.top) / (ray.bottom - ray.top));
                        const float shade = along < 0.85f ? along / 0.85f : (1.0f - along) / 0.15f;
                        const float rayAlpha = ray.brightness * shade * juce::jmin(1.0f, down);
                        if (rayAlpha <= 0.0f) continue;
                        const float left = ray.x0 - (float)area.getX(), right = ray.x1 - (float)area.getX();
                        const int first = juce::jmax(0, (int)std::floor(left)), last = juce::jmin(width, (int)std::ceil(right));
                        for (int px = first; px < last; ++px)
                        {
                            const float across = juce::jmin((float)px + 1.0f, right) - juce::jmax((float)px, left);
                            if (across <= 0.0f) continue;
                            const float cover = rayAlpha * juce::jmin(1.0f, across);
                            float* p = premultiplied.data() + (size_t)px * 4;
                            const float keep = 1.0f - cover;
                            p[0] = red * cover + p[0] * keep;
                            p[1] = green * cover + p[1] * keep;
                            p[2] = blue * cover + p[2] * keep;
                            p[3] = cover + p[3] * keep;
                        }
                    }
                }
                auto* out = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(row));
                const auto byte = [](float v) { return (juce::uint8)juce::jlimit(0, 255, juce::roundToInt(v * 255.0f)); };
                for (int px = 0; px < width; ++px)
                {
                    const float* p = premultiplied.data() + (size_t)px * 4;
                    out[px].setARGB(byte(p[3]), byte(p[0]), byte(p[1]), byte(p[2])); // (Premultiplied, as JUCE's images are.)
                }
            }, area.getHeight(), RenderKit::renderThreadCount(RenderKit::threadCap()));
        }
        g.drawImageAt(layer, area.getX(), area.getY());
    }
    if (e.auGlow > 0.0f && pulse > 0.01f)
    {
        // A soft glow along the curtains' lower edge, swelling with the music.
        const float edge = h * 0.1f + reach * 0.75f;
        const float glowAlpha = juce::jlimit(0.0f, 1.0f, a * 0.28f * e.auGlow * pulse);
        juce::ColourGradient band(colour.withAlpha(0.0f), 0.0f, edge - reach * 0.6f, colour.withAlpha(0.0f), 0.0f, edge + reach * 0.25f, false);
        band.addColour(0.7, colour.withAlpha(glowAlpha));
        g.setGradientFill(band);
        g.fillRect(-overscan, edge - reach * 0.6f, w + overscan * 2.0f, reach * 0.85f);
    }
}

int spectrumPoints(float w) { return juce::jlimit(96, 400, (int)(w / 3.0f)); }
std::vector<float> spectrumFor(float w, const CreativeEffects& e, const AudioVisualFrame& f)
{
    return spectrum(f, 10 + juce::jlimit(0, 2, (int)std::lround(e.spFft)), e.spSmooth, e.spTilt, spectrumPoints(w));
}

void drawSpectrum(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha,
                  float overscan, float below, const std::vector<float>& db)
{
    juce::ignoreUnused(f);
    const float a = alpha * e.spAmount;
    const int points = spectrumPoints(w);
    if ((int)db.size() != juce::jmax(2, points)) return;
    constexpr float range = 78.0f; // dB shown, below 0 dB (a full-scale sine).
    const float baseline = h; // always on the frame's bottom edge
    const float height = h * 0.8f * e.spHeight;
    juce::Path line, area;
    // Past the frame's edges the curve carries on as its mirror image.
    const int extra = (int)std::ceil(overscan / w * (float)(points - 1));
    float x = 0.0f;
    for (int i = -extra; i < points + extra; ++i)
    {
        x = w * (float)i / (float)(points - 1);
        const float y = baseline - juce::jlimit(0.0f, 1.0f, (db[(size_t)reflected(i, points)] + range) / range) * height;
        if (i == -extra) { line.startNewSubPath(x, y); area.startNewSubPath(x, baseline + below); }
        line.lineTo(x, y);
        area.lineTo(x, y);
    }
    area.lineTo(x, baseline + below);
    area.closeSubPath();
    g.setColour(tint(e.spHue, e.spColour, a * 0.18f));
    g.fillPath(area);
    g.setColour(tint(e.spHue, e.spColour, a));
    g.strokePath(line, juce::PathStrokeType(1.0f + e.spWidth * h * 0.008f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawStereometer(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const float a = alpha * e.stAmount;
    const juce::Point<float> centre { w * 0.5f + e.stX * w * 0.4f, h * 0.5f + e.stY * h * 0.4f };
    // Up to 1.88x the frame's short side (the previous largest, 0.47x, is 25%).
    const float size = juce::jmin(w, h) * 1.88f * e.stSize;
    const int available = (int)juce::jmin(f.left.size(), f.right.size());
    constexpr int shown = 2048;
    float peak = 0.0f;
    for (int i = juce::jmax(0, available - shown); i < available; ++i)
        peak = juce::jmax(peak, std::abs(f.left[(size_t)i]), std::abs(f.right[(size_t)i]));
    const float gain = 0.9f / juce::jmax(0.05f, peak); // Quiet sound still fills the display.
    const bool polar = e.stMode < 0.5f;
    const float radius = size * 0.5f;
    const juce::Point<float> origin = polar ? centre.translated(0.0f, radius * 0.45f) : centre;
    // Guides.
    g.setColour(rgb(1, 1, 1, a * 0.25f));
    juce::Path guide;
    if (polar)
    {
        guide.addCentredArc(origin.x, origin.y, radius, radius, 0.0f, -juce::MathConstants<float>::halfPi,
                            juce::MathConstants<float>::halfPi, true);
        guide.lineTo(origin.x - radius, origin.y);
    }
    else
    {
        guide.startNewSubPath(origin.x, origin.y - radius);
        guide.lineTo(origin.x + radius, origin.y);
        guide.lineTo(origin.x, origin.y + radius);
        guide.lineTo(origin.x - radius, origin.y);
        guide.closeSubPath();
    }
    g.strokePath(guide, juce::PathStrokeType(1.0f));
    const float diagonal = polar ? radius * 0.7071f : radius * 0.5f;
    g.drawLine(origin.x, origin.y, origin.x - diagonal, origin.y - diagonal, 1.0f);
    g.drawLine(origin.x, origin.y, origin.x + diagonal, origin.y - diagonal, 1.0f);
    if (e.stLabels >= 0.5f)
    {
        g.setFont(juce::FontOptions(juce::jmax(7.0f, size * 0.07f), juce::Font::bold));
        g.drawText("L", juce::Rectangle<float>(size * 0.1f, size * 0.08f).withCentre({ origin.x - diagonal * 1.12f, origin.y - diagonal * 1.12f }),
                   juce::Justification::centred, false);
        g.drawText("R", juce::Rectangle<float>(size * 0.1f, size * 0.08f).withCentre({ origin.x + diagonal * 1.12f, origin.y - diagonal * 1.12f }),
                   juce::Justification::centred, false);
    }
    // Sample dots: mid up, side across.
    const float dot = juce::jmax(1.0f, size * 0.006f);
    g.setColour(tint(e.stHue, e.stColour, a * 0.45f));
    for (int i = juce::jmax(0, available - shown); i < available; i += 2)
    {
        float mid = (f.left[(size_t)i] + f.right[(size_t)i]) * 0.7071f * gain;
        float side = (f.left[(size_t)i] - f.right[(size_t)i]) * 0.7071f * gain;
        juce::Point<float> p;
        if (polar)
        {
            if (mid < 0.0f) { mid = -mid; side = -side; }
            const float r = juce::jmin(1.0f, std::sqrt(mid * mid + side * side));
            const float angle = std::atan2(-side, mid); // Left channel to the left.
            p = { origin.x + std::sin(angle) * r * radius, origin.y - std::cos(angle) * r * radius };
        }
        else
            p = { origin.x - juce::jlimit(-1.0f, 1.0f, side) * radius * 0.7f, origin.y - juce::jlimit(-1.0f, 1.0f, mid) * radius * 0.7f };
        g.fillRect(p.x - dot * 0.5f, p.y - dot * 0.5f, dot, dot);
    }
}
}

Analysis analyse(int width, const CreativeEffects& e, const AudioVisualFrame& frame, Layer layer)
{
    Analysis analysis;
    if (layer != Layer::tube && e.spAmount > 0.0f) analysis.spectrum = spectrumFor((float)width, e, frame);
    analysis.bands = bandLevels(frame);
    return analysis;
}

void draw(juce::Graphics& g, int width, int height, const CreativeEffects& e,
          const AudioVisualFrame& frame, float alpha, double time, Layer layer, float overscan, float below,
          const Analysis* given)
{
    const float w = (float)width, h = (float)height;
    const bool tube = layer != Layer::overlay, overlay = layer != Layer::tube;
    Analysis own;
    if (given == nullptr) own = analyse(width, e, frame, layer);
    const auto& analysis = given != nullptr ? *given : own;
    // The art that spans the frame's width carries on past its left and right
    // edges for `overscan` pixels, and what stands on its bottom edge for
    // `below` pixels under it; the rest (sun, scope, meters...) sits in the
    // frame as it is.
    if (overlay && e.auAmount > 0.0f) drawAurora(g, w, h, e, frame, alpha, time, overscan, analysis.bands);
    if (overlay && e.skAmount > 0.0f) drawSkyline(g, w, h, e, frame, alpha, time, overscan, below, analysis.bands);
    if (overlay && e.spAmount > 0.0f) drawSpectrum(g, w, h, e, frame, alpha, overscan, below, analysis.spectrum);
    if (tube && e.wfAmount > 0.0f) drawWaveform(g, w, h, e, frame, alpha, overscan);
    if (tube && e.luAmount > 0.0f) drawLoudness(g, w, h, e, frame, alpha);
    if (overlay && e.stAmount > 0.0f) drawStereometer(g, w, h, e, frame, alpha);
    if (tube && e.scAmount > 0.0f) drawScope(g, w, h, e, frame, alpha, overscan);
    if (overlay && e.vmAmount > 0.0f) drawLevelMeters(g, w, h, e, frame, alpha, time);
}
}

HeardSound withInputGain(float decibels, float bass, float mid, float treble, std::shared_ptr<const AudioVisualFrame> audio)
{
    HeardSound heard { bass, mid, treble, std::move(audio) };
    if (!std::isfinite(decibels) || std::abs(decibels) < 1.0e-3f) return heard;
    decibels = juce::jlimit(-24.0f, 24.0f, decibels);
    const float gain = juce::Decibels::decibelsToGain(decibels);
    const auto level = [gain](float v) { return juce::jlimit(0.0f, 1.0f, v * gain); };
    heard.bass = level(bass);
    heard.mid = level(mid);
    heard.treble = level(treble);
    if (heard.audio != nullptr)
    {
        auto louder = std::make_shared<AudioVisualFrame>(*heard.audio);
        for (auto* samples : { &louder->left, &louder->right })
            for (auto& s : *samples) s = juce::jlimit(-1.0f, 1.0f, s * gain);
        for (auto& c : louder->columns)
            for (auto* v : { &c.peak, &c.low, &c.mid, &c.high, &c.peakL, &c.peakR, &c.rmsL, &c.rmsR })
                *v = juce::jlimit(0.0f, 1.0f, *v * gain);
        // (Silence stays silence: LUFS at the floor are not moved.)
        const auto lufs = [decibels](float v) { return v <= -69.9f ? v : juce::jlimit(-70.0f, 0.0f, v + decibels); };
        louder->momentary = lufs(louder->momentary);
        louder->shortTerm = lufs(louder->shortTerm);
        louder->integrated = lufs(louder->integrated);
        for (auto& v : louder->history) v = lufs(v);
        heard.audio = std::move(louder);
    }
    return heard;
}
