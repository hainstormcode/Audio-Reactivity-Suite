#pragma once

#include "CrtRenderer.h"
#include "MaterialPalette.h"
#include <memory>

struct MaterialGlyphField;

// Independently posed, layered word cutouts. Layout and stop-motion poses are
// analytic functions of cue time, so skipped frames and seeks are harmless.
class CutPaperStageFrame
{
public:
    CutPaperStageFrame(const juce::String& text, const CrtParams& params,
                      const LyricRenderContext& context, int width, int height,
                      float bass, float treble, const juce::String& fontKey);
    MaterialColour sample(float u, float v, float paperU, float paperV) const;

private:
    struct Word
    {
        std::shared_ptr<const MaterialGlyphField> glyph;
        float x = 0, y = 0, scale = 1, cosine = 1, sine = 0, alpha = 1;
        float radius = 0, seed = 0, width = 0;
        int row = 0;
    };
    std::vector<Word> words;
    CreativeEffects effects;
    MaterialPalette palette;
    MaterialColour accent;
    float aspect = 1, pixelWidth = 1, opacity = 1, typeScale = 1;
};
