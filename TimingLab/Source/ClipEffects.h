#pragma once

#include <juce_graphics/juce_graphics.h>
#include "LookParams.h"
#include "RenderKit.h"
#include <memory>
#include <vector>

// Clip Effects on a video clip (TIMING_LAB.md): its light (glow and bloom
// from the picture's highlights, a Gaussian blur and a sharpen), lens (CRT texture:
// curvature, RGB split, scanlines, noise, static, film grain; prism and
// echo) and opacity, laid on
// the clip's picture where it sits in the frame. (Visualizers are a
// visualizer track's: TimingRender.) The same
// numbers as the lyric's look (LookRenderer), so a look means the same on
// video as on words. The look comes in resolved for the frame: the clip's,
// with the project's design merged and Movement applied.
namespace ClipEffects
{
struct Frame
{
    double time = 0.0;  // Timeline seconds (noise, static and scanline flicker).
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
    float quality = 1.0f; // Preview quality: coarser noise and blur when lower.
    int threads = 0;
};

// Whether the look changes a video picture at all (else it is drawn as it is).
bool changesPicture(const LookParams& look);

// The picture (premultiplied ARGB, the frame's size) through the look.
// `matte` (a cut-out: its subject's cover, 0..1 a pixel of the frame, row by
// row): the picture is the whole clip, unmasked, and the matte is applied
// with the effects rather than before them. Inside the subject every pixel
// is then exactly the clip's own with the same effects (the clip under a
// cut-out shows no seam where they meet: an RGB split there samples the real
// picture across the edge, not the nothing outside the subject), and what
// spreads (the split's colour fringes, echo, glow) reaches out from the
// subject only. Glow and bloom are of the subject's own highlights.
juce::Image apply(const juce::Image& picture, const LookParams& look, const Frame& frame,
                  const RenderKit::LayerChannel* matte = nullptr);
}
