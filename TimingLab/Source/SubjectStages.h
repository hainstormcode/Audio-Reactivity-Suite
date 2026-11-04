#pragma once

#include <juce_graphics/juce_graphics.h>

// Watercolor and Cut paper on a masked subject (a subject layer's clip):
// Lyric Video Maker's two stage effects for lyrics, with the subject's
// silhouette where the letters were.
// - Watercolor: the paint enters the subject at its own seep point (a random,
//   stable point deep inside each piece of it, as each letter has one) and
//   runs through it along the paper's fibres, a pale wet edge ahead of the
//   colour, pigment crowding at the moving edge, then a soft bleed halo into
//   the paper around it (Watercolor.cpp's soak, the same steps and numbers).
// - Cut paper: the subject is a card cut along its outline and posed
//   stop-motion: it travels in from just beyond the frame edge it comes
//   from, a pose for about every 70 stage units, tumbling and scattered on
//   the way, with its backing sheet peeking out below it (PosedLayout.cpp's
//   staging, CutPaperStage.cpp's card); leaving, it carries on the same way
//   until it is out of the frame.
// The stages' other settings are Lyric Video Maker's defaults; the
// transition's amount scales the bleed (Watercolor) and the scatter and
// tumble (Cut paper), and its direction is the way it arrives.
namespace SubjectStages
{
// The subject soaked in as far as `progress` (0: not there, 1: all there,
// exactly the picture given). Premultiplied ARGB in and out.
juce::Image watercolor(const juce::Image& subject, float progress, float amount, float direction, int threads);

// The subject's card at a moment of its arrival (`leaving` false) or of its
// departure, `elapsed` seconds in, over `span` seconds (arriving, it lands at
// the end; leaving, it is gone by then), drawn into `into`.
void cutPaperCard(juce::Graphics& into, const juce::Image& subject, double elapsed, double span, bool leaving,
                  float amount, float direction);
}
