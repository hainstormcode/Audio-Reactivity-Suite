#pragma once

#include <juce_graphics/juce_graphics.h>

// Watercolor on a masked subject (a cut-out): Lyric Video Maker's stage
// effect for lyrics, with the subject's silhouette where the letters were.
// - Watercolor: the paint enters the subject at its own seep point (a random,
//   stable point deep inside each piece of it, as each letter has one) and
//   runs through it along the paper's fibres, a pale wet edge ahead of the
//   colour, pigment crowding at the moving edge, then a soft bleed halo into
//   the paper around it (Watercolor.cpp's soak, the same steps and numbers).
// The stage's other settings are Lyric Video Maker's defaults; the
// transition's amount scales the bleed, and its direction is the way it arrives.
namespace SubjectStages
{
// The subject soaked in as far as `progress` (0: not there, 1: all there,
// exactly the picture given). Premultiplied ARGB in and out.
juce::Image watercolor(const juce::Image& subject, float progress, float amount, float direction, int threads);

}
