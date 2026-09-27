#pragma once

#include "CreativeEffects.h"
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <cmath>

using MaterialColour = std::array<float, 3>;

inline MaterialColour materialColour(juce::Colour c)
{
    return { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() };
}

inline MaterialColour mixMaterial(const MaterialColour& a, const MaterialColour& b, float amount)
{
    return { a[0] + (b[0] - a[0]) * amount,
             a[1] + (b[1] - a[1]) * amount,
             a[2] + (b[2] - a[2]) * amount };
}

// Effects produce coverage, not absolute light. This same contrast mapping
// makes a black glow on white behave like a white glow on black.
struct MaterialPalette
{
    MaterialColour foreground, background;
    float hue, saturation, value;

    MaterialPalette(float foregroundHue, float foregroundSaturation, const CreativeEffects& e)
        : foreground(materialColour(juce::Colour::fromHSV(foregroundHue / 360.0f,
                       foregroundSaturation, e.foregroundValue, 1.0f))),
          background(materialColour(juce::Colour::fromHSV(e.backgroundHue / 360.0f,
                       e.backgroundSaturation, e.backgroundValue, 1.0f))),
          hue(foregroundHue), saturation(foregroundSaturation), value(e.foregroundValue)
    {
        // Readability guard: the lyric keeps a minimum contrast ratio (3:1,
        // on brightness) with the background, whatever the two are set to.
        // Saturated colours on black pass; white on pale grey does not. When
        // too close, the foreground moves away (lighter on a dark background,
        // darker on a light one), keeping its hue.
        // Relative luminance, in linear light.
        const auto luma = [](const MaterialColour& c)
        {
            const auto linear = [](float v) { return std::pow(juce::jlimit(0.0f, 1.0f, v), 2.2f); };
            return linear(c[0]) * 0.2126f + linear(c[1]) * 0.7152f + linear(c[2]) * 0.0722f;
        };
        constexpr float ratio = 3.0f;
        const float lb = luma(background), lf = luma(foreground);
        const float contrast = (juce::jmax(lb, lf) + 0.05f) / (juce::jmin(lb, lf) + 0.05f);
        if (e.contrastGuard >= 0.5f && contrast < ratio)
        {
            const float up = ratio * (lb + 0.05f) - 0.05f, down = (lb + 0.05f) / ratio - 0.05f;
            // Prefer the direction the foreground already leans, if it fits.
            const bool lighter = up <= 1.0f && (lf >= lb || down < 0.0f);
            const float targetLuma = lighter ? up : juce::jmax(0.0f, down);
            // First change only the brightness (keeping hue and saturation);
            // if that cannot reach the contrast, fade toward white or black.
            const auto withValue = [&](float v)
            {
                return materialColour(juce::Colour::fromHSV(foregroundHue / 360.0f, foregroundSaturation,
                                                            juce::jlimit(0.0f, 1.0f, v), 1.0f));
            };
            const auto reaches = [&](const MaterialColour& c)
            {
                return lighter ? luma(c) >= targetLuma : luma(c) <= targetLuma;
            };
            if (reaches(withValue(lighter ? 1.0f : 0.0f)))
            {
                float lo = lighter ? e.foregroundValue : 0.0f, hi = lighter ? 1.0f : e.foregroundValue;
                for (int i = 0; i < 24; ++i)
                {
                    const float mid = (lo + hi) * 0.5f;
                    (reaches(withValue(mid)) == lighter ? hi : lo) = mid;
                }
                foreground = withValue(lighter ? hi : lo);
            }
            else
            {
                const MaterialColour start = withValue(lighter ? 1.0f : 0.0f);
                const MaterialColour end = lighter ? MaterialColour { 1.0f, 1.0f, 1.0f } : MaterialColour { 0.0f, 0.0f, 0.0f };
                float lo = 0.0f, hi = 1.0f;
                for (int i = 0; i < 24; ++i)
                {
                    const float mid = (lo + hi) * 0.5f;
                    (reaches(mixMaterial(start, end, mid)) ? hi : lo) = mid;
                }
                foreground = mixMaterial(start, end, hi);
            }
            value = juce::jmax(foreground[0], foreground[1], foreground[2]);
        }
    }

    MaterialColour mapCoverage(float r, float g, float b) const
    {
        return { background[0] + (foreground[0] - background[0]) * juce::jlimit(0.0f, 1.0f, r),
                 background[1] + (foreground[1] - background[1]) * juce::jlimit(0.0f, 1.0f, g),
                 background[2] + (foreground[2] - background[2]) * juce::jlimit(0.0f, 1.0f, b) };
    }

    MaterialColour shiftedPigment(float degrees) const
    {
        // White/grey/black stay neutral. Coloured ink may split its hue without
        // replacing the shared foreground's saturation or value.
        const float h = std::fmod(hue + degrees + 720.0f, 360.0f) / 360.0f;
        return materialColour(juce::Colour::fromHSV(h, saturation, value, 1.0f));
    }

    // The colour a piece of coloured artwork (vines, visualizations) takes in
    // this palette: its own hue and saturation at the foreground's value, so
    // a green vine stays green on light paper instead of flipping to magenta
    // the way per-channel coverage mapping would. Neutral artwork is exactly
    // the foreground. `c` is normalised so its strongest channel is 1.
    MaterialColour dyeFor(const std::array<float, 3>& c) const
    {
        float h = 0.0f, s = 0.0f, v = 0.0f;
        juce::Colour::fromFloatRGBA(c[0], c[1], c[2], 1.0f).getHSB(h, s, v);
        if (s < 0.01f) return foreground;
        // Near-black ink on light paper would hide the hue: lift it to mid.
        const float background = juce::jmax(this->background[0], this->background[1], this->background[2]);
        const float shade = background > value ? juce::jmax(value, 0.42f) : value;
        const auto tinted = materialColour(juce::Colour::fromHSV(h, s, shade, 1.0f));
        const auto grey = materialColour(juce::Colour::fromHSV(0.0f, 0.0f, shade, 1.0f));
        return { tinted[0] + (foreground[0] - grey[0]) * (1.0f - s),
                 tinted[1] + (foreground[1] - grey[1]) * (1.0f - s),
                 tinted[2] + (foreground[2] - grey[2]) * (1.0f - s) };
    }

    // Coverage that mapCoverage turns into dyeFor's colour at the same density,
    // for artwork composited through the CRT's coverage pipeline.
    std::array<float, 3> coverageFor(const std::array<float, 3>& rgb) const
    {
        const float m = juce::jmax(rgb[0], rgb[1], rgb[2]);
        if (m <= 0.002f) return rgb;
        const auto dye = dyeFor({ rgb[0] / m, rgb[1] / m, rgb[2] / m });
        std::array<float, 3> result;
        for (int k = 0; k < 3; ++k)
        {
            const float span = foreground[(size_t)k] - background[(size_t)k];
            result[(size_t)k] = std::abs(span) < 0.04f ? m
                : juce::jlimit(0.0f, 1.5f, m * (dye[(size_t)k] - background[(size_t)k]) / span);
        }
        return result;
    }

    // Lays coverage-RGB artwork (visualizations, vines) onto a material: its
    // colour is dyeFor's, its density the strongest channel.
    void paint(MaterialColour& colour, const std::array<float, 3>& rgb, float density) const
    {
        const float m = juce::jmax(rgb[0], rgb[1], rgb[2]);
        if (m <= 0.002f || density <= 0.0f) return;
        const auto dye = dyeFor({ rgb[0] / m, rgb[1] / m, rgb[2] / m });
        colour = mixMaterial(colour, dye, juce::jlimit(0.0f, 1.0f, m * density));
    }

    juce::Colour backgroundColour() const
    {
        return juce::Colour::fromFloatRGBA(background[0], background[1], background[2], 1.0f);
    }
};

// Extra artwork sampled at one pixel for a material to lay in its own way:
// `under` sits beneath the lyric (audio visualizations), `over` on top of it
// (Living Letters vines). `soft` copies are blurred (a wet wash); `shadow`
// copies are sampled at the material's shadow offset (a lifted paper card).
struct MaterialLayers
{
    std::array<float, 3> under {}, underSoft {}, underShadow {};
    std::array<float, 3> over {}, overSoft {}, overShadow {};
    bool hasUnder = false, hasOver = false;
    // The bare paper here, when something tints it (Atmosphere > Gradient).
    MaterialColour paper {};
    bool hasPaper = false;
    bool any() const { return hasUnder || hasOver || hasPaper; }
};
