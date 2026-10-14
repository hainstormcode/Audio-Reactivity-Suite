#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include "MaterialPalette.h"
#include "MaterialLight.h"
#include <array>
#include <memory>

struct MaterialGlyphField;

// One immutable frame of a procedural ink material. Distance fields are cached
// per render thread; time/audio only change how the fields are sampled.
class WatercolorFrame
{
public:
    // `styledMask`, when given, is the lyric as the letter effects drew it
    // (Melisma, Decode, Ransom), on the reference raster of referenceWidth()
    // by 700; the paint then soaks into those letters instead of plain type.
    WatercolorFrame(const juce::String& text, const LookParams& params,
                  const LyricRenderContext& context, int width, int height,
                  float bass, float treble, const juce::String& fontKey,
                  const juce::Image* styledMask = nullptr, float mid = 0.0f);
    static int referenceWidth(int width, int height)
    {
        return juce::jlimit(1, 4096, juce::roundToInt((float)width / (float)height * 700.0f));
    }
    // `layers` adds visualizations beneath and vines above, painted wet.
    std::array<float, 3> sample(float u, float v, float paperU, float paperV,
                                const MaterialLayers* layers = nullptr) const;
    // Deposits the main pigment by coverage (glow stains Watercolor).
    std::array<float, 3> depositPigment(const std::array<float, 3>& colour, float coverage) const
    {
        return mixMaterial(colour, pigment, juce::jlimit(0.0f, 1.0f, coverage * opacity));
    }

private:
    std::shared_ptr<const MaterialGlyphField> current, previous;
    CreativeEffects effects;
    MaterialPalette palette;
    MaterialLight light; // Typography Glow and Bloom, as pigment halos.
    std::array<float, 3> pigment, accent;
    float aspect = 1.0f, pixelWidth = 1.0f, elapsed = 0.0f, absorb = 1.0f;
    float progress = 1.0f, stain = 0.0f, bassSpread = 0.0f, trebleRoughness = 0.0f;
    float directionX = 1.0f, directionY = 0.0f, seed = 0.0f, opacity = 1.0f;
    float typeScale = 1.0f;
    // Prism & echo as misregistered pigment and faint repeated washes (UV).
    float prismX = 0.0f, prismY = 0.0f, echoOffset = 0.0f;
    bool timed = false;
    // Seeping: each letter fills from its own random point (see
    // MaterialGlyphField::seep), starting a little after the one before.
    bool seeping = false;
    std::vector<float> letterDelay; // Per letter, as a share of the absorb time.
    float meanDelay = 0.0f;
};
