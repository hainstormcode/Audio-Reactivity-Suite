#pragma once

#include <juce_graphics/juce_graphics.h>
#include "TimingSnapshot.h"

// Timing Lab's transitions (TIMING_LAB.md), between two pictures of a layer
// (premultiplied ARGB, the frame's size; either may be empty: from or to
// nothing). Lyric Video Maker's dissolve, CRT channel and tape tear,
// Watercolor (the next picture soaks in like wet paint), and those for
// subjects entering (SubjectEntrances.h). Each depends only on the two
// pictures and how far along it is, so seeking and the export agree.
namespace TimingTransitions
{
struct Inputs
{
    juce::Image first, second;   // Outgoing and incoming (transparent for nothing).
    bool fromNothing = false, toNothing = false;
    float progress = 0.0f;       // 0 at the transition's beginning, 1 at its end.
    float amount = 1.0f;         // Strength: static, tearing, bleed, scatter.
    float direction = 0.0f;      // Degrees: 0 the next picture comes from the left, 90 from the top.
    double time = 0.0;           // Timeline seconds (the CRT channel's snow).
    double length = 0.5;         // Seconds the transition lasts.
    // The pictures are masked subjects (cut-outs): Watercolor is then Lyric
    // Video Maker's stage effect on their silhouettes (SubjectStages), not
    // the whole-frame wash, and nothing shows past their masks (the result no
    // more covered anywhere than the two pictures are), but for what the
    // transitions made to draw around a subject add (SubjectEntrances::drawsPastMask).
    bool subject = false;
    int threads = 0;
    TimingNames::TransitionPalette colours {}; // Its colours (transparent: its kind's own).
};

juce::Image combine(TransitionKind kind, const Inputs& inputs);

// Watercolor on its own (also used by combine).
juce::Image watercolor(const Inputs& inputs);
}
