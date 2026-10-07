#include "FrameRenderer.h"
#include "LookRenderer.h"
#include "PresetBlend.h"
#include "RenderKit.h"
#include "Transitions.h"

using namespace RenderKit;

namespace FrameRenderer
{
void render(juce::Graphics& g, int width, int height, double timeSeconds, const juce::String& text,
            const LookParams& params, float bass, float mid, float treble, float previewQuality,
            int maxThreads, bool useTextCache, const LyricRenderContext& context)
{
    juce::Rectangle<int> bounds(0, 0, width, height);
    if (bounds.isEmpty()) return;

    if (params.blendBank != nullptr)
    {
        const auto segment = PresetBlend::resolve(params);
        const float position = segment.fraction;
        // Ease both ends so automation can park on a verse/chorus slot without
        // a hard velocity change. No time-based smoothing: seeking is exact.
        const float eased = position * position * position * (position * (position * 6.0f - 15.0f) + 10.0f);
        // Scenes are rendered straight to images and composited from those;
        // no intermediate full-frame copies.
        const auto scene = [&](const LookParams& look)
        {
            return LookRenderer::render(width, height, context.timed ? context.timelineTime : timeSeconds, text, look,
                                   bass, mid, treble, previewQuality, maxThreads, useTextCache, context);
        };
        const auto present = [&](const juce::Image& image)
        {
            g.setOpacity(1.0f);
            g.drawImage(image, bounds.toFloat());
        };
        if (position <= 0.0f || position >= 1.0f
            || (segment.transition == PresetTransition::blend && segment.first == segment.second))
        {
            present(scene(position >= 1.0f ? segment.second : segment.first));
            return;
        }
        if (segment.transition == PresetTransition::blend && segment.first.fontChoice == segment.second.fontChoice)
        {
            present(scene(PresetBlend::interpolate(segment.first, segment.second, eased)));
            return;
        }

        auto firstLook = segment.first, secondLook = segment.second;
        if (segment.transition == PresetTransition::blend)
        {
            // Fonts cannot interpolate numerically; dissolve glyphs while all
            // numeric settings still move continuously between the two looks.
            firstLook = secondLook = PresetBlend::interpolate(segment.first, segment.second, eased);
            firstLook.fontChoice = segment.first.fontChoice;
            secondLook.fontChoice = segment.second.fontChoice;
        }
        else
            PresetBlend::fadeLivingLetters(firstLook, secondLook, eased);
        const auto first = scene(firstLook);
        const auto second = scene(secondLook);
        const int threads = renderThreadCount(maxThreads);
        // Transparent background on either side: the transition mixes alpha.
        const bool alpha = !context.opaque
                        && (firstLook.effects.bgTransparent > 0.0f || secondLook.effects.bgTransparent > 0.0f);
        switch (segment.transition)
        {
            case PresetTransition::swipe: Transitions::swipe(g, first, second, eased); break;
            case PresetTransition::tear: Transitions::tapeTear(g, first, second, eased, segment.amount, threads, alpha); break;
            case PresetTransition::crt:
                Transitions::crtChannel(g, first, second, position, eased, segment.amount,
                                        context.timed ? context.timelineTime : timeSeconds, threads, alpha);
                break;
            case PresetTransition::blend: Transitions::dissolve(g, first, second, eased, alpha, threads); break;
        }
        return;
    }

    g.setOpacity(1.0f);
    g.drawImage(LookRenderer::render(width, height, timeSeconds, text, params, bass, mid, treble,
                                previewQuality, maxThreads, useTextCache, context),
                bounds.toFloat());
}
}
