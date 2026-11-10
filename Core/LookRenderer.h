#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"

// One look (no snapshot bank) rendered to a new image: the CRT light
// layers, the materials (Watercolor, Cut-Paper), letter effects, vines and
// visualizations, then framing and grade. Opaque, unless the look has
// Transparent background on (and the context is not `opaque`): then the
// background is keyed out into the image's (premultiplied) alpha.
namespace LookRenderer
{
juce::Image render(int width, int height, double timeSeconds, const juce::String& text,
                   const LookParams& params, float bass, float mid, float treble,
                   float previewQuality, int maxThreads, bool useTextCache,
                   const LyricRenderContext& context);

// The typeface (font_choice) a look shows at this moment: its own, or with
// Font spam on, the one for this moment's step of its fonts per second
// (FontLibrary::spamChoice), counted in whole video frames of the context's
// frame rate.
int frameFontChoice(const LookParams& params, const LyricRenderContext& context, double timeSeconds);
}
