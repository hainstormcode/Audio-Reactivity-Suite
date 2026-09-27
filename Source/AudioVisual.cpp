#include "AudioVisual.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <map>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;

float toLufs(double meanSquare)
{
    return meanSquare > 1.0e-12 ? (float)(-0.691 + 10.0 * std::log10(meanSquare)) : -70.0f;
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
        const float l = left[i], r = right[i];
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
    std::vector<double> energies;
    {
        const juce::SpinLock::ScopedLockType guard(lock);
        frame->sampleRate = sampleRate;
        // Oldest first: the part after the write position, then the part before.
        frame->left.resize(scopeSamples);
        frame->right.resize(scopeSamples);
        const size_t tail = (size_t)(scopeSamples - scopeWrite);
        std::copy(scopeLeft.begin() + scopeWrite, scopeLeft.end(), frame->left.begin());
        std::copy(scopeLeft.begin(), scopeLeft.begin() + scopeWrite, frame->left.begin() + (long)tail);
        std::copy(scopeRight.begin() + scopeWrite, scopeRight.end(), frame->right.begin());
        std::copy(scopeRight.begin(), scopeRight.begin() + scopeWrite, frame->right.begin() + (long)tail);
        frame->columns.resize((size_t)columnCount);
        for (int i = 0; i < columnCount; ++i)
            frame->columns[(size_t)i] = columnRing[(size_t)((columnWrite - columnCount + i + maxColumns) % maxColumns)];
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
bool active(const CreativeEffects& e, Layer layer)
{
    const bool tube = e.scAmount > 0.0f || e.wfAmount > 0.0f;
    const bool overlay = e.luAmount > 0.0f || e.vmAmount > 0.0f || e.vuAmount > 0.0f || e.spAmount > 0.0f || e.stAmount > 0.0f;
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
    double vuEnergy = 0.0, vuWeight = 0.0;
    for (int k = juce::jmax(0, count - 300); k < count; ++k)
    {
        const auto& column = columns[(size_t)k];
        const float age = (float)(count - 1 - k) * 0.01f;
        const float peak = toDb(right ? column.peakR : column.peakL);
        result.peak = juce::jmax(result.peak, peak - 24.0f * age);         // 24 dB/s fall.
        if (age <= 1.5f) result.hold = juce::jmax(result.hold, peak);
        if (age <= 1.2f)
        {
            // VU ballistics: an averaged, slow needle (about 300 ms to settle).
            const double weight = std::exp(-age / 0.1f);
            const double rms = right ? column.rmsR : column.rmsL;
            vuEnergy += weight * rms * rms;
            vuWeight += weight;
        }
    }
    if (vuWeight > 0.0) result.vu = vuEnergy > 1.0e-12 ? (float)(10.0 * std::log10(vuEnergy / vuWeight)) : -120.0f;
    return result;
}

float correlation(const AudioVisualFrame& frame, int samples)
{
    const int available = (int)juce::jmin(frame.left.size(), frame.right.size());
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (int i = juce::jmax(0, available - samples); i < available; ++i)
    {
        const double l = frame.left[(size_t)i], r = frame.right[(size_t)i];
        lr += l * r; ll += l * l; rr += r * r;
    }
    if (ll < 1.0e-9 || rr < 1.0e-9) return 1.0f; // Silence (or one channel): reads as mono.
    return (float)juce::jlimit(-1.0, 1.0, lr / std::sqrt(ll * rr));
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

void drawScope(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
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
    for (int trail = trails - 1; trail >= 0; --trail)
    {
        // Older windows fade out behind the newest, like phosphor persistence.
        const int end = available - trail * 96;
        if (end - points * 2 < 0) continue;
        juce::Path path;
        for (int k = 0; k < points; ++k)
        {
            const int index = end - points * 2 + k * 2;
            const float l = f.left[(size_t)index] * e.scGain, r = f.right[(size_t)index] * e.scGain;
            const float t = (float)k / (float)(points - 1);
            const juce::Point<float> line { centre.x + (t - 0.5f) * width, centre.y - (l + r) * 0.5f * amplitude };
            const float angle = t * juce::MathConstants<float>::twoPi - juce::MathConstants<float>::halfPi;
            const float ringRadius = radius * (1.0f + (l + r) * 0.25f);
            const juce::Point<float> ring { centre.x + std::cos(angle) * ringRadius, centre.y + std::sin(angle) * ringRadius };
            const juce::Point<float> xy { centre.x + (l - r) * 0.7071f * radius * 1.4f,
                                          centre.y - (l + r) * 0.7071f * radius * 1.4f };
            auto p = line + (ring - line) * e.scCircle;
            p = p + (xy - p) * e.scXY;
            if (k == 0) path.startNewSubPath(p); else path.lineTo(p);
        }
        g.setColour(tint(e.scHue, e.scColour, alpha * e.scAmount * (1.0f - (float)trail / (float)(trails + 1))));
        g.strokePath(path, juce::PathStrokeType(thickness * (trail == 0 ? 1.0f : 0.7f), juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }
}

void drawWaveform(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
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
    for (int i = 0; i < wanted; ++i)
    {
        const auto& column = f.columns[(size_t)(first + i)];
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
        g.setColour(juce::Colours::white.interpolatedWith(coded, e.wfColour).withAlpha(juce::jlimit(0.0f, 1.0f, alpha * e.wfAmount)));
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

void drawVuMeter(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const float a = alpha * e.vuAmount;
    const bool pair = e.vuPair >= 0.5f;
    const float faceWidth = juce::jmin(w, h * 1.6f) * (0.16f + 0.3f * e.vuSize);
    const float faceHeight = faceWidth * 0.62f;
    const juce::Point<float> centre { w * 0.5f + e.vuX * w * 0.4f, h * 0.5f + e.vuY * h * 0.4f };
    const float gap = faceWidth * 0.08f;
    const int meters = pair ? 2 : 1;
    const float totalWidth = meters * faceWidth + (meters - 1) * gap;
    // Needle position follows voltage, like a real VU meter's printed scale.
    const auto position = [](float vu)
    {
        const float lo = std::pow(10.0f, -20.0f / 20.0f), hi = std::pow(10.0f, 3.0f / 20.0f);
        return juce::jlimit(-0.02f, 1.04f, (std::pow(10.0f, juce::jlimit(-40.0f, 6.0f, vu) / 20.0f) - lo) / (hi - lo));
    };
    const float sweep = juce::degreesToRadians(48.0f);
    for (int m = 0; m < meters; ++m)
    {
        const juce::Rectangle<float> face(centre.x - totalWidth * 0.5f + m * (faceWidth + gap), centre.y - faceHeight * 0.5f,
                                          faceWidth, faceHeight);
        g.setColour(tint(e.vuHue, e.vuColour, a * 0.22f));
        g.fillRoundedRectangle(face, faceHeight * 0.06f);
        g.setColour(tint(e.vuHue, e.vuColour, a * 0.55f));
        g.drawRoundedRectangle(face, faceHeight * 0.06f, juce::jmax(1.0f, faceHeight * 0.012f));
        const juce::Point<float> pivot { face.getCentreX(), face.getBottom() - faceHeight * 0.06f };
        const float radius = faceHeight * 0.78f;
        const auto pointAt = [&](float fraction, float r)
        {
            const float angle = -sweep + 2.0f * sweep * fraction;
            return juce::Point<float> { pivot.x + std::sin(angle) * r, pivot.y - std::cos(angle) * r };
        };
        // Scale arc, the red zone above 0 VU, ticks and numbers.
        juce::Path arc, red;
        arc.addCentredArc(pivot.x, pivot.y, radius, radius, 0.0f, -sweep, -sweep + 2.0f * sweep * position(0.0f), true);
        red.addCentredArc(pivot.x, pivot.y, radius, radius, 0.0f, -sweep + 2.0f * sweep * position(0.0f), sweep, true);
        g.setColour(rgb(1, 1, 1, a * 0.7f));
        g.strokePath(arc, juce::PathStrokeType(juce::jmax(1.0f, faceHeight * 0.012f)));
        g.setColour(rgb(1.0f, 0.22f, 0.18f, a * 0.9f));
        g.strokePath(red, juce::PathStrokeType(juce::jmax(1.5f, faceHeight * 0.03f)));
        g.setFont(juce::FontOptions(juce::jmax(7.0f, faceHeight * 0.09f)));
        for (const float vu : { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f })
        {
            const float p = position(vu);
            const bool hot = vu > 0.0f;
            g.setColour(hot ? rgb(1.0f, 0.3f, 0.25f, a * 0.9f) : rgb(1, 1, 1, a * 0.75f));
            g.drawLine({ pointAt(p, radius), pointAt(p, radius * (vu == 0.0f || vu == -20.0f || vu == 3.0f ? 1.12f : 1.07f)) },
                       juce::jmax(1.0f, faceHeight * 0.01f));
            if (vu == -20.0f || vu == -10.0f || vu == -5.0f || vu == -3.0f || vu == 0.0f || vu == 3.0f)
            {
                const auto label = pointAt(p, radius * 1.24f);
                g.drawText((vu > 0.0f ? "+" : "") + juce::String((int)vu),
                           juce::Rectangle<float>(faceHeight * 0.3f, faceHeight * 0.11f).withCentre(label),
                           juce::Justification::centred, false);
            }
        }
        g.setColour(rgb(1, 1, 1, a * 0.8f));
        g.setFont(juce::FontOptions(juce::jmax(8.0f, faceHeight * 0.13f), juce::Font::bold));
        g.drawText("VU", juce::Rectangle<float>(face.getX(), pivot.y - radius * 0.55f, face.getWidth(), faceHeight * 0.16f),
                   juce::Justification::centred, false);
        if (pair)
        {
            g.setFont(juce::FontOptions(juce::jmax(7.0f, faceHeight * 0.09f)));
            g.drawText(m == 0 ? "L" : "R", face.reduced(faceHeight * 0.06f), juce::Justification::bottomLeft, false);
        }
        // The needle.
        const float vu = pair ? levels(f, m == 1).vu - e.vuReference
                              : 0.5f * (levels(f, false).vu + levels(f, true).vu) - e.vuReference;
        g.setColour(rgb(1, 1, 1, a));
        g.drawLine({ pivot, pointAt(position(vu), radius * 1.1f) }, juce::jmax(1.2f, faceHeight * 0.016f));
        g.fillEllipse(juce::Rectangle<float>(faceHeight * 0.06f, faceHeight * 0.06f).withCentre(pivot));
    }
}

void drawLoudnessDial(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const float a = alpha * e.luAmount;
    const juce::Point<float> centre { w * 0.5f + e.luX * w * 0.4f, h * 0.5f + e.luY * h * 0.4f };
    const float radius = juce::jmin(w, h) * (0.08f + 0.22f * e.luSize);
    constexpr float lowest = -45.0f;
    const float start = juce::degreesToRadians(-135.0f), end = juce::degreesToRadians(135.0f);
    const auto angleAt = [&](float lufs) { return start + (end - start) * juce::jlimit(0.0f, 1.0f, (lufs - lowest) / -lowest); };
    const auto pointAt = [&](float angle, float r) { return juce::Point<float> { centre.x + std::sin(angle) * r, centre.y - std::cos(angle) * r }; };
    const auto colour = [&](float amount) { return tint(e.luHue, e.luColour, amount); };
    const float thickness = radius * 0.12f;
    const auto arc = [&](float from, float to, juce::Colour c, float width)
    {
        if (to <= from) return;
        juce::Path path;
        path.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour(c);
        g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    };
    arc(start, end, colour(a * 0.15f), thickness);
    // Short-term loudness fills the arc; past the target it runs hot.
    const float shortTerm = angleAt(f.shortTerm), target = angleAt(e.luTarget);
    arc(start, juce::jmin(shortTerm, target), colour(a * 0.75f), thickness);
    arc(target, shortTerm, rgb(1.0f, 0.35f, 0.2f, a * 0.9f), thickness);
    // Scale every 5 LU, numbers every 10.
    g.setFont(juce::FontOptions(juce::jmax(7.0f, radius * 0.13f)));
    for (float lufs = lowest; lufs <= 0.0f; lufs += 5.0f)
    {
        const float angle = angleAt(lufs);
        g.setColour(colour(a * 0.6f));
        g.drawLine({ pointAt(angle, radius + thickness * 0.7f), pointAt(angle, radius + thickness * 1.2f) }, 1.0f);
        if (std::fmod(-lufs, 10.0f) < 0.1f)
            g.drawText(juce::String((int)lufs), juce::Rectangle<float>(radius * 0.4f, radius * 0.16f).withCentre(pointAt(angle, radius + thickness * 2.3f)),
                       juce::Justification::centred, false);
    }
    // The target tick and the momentary needle.
    g.setColour(rgb(1, 1, 1, a));
    g.drawLine({ pointAt(target, radius - thickness * 0.9f), pointAt(target, radius + thickness * 0.9f) }, juce::jmax(1.5f, radius * 0.025f));
    const float needle = angleAt(f.momentary);
    g.setColour(colour(a));
    g.drawLine({ pointAt(needle, radius * 0.3f), pointAt(needle, radius * 1.05f) }, juce::jmax(1.5f, radius * 0.03f));
    const auto number = [](float lufs) { return lufs <= -69.9f ? juce::String("-inf") : juce::String(lufs, 1); };
    if (e.luReadout >= 0.5f)
    {
        g.setColour(colour(a));
        g.setFont(juce::FontOptions(radius * 0.3f, juce::Font::bold));
        g.drawText(number(f.momentary), juce::Rectangle<float>(radius * 1.6f, radius * 0.36f).withCentre(centre.translated(0.0f, radius * 0.05f)),
                   juce::Justification::centred, false);
        g.setFont(juce::FontOptions(radius * 0.11f));
        g.setColour(colour(a * 0.75f));
        g.drawText("LUFS  M", juce::Rectangle<float>(radius * 1.6f, radius * 0.14f).withCentre(centre.translated(0.0f, -radius * 0.22f)),
                   juce::Justification::centred, false);
        g.drawText("S " + number(f.shortTerm) + "   I " + number(f.integrated),
                   juce::Rectangle<float>(radius * 1.6f, radius * 0.14f).withCentre(centre.translated(0.0f, radius * 0.33f)),
                   juce::Justification::centred, false);
    }
    else
    {
        g.setColour(colour(a * 0.75f));
        g.setFont(juce::FontOptions(radius * 0.13f));
        g.drawText("LUFS", juce::Rectangle<float>(radius, radius * 0.2f).withCentre(centre.translated(0.0f, radius * 0.4f)),
                   juce::Justification::centred, false);
    }
}

void drawSpectrum(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const float a = alpha * e.spAmount;
    const int points = juce::jlimit(96, 400, (int)(w / 3.0f));
    const auto db = spectrum(f, 10 + juce::jlimit(0, 2, (int)std::lround(e.spFft)), e.spSmooth, e.spTilt, points);
    constexpr float range = 78.0f; // dB shown, below 0 dB (a full-scale sine).
    const float baseline = h * 0.5f + e.spY * h * 0.45f;
    const float height = h * 0.8f * e.spHeight;
    juce::Path line, area;
    for (int i = 0; i < points; ++i)
    {
        const float x = w * (float)i / (float)(points - 1);
        const float y = baseline - juce::jlimit(0.0f, 1.0f, (db[(size_t)i] + range) / range) * height;
        if (i == 0) { line.startNewSubPath(x, y); area.startNewSubPath(x, baseline); }
        line.lineTo(x, y);
        area.lineTo(x, y);
    }
    area.lineTo(w, baseline);
    area.closeSubPath();
    if (e.spBars >= 0.5f)
    {
        // Rainbow bars, masked to the spectrum's shape.
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(area);
        constexpr int bars = 64;
        const float barWidth = w / bars;
        for (int b = 0; b < bars; ++b)
        {
            g.setColour(hued(280.0f * (float)b / (bars - 1), a * 0.85f));
            g.fillRect((float)b * barWidth + barWidth * 0.12f, baseline - height, barWidth * 0.76f, height);
        }
    }
    else
    {
        g.setColour(tint(e.spHue, e.spColour, a * 0.18f));
        g.fillPath(area);
    }
    g.setColour(tint(e.spHue, e.spColour, a));
    g.strokePath(line, juce::PathStrokeType(1.0f + e.spWidth * h * 0.008f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawStereometer(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const float a = alpha * e.stAmount;
    const juce::Point<float> centre { w * 0.5f + e.stX * w * 0.4f, h * 0.5f + e.stY * h * 0.4f };
    const float size = juce::jmin(w, h) * (0.12f + 0.35f * e.stSize);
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
    g.setFont(juce::FontOptions(juce::jmax(7.0f, size * 0.07f), juce::Font::bold));
    g.drawText("L", juce::Rectangle<float>(size * 0.1f, size * 0.08f).withCentre({ origin.x - diagonal * 1.12f, origin.y - diagonal * 1.12f }),
               juce::Justification::centred, false);
    g.drawText("R", juce::Rectangle<float>(size * 0.1f, size * 0.08f).withCentre({ origin.x + diagonal * 1.12f, origin.y - diagonal * 1.12f }),
               juce::Justification::centred, false);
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
    if (e.stCorrelation >= 0.5f)
    {
        const float value = correlation(f);
        const float barY = (polar ? origin.y : origin.y + radius) + size * 0.08f;
        const juce::Rectangle<float> bar(origin.x - radius, barY, radius * 2.0f, juce::jmax(3.0f, size * 0.035f));
        g.setColour(rgb(1, 1, 1, a * 0.15f));
        g.fillRect(bar);
        const float x = bar.getCentreX() + value * radius;
        const float hue = value < 0.0f ? 0.0f : 60.0f + 60.0f * value;
        g.setColour(hued(hue, a * 0.9f));
        g.fillRect(juce::jmin(x, bar.getCentreX()), bar.getY(), std::abs(x - bar.getCentreX()), bar.getHeight());
        g.setColour(rgb(1, 1, 1, a));
        g.fillRect(x - 1.0f, bar.getY() - bar.getHeight() * 0.4f, 2.0f, bar.getHeight() * 1.8f);
        g.setFont(juce::FontOptions(juce::jmax(7.0f, size * 0.06f)));
        g.setColour(rgb(1, 1, 1, a * 0.6f));
        const auto labels = bar.translated(0.0f, bar.getHeight() * 1.6f).withHeight(size * 0.08f);
        g.drawText("-1", labels, juce::Justification::centredLeft, false);
        g.drawText("0", labels, juce::Justification::centred, false);
        g.drawText("+1", labels, juce::Justification::centredRight, false);
    }
}
}

void draw(juce::Graphics& g, int width, int height, const CreativeEffects& e,
          const AudioVisualFrame& frame, float alpha, double time, Layer layer)
{
    const float w = (float)width, h = (float)height;
    const bool tube = layer != Layer::overlay, overlay = layer != Layer::tube;
    if (overlay && e.spAmount > 0.0f) drawSpectrum(g, w, h, e, frame, alpha);
    if (tube && e.wfAmount > 0.0f) drawWaveform(g, w, h, e, frame, alpha);
    if (overlay && e.luAmount > 0.0f) drawLoudnessDial(g, w, h, e, frame, alpha);
    if (overlay && e.vuAmount > 0.0f) drawVuMeter(g, w, h, e, frame, alpha);
    if (overlay && e.stAmount > 0.0f) drawStereometer(g, w, h, e, frame, alpha);
    if (tube && e.scAmount > 0.0f) drawScope(g, w, h, e, frame, alpha);
    if (overlay && e.vmAmount > 0.0f) drawLevelMeters(g, w, h, e, frame, alpha, time);
}
}
