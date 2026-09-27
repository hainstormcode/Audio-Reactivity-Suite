#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include <vector>

// Letter-level lyric effects (Creative Effects: Melisma, Decode, Ransom &
// Chaos, Living Letters). A line is laid out one letter at a time, and each
// letter's character, font, size, width, position and angle can be changed.
// Everything is a pure function of cue time, seeds, beat and audio, so
// seeking, preview and export agree. Used for the CRT text layer and shadow
// (centred lines and posed words); ink and paper keep their own glyphs.
namespace LetterStyle
{
struct Frame
{
    const LookParams& params;
    const LyricRenderContext& context;
    float bass = 0.0f, treble = 0.0f;
    // Where this drawn line starts within the cue's words, and how many words
    // the cue has (0: this line is the whole cue). Melisma estimates when each
    // word is sung from its place in the line.
    int wordOffset = 0, cueWords = 0;
};

// Words in a piece of text, as Melisma counts them.
int wordsIn(const juce::String& text);

// An outline of one drawn letter, in image coordinates (for Living Letters).
struct LetterShape
{
    juce::Path outline;
    juce::Rectangle<float> bounds;
    int seed = 0;
    float size = 0.0f; // Drawn font height in image pixels (0: use drawGrowth's).
};

// True when any letter-level effect changes the text in this look.
bool active(const LookParams& params, const LyricRenderContext& context);
// True when the letters themselves change shape or character (Melisma,
// Decode, Ransom), not only grow vines. Materials then use drawn letters.
bool reshapes(const LookParams& params, const LyricRenderContext& context);

// Draws one line (or one posed word) centred in `box` like Graphics::drawText
// would, applying letter effects. `toImage` maps the box into the image (for
// posed words); `seed` distinguishes lines/words within a cue; `lastWord` marks
// the line/word that ends the cue (Melisma's "Last word"). Letter outlines are
// appended to `shapes` when it is not null. With `matte`, paper behind the
// letters (Ransom scraps, split-flap tiles) is drawn there instead of `g`.
void drawLine(juce::Graphics& g, const juce::String& line, const juce::Font& font,
              juce::Rectangle<float> box, const juce::AffineTransform& toImage,
              juce::Colour colour, const Frame& frame, int seed, bool lastWord,
              std::vector<LetterShape>* shapes, juce::Graphics* matte = nullptr);

// How much wider Melisma makes this line right now (font units), so layouts
// can make room for a held word.
float heldExtraWidth(const juce::String& line, const juce::Font& font, const Frame& frame, bool lastWord);

// Living Letters: tendrils grown from the letter outlines.
void drawGrowth(juce::Graphics& g, const std::vector<LetterShape>& shapes, float fontHeight,
                float alpha, const Frame& frame);
}
