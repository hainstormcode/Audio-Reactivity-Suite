#include "AudioVisual.h"
#include <cmath>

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
        current.low += lowState * lowState;
        current.mid += mid * mid;
        current.high += high * high;
        if (++columnFill >= columnLength)
        {
            const float n = (float)columnFill;
            current.low = std::sqrt(current.low / n);
            current.mid = std::sqrt(current.mid / n);
            current.high = std::sqrt(current.high / n);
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
        frame->left.resize(scopeSamples);
        frame->right.resize(scopeSamples);
        for (int i = 0; i < scopeSamples; ++i)
        {
            const int index = (scopeWrite + i) % scopeSamples;
            frame->left[(size_t)i] = scopeLeft[(size_t)index];
            frame->right[(size_t)i] = scopeRight[(size_t)index];
        }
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
bool active(const CreativeEffects& e)
{
    return e.scAmount > 0.0f || e.wfAmount > 0.0f || e.luAmount > 0.0f;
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

void drawLoudness(juce::Graphics& g, float w, float h, const CreativeEffects& e, const AudioVisualFrame& f, float alpha)
{
    const auto level = [](float lufs) { return juce::jlimit(0.0f, 1.0f, (lufs + 60.0f) / 60.0f); };
    const float momentary = level(f.momentary), shortTerm = level(f.shortTerm), target = level(e.luTarget);
    const float excess = juce::jmax(0.0f, f.momentary - e.luTarget); // LU above the target
    const float sun = alpha * e.luAmount * (1.0f - e.luStyle);
    const float horizon = alpha * e.luAmount * e.luStyle;
    const auto colour = [&](float a) { return tint(e.luHue, e.luColour, a); };
    if (sun > 0.001f)
    {
        const juce::Point<float> centre { w * 0.5f, h * 0.5f };
        const float full = juce::jmin(w, h) * 0.45f * (0.4f + e.luSize);
        const float radius = full * momentary;
        juce::ColourGradient glow(colour(sun * 0.55f), centre.x, centre.y, colour(0.0f), centre.x + radius, centre.y, true);
        g.setGradientFill(glow);
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        g.setColour(colour(sun * 0.5f));
        g.drawEllipse(juce::Rectangle<float>(full * shortTerm * 2.0f, full * shortTerm * 2.0f).withCentre(centre), 1.5f);
        // The target ring, dashed; past it, rays flare out.
        const float targetRadius = full * target;
        for (int d = 0; d < 48; d += 2)
        {
            const float a0 = (float)d / 48.0f * juce::MathConstants<float>::twoPi;
            const float a1 = (float)(d + 1) / 48.0f * juce::MathConstants<float>::twoPi;
            g.setColour(colour(sun * 0.35f));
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
    if (horizon > 0.001f)
    {
        const float barHeight = h * 0.012f + h * 0.03f * e.luSize;
        const float y = h - barHeight * 3.2f;
        g.setColour(colour(horizon * 0.25f));
        g.fillRect(0.0f, y, w, barHeight);
        g.setColour(colour(horizon * 0.9f));
        g.fillRect(0.0f, y, w * momentary, barHeight);
        g.setColour(colour(horizon * 0.6f));
        g.fillRect(0.0f, y + barHeight * 1.4f, w * shortTerm, barHeight * 0.45f);
        g.setColour(colour(horizon));
        g.fillRect(w * target - 1.5f, y - barHeight * 0.6f, 3.0f, barHeight * 2.4f);
        if (excess > 0.0f)
        {
            g.setColour(colour(horizon * juce::jmin(1.0f, excess / 6.0f)));
            g.fillRect(w * target, y - barHeight * 0.3f, w * (momentary - target), barHeight * 1.6f);
        }
    }
    if (e.luReadout >= 0.5f && e.luAmount > 0.0f)
    {
        const auto number = [](float lufs) { return lufs <= -69.9f ? juce::String("-inf") : juce::String(lufs, 1); };
        g.setColour(colour(alpha * e.luAmount));
        g.setFont(juce::FontOptions(h * 0.034f, juce::Font::bold));
        g.drawText("M " + number(f.momentary) + "   S " + number(f.shortTerm) + "   I " + number(f.integrated) + "  LUFS",
                   juce::Rectangle<float>(w * 0.04f, h * 0.05f, w * 0.92f, h * 0.06f), juce::Justification::topLeft, false);
    }
}
}

void draw(juce::Graphics& g, int width, int height, const CreativeEffects& e,
          const AudioVisualFrame& frame, float alpha)
{
    const float w = (float)width, h = (float)height;
    if (e.luAmount > 0.0f) drawLoudness(g, w, h, e, frame, alpha);
    if (e.wfAmount > 0.0f) drawWaveform(g, w, h, e, frame, alpha);
    if (e.scAmount > 0.0f) drawScope(g, w, h, e, frame, alpha);
}
}
