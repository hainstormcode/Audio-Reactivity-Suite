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
          hue(foregroundHue), saturation(foregroundSaturation), value(e.foregroundValue) {}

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

    juce::Colour backgroundColour() const
    {
        return juce::Colour::fromFloatRGBA(background[0], background[1], background[2], 1.0f);
    }
};
