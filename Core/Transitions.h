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
}
