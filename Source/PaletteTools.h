#pragma once

#include <juce_graphics/juce_graphics.h>
#include "LookAdvice.h"
#include <array>

// Colour helpers for the Colour page: a palette taken from an image (album
// art), and harmonies built from the colour already chosen. Every result is
// nudged until the words read clearly against the background.
namespace PaletteTools
{
struct Palette
{
    float textHue = 0.0f, textSaturation = 0.0f, foregroundValue = 1.0f;
    float backgroundHue = 0.0f, backgroundSaturation = 0.0f, backgroundValue = 0.0f;

    LookAdvice::ValueOf values() const
    {
        return [this](const juce::String& id)
        {
            if (id == "text_hue") return textHue;
            if (id == "text_saturation") return textSaturation;
            if (id == "foreground_value") return foregroundValue;
            if (id == "background_hue") return backgroundHue;
            if (id == "background_saturation") return backgroundSaturation;
            if (id == "background_value") return backgroundValue;
            return 0.0f;
        };
    }
    float contrast() const { return LookAdvice::contrastOf(values()).asSet; }

    // Pushes the words' value away from the background's until they read.
    void ensureReadable(float minimum = 4.5f)
    {
        const bool lightWords = backgroundValue < 0.5f;
        for (int step = 0; step < 40 && contrast() < minimum; ++step)
        {
            if (lightWords && foregroundValue < 1.0f) foregroundValue = juce::jmin(1.0f, foregroundValue + 0.05f);
            else if (!lightWords && foregroundValue > 0.0f) foregroundValue = juce::jmax(0.0f, foregroundValue - 0.05f);
            else if (lightWords) { backgroundValue = juce::jmax(0.0f, backgroundValue - 0.05f); textSaturation *= 0.9f; }
            else { backgroundValue = juce::jmin(1.0f, backgroundValue + 0.05f); backgroundSaturation *= 0.9f; }
        }
    }

    static const std::array<const char*, 6>& ids()
    {
        static const std::array<const char*, 6> list { "text_hue", "text_saturation", "foreground_value",
                                                       "background_hue", "background_saturation", "background_value" };
        return list;
    }
    std::array<float, 6> asArray() const
    {
        return { textHue, textSaturation, foregroundValue, backgroundHue, backgroundSaturation, backgroundValue };
    }
};

inline Palette current(const LookAdvice::ValueOf& value)
{
    return { value("text_hue"), value("text_saturation"), value("foreground_value"),
             value("background_hue"), value("background_saturation"), value("background_value") };
}

// The image's main colour becomes the background; its most readable
// colourful colour becomes the words.
inline Palette fromImage(const juce::Image& source)
{
    Palette result;
    if (!source.isValid()) return result;
    constexpr int size = 48;
    const auto image = source.rescaled(size, size, juce::Graphics::mediumResamplingQuality);
    std::vector<juce::Colour> pixels;
    pixels.reserve(size * size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            pixels.push_back(image.getPixelAt(x, y));

    // k-means on RGB.
    constexpr int k = 5;
    std::array<std::array<float, 3>, k> centres {};
    for (int i = 0; i < k; ++i)
    {
        const auto c = pixels[(size_t)((i * 2 + 1) * (int)pixels.size() / (2 * k))];
        centres[(size_t)i] = { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() };
    }
    std::array<int, k> counts {};
    for (int iteration = 0; iteration < 10; ++iteration)
    {
        std::array<std::array<float, 3>, k> sums {};
        counts = {};
        for (const auto& c : pixels)
        {
            const float r = c.getFloatRed(), g = c.getFloatGreen(), b = c.getFloatBlue();
            int best = 0;
            float bestDistance = 1.0e9f;
            for (int i = 0; i < k; ++i)
            {
                const auto& m = centres[(size_t)i];
                const float d = (r - m[0]) * (r - m[0]) + (g - m[1]) * (g - m[1]) + (b - m[2]) * (b - m[2]);
                if (d < bestDistance) { bestDistance = d; best = i; }
            }
            sums[(size_t)best][0] += r; sums[(size_t)best][1] += g; sums[(size_t)best][2] += b;
            ++counts[(size_t)best];
        }
        for (int i = 0; i < k; ++i)
            if (counts[(size_t)i] > 0)
                for (int channel = 0; channel < 3; ++channel)
                    centres[(size_t)i][(size_t)channel] = sums[(size_t)i][(size_t)channel] / (float)counts[(size_t)i];
    }
    const auto colourOf = [&](int i)
    {
        return juce::Colour::fromFloatRGBA(centres[(size_t)i][0], centres[(size_t)i][1], centres[(size_t)i][2], 1.0f);
    };
    int background = 0;
    for (int i = 1; i < k; ++i)
        if (counts[(size_t)i] > counts[(size_t)background]) background = i;
    const auto backgroundColour = colourOf(background);
    result.backgroundHue = backgroundColour.getHue() * 360.0f;
    result.backgroundSaturation = backgroundColour.getSaturation();
    result.backgroundValue = backgroundColour.getBrightness();

    float bestScore = -1.0f;
    int foreground = -1;
    for (int i = 0; i < k; ++i)
    {
        if (i == background || counts[(size_t)i] < (int)pixels.size() / 25) continue;
        const auto colour = colourOf(i);
        Palette trial = result;
        trial.textHue = colour.getHue() * 360.0f;
        trial.textSaturation = colour.getSaturation();
        trial.foregroundValue = colour.getBrightness();
        const float score = trial.contrast() * (0.5f + trial.textSaturation);
        if (score > bestScore) { bestScore = score; foreground = i; }
    }
    if (foreground >= 0)
    {
        const auto colour = colourOf(foreground);
        result.textHue = colour.getHue() * 360.0f;
        result.textSaturation = colour.getSaturation();
        result.foregroundValue = colour.getBrightness();
    }
    else
    {
        result.textHue = std::fmod(result.backgroundHue + 180.0f, 360.0f);
        result.textSaturation = 0.3f;
        result.foregroundValue = result.backgroundValue < 0.5f ? 1.0f : 0.08f;
    }
    result.ensureReadable();
    return result;
}

enum class Harmony { complementary, analogous, triadic, monochrome };

inline const char* harmonyName(Harmony harmony)
{
    switch (harmony)
    {
        case Harmony::analogous: return "Analogous";
        case Harmony::triadic: return "Triadic";
        case Harmony::monochrome: return "Mono";
        default: return "Complementary";
    }
}

// Builds the other colour from the more colourful of the two.
inline Palette harmony(const Palette& from, Harmony harmony)
{
    auto result = from;
    const float offset = harmony == Harmony::complementary ? 180.0f : harmony == Harmony::analogous ? 30.0f
                       : harmony == Harmony::triadic ? 120.0f : 0.0f;
    const auto wrap = [](float hue) { return std::fmod(hue + 720.0f, 360.0f); };
    const bool fromBackground = from.backgroundSaturation >= from.textSaturation;
    if (fromBackground)
    {
        const float base = from.backgroundSaturation < 0.05f ? 220.0f : from.backgroundHue;
        if (from.backgroundSaturation < 0.05f) { result.backgroundHue = base; result.backgroundSaturation = 0.35f; }
        result.textHue = wrap(base + offset);
        result.textSaturation = harmony == Harmony::monochrome ? 0.25f : 0.6f;
    }
    else
    {
        result.backgroundHue = wrap(from.textHue + offset);
        result.backgroundSaturation = harmony == Harmony::monochrome ? 0.3f : 0.45f;
    }
    result.ensureReadable();
    return result;
}
}
