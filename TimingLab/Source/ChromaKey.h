#pragma once

#include <juce_graphics/juce_graphics.h>

// A video clip's key (Masking > Key, TIMING_LAB.md): a colour of its
// picture made see-through (a green or blue screen, or any colour). Each
// pixel is compared with the key colour by its chroma (Cb and Cr), and by
// its brightness the more, the greyer the key colour (white, black or grey
// keys are told apart by brightness alone); what is near enough goes, and
// a soft band past that fades. Spill takes the key colour's tint out of what
// stays (the green fringe a green screen throws on hair and edges).
struct ChromaKeySettings
{
    bool on = false;
    juce::Colour colour { 0xff00b140 }; // Chroma-key green to begin with.
    float tolerance = 0.4f;             // How far from the key colour a pixel still goes (0..1).
    float softness = 0.3f;              // How wide the soft edge past that is (0..1).
    float spill = 0.5f;                 // How much of the key colour's tint is taken out of what stays (0..1).
    bool invert = false;                // Only the key colour stays (all else see-through); no spill taken out.

    bool operator==(const ChromaKeySettings& other) const
    {
        return on == other.on && colour == other.colour && tolerance == other.tolerance && softness == other.softness
            && spill == other.spill && invert == other.invert;
    }
};

namespace ChromaKey
{
// How much of a pixel (0..1 red, green, blue) the key keeps (1: all of it), and
// its colour with the spill taken out (written over r, g and b).
float keep(const ChromaKeySettings& key, float& r, float& g, float& b);

// The picture keyed: premultiplied ARGB, of the same size, see-through where
// the key colour was. Rows are shared among the render threads (at most
// `threads`, 0: all); the picture comes back as it was when the key is off.
juce::Image apply(const juce::Image& picture, const ChromaKeySettings& key, int threads = 0);

// The colour at a point of a picture (its pixels, `radius` around it averaged,
// see-through ones left out), or transparent when nothing is there.
juce::Colour sample(const juce::Image& picture, juce::Point<int> point, int radius = 2);
}
