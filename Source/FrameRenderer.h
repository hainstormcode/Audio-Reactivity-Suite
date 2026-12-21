#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"

// One output frame: the look itself, or (with a snapshot bank) the two
// snapshots either side of Blend combined by their node's transition.
namespace FrameRenderer
{
void render(juce::Graphics& g, int width, int height, double timeSeconds, const juce::String& text,
            const LookParams& params, float bass, float mid, float treble,
            float previewQuality = 1.0f, int maxThreads = 0, bool useTextCache = false,
            const LyricRenderContext& context = {});
// The same frame as an image of its own (the export: no copy into a Graphics).
juce::Image renderImage(int width, int height, double timeSeconds, const juce::String& text,
                        const LookParams& params, float bass, float mid, float treble,
                        float previewQuality = 1.0f, int maxThreads = 0, bool useTextCache = false,
                        const LyricRenderContext& context = {});
}
