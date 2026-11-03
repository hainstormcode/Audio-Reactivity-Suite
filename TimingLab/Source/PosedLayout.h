#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include <memory>

struct MaterialGlyphField;

// Layout & Motion module (RENDER_STYLES.md, axis A). Places each word of the
// active cue, and of the outgoing cue while it flies off, on a stage 700 units
// tall centred on the frame. Everything is an analytic function of cue time,
// so seeking and export repeat exactly. Cut-Paper Stage draws these words as
// paper; the CRT text layer can draw them too (automatically, with Cut-Paper).
struct PosedWord
{
    std::shared_ptr<const MaterialGlyphField> glyph; // Cached field; also gives ink bounds.
    juce::String text;                               // The word, or grouped words.
    float x = 0, y = 0;           // Ink-bounds centre on the stage.
    float scale = 1, angle = 0, cosine = 1, sine = 0, alpha = 1;
    float radius = 0, seed = 0, width = 0;
    int row = 0;
    int piece = 0;                // Index of this piece within its cue.
    bool outgoing = false;        // Part of the previous cue, leaving.
};

struct PosedLayout
{
    std::vector<PosedWord> words; // Outgoing words first (drawn underneath).

    static PosedLayout stage(const juce::String& text, const LookParams& params,
                             const LyricRenderContext& context, int width, int height,
                             float bass, float treble, const juce::String& fontKey);

    // Splits a cue into the pieces staged above (words, or groups of words
    // once a cue has more than 32), in the same order.
    static juce::StringArray pieces(const juce::String& text);
};
