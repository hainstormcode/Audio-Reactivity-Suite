#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include "MaterialPalette.h"
#include "PosedLayout.h"
#include "LetterStyle.h"
#include "MaterialLight.h"
#include <memory>

// Independently posed, layered word cutouts. Layout and stop-motion poses are
// analytic functions of cue time, so skipped frames and seeks are harmless.
class CutPaperStageFrame
{
public:
    CutPaperStageFrame(const juce::String& text, const LookParams& params,
                      const LyricRenderContext& context, int width, int height,
                      float bass, float treble, const juce::String& fontKey);
    // Draws an already staged layout (shared with the posed CRT text). With
    // `letters`, each word is cut from the letters as Melisma, Decode and
    // Ransom draw them.
    CutPaperStageFrame(const PosedLayout& layout, const LookParams& params, int width, int height,
                       const LetterStyle::Frame* letters = nullptr, const LetterStyle::Frame* leaving = nullptr,
                       float bass = 0.0f, float treble = 0.0f, float mid = 0.0f);
    // `layers` adds visualizations beneath and vines above, as card cutouts.
    // `page`, when given, is what the cutouts are glued onto instead of the
    // plain sheet (Watercolor painting on it).
    MaterialColour sample(float u, float v, float paperU, float paperV,
                          const MaterialLayers* layers = nullptr, const MaterialColour* page = nullptr) const;
    // The bare paper sheet at this point.
    MaterialColour sheet(float paperU, float paperV, const MaterialLayers* layers = nullptr) const;
    // Where a lifted card's shadow falls, in UV (for sampling `*Shadow` layers).
    juce::Point<float> shadowOffset() const { return shadow; }

private:
    CreativeEffects effects;
    MaterialPalette palette;
    MaterialLight light; // Typography Glow and Bloom, as an aura around the cutouts.
    MaterialColour accent;
    std::vector<PosedWord> words;
    std::vector<std::shared_ptr<const MaterialGlyphField>> styled; // Per word, or null.
    std::vector<std::shared_ptr<const MaterialGlyphField>> scraps; // Ransom scraps per word, or null.
    float aspect = 1, pixelWidth = 1, opacity = 1, typeScale = 1;
    float prismX = 0, prismY = 0, echoX = 0, echoY = 0;
    juce::Point<float> shadow;

    void prepare(const LookParams& params, int width, int height);
    // Distance (stage units) from the stage point to the nearest cutout edge,
    // looking no farther than `reach` beyond each word.
    float nearestEdge(float x, float y, float reach) const;
    void layCard(MaterialColour& colour, const std::array<float, 3>& art,
                 const std::array<float, 3>& shadowArt, float paperU, float paperV) const;
};
