#pragma once

#include "CrtRenderer.h"
#include "MaterialPalette.h"
#include "StyleLayout.h"
#include <memory>

// Independently posed, layered word cutouts. Layout and stop-motion poses are
// analytic functions of cue time, so skipped frames and seeks are harmless.
class CutPaperStageFrame
{
public:
    CutPaperStageFrame(const juce::String& text, const CrtParams& params,
                      const LyricRenderContext& context, int width, int height,
                      float bass, float treble, const juce::String& fontKey);
    // Draws an already staged layout (shared with the posed CRT text).
    CutPaperStageFrame(const PosedLayout& layout, const CrtParams& params, int width, int height);
    MaterialColour sample(float u, float v, float paperU, float paperV) const;

private:
    CreativeEffects effects;
    MaterialPalette palette;
    MaterialColour accent;
    std::vector<PosedWord> words;
    float aspect = 1, pixelWidth = 1, opacity = 1, typeScale = 1;
};
