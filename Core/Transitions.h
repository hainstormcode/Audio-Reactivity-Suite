#pragma once

#include <juce_graphics/juce_graphics.h>

// Snapshot node transitions: how the two looks either side of Blend are
// combined. `eased` is the eased Blend position between them (0 first, 1
// second); `amount` is the node's transition amount. All are seekable:
// they depend only on the position and song time, never on earlier frames.
// `alpha`: either look has Transparent background, so the images carry
// (premultiplied) alpha, and the transition mixes it too. Opaque looks keep
// the original, byte-identical paths.
namespace Transitions
{
// Blend between looks whose fonts differ: the glyphs crossfade.
void dissolve(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased,
              bool alpha = false, int threads = 1);
// Weighted swipe: the next look pushes the current one off to the left.
void swipe(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased);
// CRT channel: a detuned channel change, snow and static bars (amount:
// static opacity). `position` is the uneased Blend position.
void crtChannel(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float position,
                float eased, float amount, double timeline, int threads, bool alpha = false);
// Tape tear: strips flip to the next look one by one, dragged sideways
// with a fringed edge (amount: tear strength).
void tapeTear(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased,
              float amount, int threads, bool alpha = false);

// The later transitions, one function for every product (snapshots in Lyric
// Video Maker and Audio Playground, clips in Timing Lab). Each is a pure
// function of the two pictures, the eased position, its strength (0..1) and
// a direction in degrees (0: travelling right, 90: down), so it seeks and
// exports exactly as it previews. The pictures are premultiplied (alpha is
// mixed too); the result is a new ARGB image their size.
enum class Styled
{
    luma,      // Luma dissolve: the next picture arrives in its bright areas first (strength: how hard the edge).
    whip,      // Whip pan: a fast push along the direction, streaked with motion blur (strength: the blur).
    flash,     // Flash through: overexposes to white, and resolves as the next picture (strength: the flash).
    stagger,   // Channel stagger: red, green and blue change one after another (strength: how far apart).
    gate,      // Gate slip: the picture rolls up like film losing registration, a frame line between (strength: the line and its jitter).
    halftone,  // Halftone dissolve: dots of the next picture grow until they merge (strength: dot size).
    slit,      // Slit scan: the change sweeps across the frame along the direction, smeared (strength: how wide the sweep).
    zoom       // Zoom through: the picture pushes in and blurs outwards, the next arrives from small (strength: the blur).
};
juce::Image styled(Styled kind, const juce::Image& first, const juce::Image& second, float eased,
                   float amount, float directionDegrees, int threads);
}
