#pragma once

#include <juce_graphics/juce_graphics.h>
#include "CreativeEffects.h"
#include "ColourLut.h"
#include <array>
#include <cmath>

// The Colour grade of a look, for one frame: exposure and white balance,
// saturation and contrast, tone (shadows, midtones, highlights), vibrance,
// split toning, fade, the curves, then the project's .cube LUT. One
// implementation for every renderer (a lyric look's last step, and Timing
// Lab's Project Design over the whole frame), so the same settings grade the
// same way in all three products.
//
// Curves: a master curve through five points (black, shadows, midtones,
// highlights, white: inputs 0, 1/4, 1/2, 3/4, 1) and one through three points
// for each of red, green and blue (their ends stay put). Each control moves
// its point up or down from the straight line; the curve through them is a
// monotone cubic (no overshoot, never doubling back), built into a table once
// a frame.
namespace ColourGrade
{
inline constexpr int curveTableSize = 256;
inline constexpr int masterPoints = 5, channelPoints = 3;
// How far a point's control (-1..1) moves it, as a part of the full range.
inline constexpr float curveReach = 0.5f;

// The curve through points at even inputs from 0 to 1 (`outputs`: their
// heights), at `x`: a monotone cubic (Fritsch-Carlson).
template <size_t count>
inline float curveAt(const std::array<float, count>& outputs, float x)
{
    const int segments = (int)count - 1;
    const float step = 1.0f / (float)segments;
    std::array<float, count> slope {};
    std::array<float, count> secant {};
    for (int i = 0; i < segments; ++i) secant[(size_t)i] = (outputs[(size_t)i + 1] - outputs[(size_t)i]) / step;
    slope[0] = secant[0];
    slope[(size_t)segments] = secant[(size_t)segments - 1];
    for (int i = 1; i < segments; ++i)
    {
        const float before = secant[(size_t)i - 1], after = secant[(size_t)i];
        slope[(size_t)i] = before * after <= 0.0f ? 0.0f : 2.0f * before * after / (before + after); // (Harmonic mean: no overshoot.)
    }
    const float clamped = juce::jlimit(0.0f, 1.0f, x);
    const int segment = juce::jmin(segments - 1, (int)(clamped / step));
    const float t = (clamped - (float)segment * step) / step;
    const float t2 = t * t, t3 = t2 * t;
    const float y0 = outputs[(size_t)segment], y1 = outputs[(size_t)segment + 1];
    return (2.0f * t3 - 3.0f * t2 + 1.0f) * y0 + (t3 - 2.0f * t2 + t) * step * slope[(size_t)segment]
         + (-2.0f * t3 + 3.0f * t2) * y1 + (t3 - t2) * step * slope[(size_t)segment + 1];
}

// The master curve's five heights, and a colour channel's (0 red, 1 green, 2 blue).
inline std::array<float, masterPoints> masterCurve(const CreativeEffects& e)
{
    const auto at = [](float input, float control) { return juce::jlimit(0.0f, 1.0f, input + juce::jlimit(-1.0f, 1.0f, control) * curveReach); };
    return { at(0.0f, e.curveBlack), at(0.25f, e.curveShadows), at(0.5f, e.curveMids), at(0.75f, e.curveHighlights), at(1.0f, e.curveWhite) };
}

inline std::array<float, masterPoints> channelCurve(const CreativeEffects& e, int channel)
{
    const float controls[3][3] { { e.curveRedShadows, e.curveRedMids, e.curveRedHighlights },
                                 { e.curveGreenShadows, e.curveGreenMids, e.curveGreenHighlights },
                                 { e.curveBlueShadows, e.curveBlueMids, e.curveBlueHighlights } };
    const auto& c = controls[juce::jlimit(0, 2, channel)];
    const auto at = [](float input, float control) { return juce::jlimit(0.0f, 1.0f, input + juce::jlimit(-1.0f, 1.0f, control) * curveReach); };
    return { 0.0f, at(0.25f, c[0]), at(0.5f, c[1]), at(0.75f, c[2]), 1.0f };
}

inline bool curvesActive(const CreativeEffects& e)
{
    return e.curveBlack != 0.0f || e.curveShadows != 0.0f || e.curveMids != 0.0f || e.curveHighlights != 0.0f || e.curveWhite != 0.0f
        || e.curveRedShadows != 0.0f || e.curveRedMids != 0.0f || e.curveRedHighlights != 0.0f
        || e.curveGreenShadows != 0.0f || e.curveGreenMids != 0.0f || e.curveGreenHighlights != 0.0f
        || e.curveBlueShadows != 0.0f || e.curveBlueMids != 0.0f || e.curveBlueHighlights != 0.0f;
}

// A frame's grade. Made once a frame (prepare), applied to every pixel.
struct Grade
{
    bool active = false; // Anything at all to do.

    void prepare(const CreativeEffects& effects, const ColourLut* table)
    {
        e = effects;
        lut = table != nullptr && e.gradeLutAmount > 0.0f ? table : nullptr;
        curves = curvesActive(e);
        exposureGain = std::exp2(e.gradeExposure);
        tone = e.gradeTint != 0.0f || e.gradeVibrance != 0.0f || e.gradeShadows != 0.0f || e.gradeMidtones != 0.0f
            || e.gradeHighlights != 0.0f || e.gradeFade > 0.0f || e.gradeShadowAmount > 0.0f || e.gradeHighlightAmount > 0.0f
            || curves || lut != nullptr;
        active = e.gradeExposure != 0.0f || e.gradeContrast != 1.0f || e.gradeSaturation != 1.0f || e.gradeWarmth != 0.0f || tone;
        midtoneGamma = std::exp2(-e.gradeMidtones);
        const auto chroma = [](float hue)
        {
            const auto colour = juce::Colour::fromHSV(hue / 360.0f, 1.0f, 1.0f, 1.0f);
            const float r = colour.getFloatRed(), g = colour.getFloatGreen(), b = colour.getFloatBlue();
            const float luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
            return std::array<float, 3> { r - luma, g - luma, b - luma };
        };
        shadowChroma = chroma(e.gradeShadowHue);
        highlightChroma = chroma(e.gradeHighlightHue);
        if (curves)
        {
            // Each channel's table: its own curve, then the master curve.
            const auto master = masterCurve(e);
            for (int channel = 0; channel < 3; ++channel)
            {
                const auto own = channelCurve(e, channel);
                for (int i = 0; i <= curveTableSize; ++i)
                    curveTable[(size_t)channel][(size_t)i] = curveAt(master, curveAt(own, (float)i / (float)curveTableSize));
            }
        }
    }

    // The colour graded (unpremultiplied, display-referred; values above 1
    // keep what they have above the curves' and the LUT's range).
    void apply(float& r, float& g, float& b) const
    {
        r *= exposureGain * (1.0f + e.gradeWarmth * 0.25f);
        g *= exposureGain;
        b *= exposureGain * (1.0f - e.gradeWarmth * 0.25f);
        float luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
        const auto contrast = [&](float channel)
        {
            const float saturated = luma + (channel - luma) * e.gradeSaturation;
            return (saturated - 0.18f) * e.gradeContrast + 0.18f;
        };
        r = contrast(r);
        g = contrast(g);
        b = contrast(b);
        if (!tone) return;

        r *= 1.0f + e.gradeTint * 0.1f;
        g *= 1.0f - e.gradeTint * 0.2f;
        b *= 1.0f + e.gradeTint * 0.1f;
        const bool gamma = midtoneGamma != 1.0f; // (The power is the cost: skipped when it would do nothing.)
        const auto toned = [&](float value)
        {
            value = juce::jmax(0.0f, value);
            const float dark = 1.0f - juce::jmin(1.0f, value);
            value = juce::jmax(0.0f, value + e.gradeShadows * 0.25f * dark * dark);
            if (gamma) value = std::pow(value, midtoneGamma);
            value *= 1.0f + e.gradeHighlights * 0.35f * juce::jmin(1.0f, value);
            return value;
        };
        r = toned(r);
        g = toned(g);
        b = toned(b);
        if (e.gradeVibrance != 0.0f)
        {
            // Lifts muted colours more than already-saturated ones.
            luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
            const float saturation = juce::jmax(r, g, b) - juce::jmin(r, g, b);
            const float boost = 1.0f + e.gradeVibrance * (1.0f - juce::jlimit(0.0f, 1.0f, saturation * 1.5f));
            r = luma + (r - luma) * boost;
            g = luma + (g - luma) * boost;
            b = luma + (b - luma) * boost;
        }
        if (e.gradeShadowAmount > 0.0f || e.gradeHighlightAmount > 0.0f)
        {
            luma = juce::jlimit(0.0f, 1.0f, r * 0.2126f + g * 0.7152f + b * 0.0722f);
            const float pivot = juce::jlimit(0.1f, 0.9f, 0.5f + e.gradeBalance * 0.35f);
            const float shadowWeight = (1.0f - juce::jlimit(0.0f, 1.0f, luma / pivot)) * e.gradeShadowAmount * 0.45f;
            const float highlightWeight = juce::jlimit(0.0f, 1.0f, (luma - pivot) / (1.0f - pivot)) * e.gradeHighlightAmount * 0.45f;
            r += shadowChroma[0] * shadowWeight + highlightChroma[0] * highlightWeight;
            g += shadowChroma[1] * shadowWeight + highlightChroma[1] * highlightWeight;
            b += shadowChroma[2] * shadowWeight + highlightChroma[2] * highlightWeight;
        }
        if (e.gradeFade > 0.0f)
        {
            const float keep = 1.0f - e.gradeFade * 0.22f, lift = e.gradeFade * 0.12f;
            r = r * keep + lift;
            g = g * keep + lift;
            b = b * keep + lift;
        }
        if (curves)
        {
            r = curved(0, r);
            g = curved(1, g);
            b = curved(2, b);
        }
        // The project's .cube LUT, last.
        if (lut != nullptr)
        {
            const auto mapped = lut->apply(juce::jlimit(0.0f, 1.0f, r), juce::jlimit(0.0f, 1.0f, g), juce::jlimit(0.0f, 1.0f, b));
            const float amount = juce::jlimit(0.0f, 1.0f, e.gradeLutAmount);
            r += (mapped[0] - r) * amount;
            g += (mapped[1] - g) * amount;
            b += (mapped[2] - b) * amount;
        }
    }

private:
    CreativeEffects e;
    const ColourLut* lut = nullptr;
    bool tone = false, curves = false;
    float exposureGain = 1.0f, midtoneGamma = 1.0f;
    std::array<float, 3> shadowChroma {}, highlightChroma {};
    std::array<std::array<float, curveTableSize + 1>, 3> curveTable {};

    float curved(int channel, float value) const
    {
        const auto& table = curveTable[(size_t)channel];
        if (value <= 0.0f) return table[0] + value; // (Below black and above white: the curve's end, carried on.)
        if (value >= 1.0f) return table[(size_t)curveTableSize] + (value - 1.0f);
        const float position = value * (float)curveTableSize;
        const int index = (int)position;
        const float part = position - (float)index;
        return table[(size_t)index] + (table[(size_t)index + 1] - table[(size_t)index]) * part;
    }
};
}
