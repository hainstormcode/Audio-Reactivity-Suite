#pragma once

#include "CrtRenderer.h"
#include "MaterialPalette.h"
#include <array>
#include <memory>

struct MaterialGlyphField;

// One immutable frame of a procedural ink material. Distance fields are cached
// per render thread; time/audio only change how the fields are sampled.
class InkBloomFrame
{
public:
    InkBloomFrame(const juce::String& text, const CrtParams& params,
                  const LyricRenderContext& context, int width, int height,
                  float bass, float treble, const juce::String& fontKey);
    std::array<float, 3> sample(float u, float v, float paperU, float paperV) const;
    // Deposits the main pigment by coverage (Style mix > Glow stains ink).
    std::array<float, 3> depositPigment(const std::array<float, 3>& colour, float coverage) const
    {
        return mixMaterial(colour, pigment, juce::jlimit(0.0f, 1.0f, coverage * opacity));
    }

private:
    std::shared_ptr<const MaterialGlyphField> current, previous;
    CreativeEffects effects;
    MaterialPalette palette;
    std::array<float, 3> pigment, accent;
    float aspect = 1.0f, pixelWidth = 1.0f, elapsed = 0.0f, absorb = 1.0f;
    float progress = 1.0f, stain = 0.0f, bassSpread = 0.0f, trebleRoughness = 0.0f;
    float directionX = 1.0f, directionY = 0.0f, seed = 0.0f, opacity = 1.0f;
    float typeScale = 1.0f;
    bool timed = false;
};
