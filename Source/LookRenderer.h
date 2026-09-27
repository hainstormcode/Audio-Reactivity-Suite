#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"

// One look (no snapshot bank) rendered to a new opaque image: the CRT light
// layers, the materials (Watercolor, Cut-Paper), letter effects, vines and
// visualizations, then framing and grade.
namespace LookRenderer
{
juce::Image render(int width, int height, double timeSeconds, const juce::String& text,
                   const LookParams& params, float bass, float mid, float treble,
                   float previewQuality, int maxThreads, bool useTextCache,
                   const LyricRenderContext& context);
}
