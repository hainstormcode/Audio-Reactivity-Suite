#include "FrameRenderer.h"
#include "LookRenderer.h"
#include "PresetBlend.h"
#include "RenderKit.h"
#include "Transitions.h"
#include <cmath>

using namespace RenderKit;

namespace FrameRenderer
{
namespace
{
// A number a frame can be drawn from: not NaN or infinity, and not so large
// (thirty years of seconds) that arithmetic on it stops being exact.
template <typename Number>
bool usable(Number value) { return std::isfinite(value) && std::abs(value) < (Number)1.0e9; }
template <typename Number>
Number numberOr(Number value, Number fallback) { return usable(value) ? value : fallback; }
}

void render(juce::Graphics& g, int width, int height, double timeSeconds, const juce::String& text,
            const LookParams& params, float bass, float mid, float treble, float previewQuality,
            int maxThreads, bool useTextCache, const LyricRenderContext& context)
{
    juce::Rectangle<int> bounds(0, 0, width, height);
    if (bounds.isEmpty()) return;

    // What a host hands over is not always a number (a transport position of
    // NaN, a tempo of infinity, levels from a NaN sample). Positions and
    // sizes in the frame are computed from these, so such a value is
    // replaced before anything is drawn from it.
    if (!(usable(timeSeconds) && usable(bass) && usable(mid) && usable(treble) && usable(previewQuality)
          && usable(context.elapsed) && usable(context.timelineTime) && usable(context.duration)
          && usable(context.previousDuration) && usable(context.beat) && usable(context.sinceDrop)))
    {
        auto numbers = context;
        numbers.elapsed = numberOr(context.elapsed, 0.0);
        numbers.timelineTime = numberOr(context.timelineTime, 0.0);
        numbers.duration = numberOr(context.duration, 0.0);
        numbers.previousDuration = numberOr(context.previousDuration, 0.0);
        numbers.beatValid = context.beatValid && usable(context.beat);
        numbers.beat = numberOr(context.beat, 0.0);
        numbers.sinceDrop = numberOr(context.sinceDrop, -1.0);
        render(g, width, height, numberOr(timeSeconds, 0.0), text, params, numberOr(bass, 0.0f), numberOr(mid, 0.0f),
               numberOr(treble, 0.0f), numberOr(previewQuality, 1.0f), maxThreads, useTextCache, numbers);
        return;
    }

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
            default:
            {
                // The later transitions (Transitions::Styled, shared with Timing Lab), in the same order.
                const auto kind = (Transitions::Styled)((int)segment.transition - (int)PresetTransition::luma);
                g.setOpacity(1.0f);
                g.drawImageAt(Transitions::styled(kind, first, second, eased, segment.amount, 0.0f, threads), 0, 0);
                break;
            }
        }
        return;
    }

    g.setOpacity(1.0f);
    g.drawImage(LookRenderer::render(width, height, timeSeconds, text, params, bass, mid, treble,
                                previewQuality, maxThreads, useTextCache, context),
                bounds.toFloat());
}

juce::Image renderImage(int width, int height, double timeSeconds, const juce::String& text,
                        const LookParams& params, float bass, float mid, float treble, float previewQuality,
                        int maxThreads, bool useTextCache, const LyricRenderContext& context)
{
    if (width <= 0 || height <= 0) return {};
    // One look, numbers a frame can be drawn from: the look's own image.
    if (params.blendBank == nullptr && usable(timeSeconds) && usable(bass) && usable(mid) && usable(treble) && usable(previewQuality)
        && usable(context.elapsed) && usable(context.timelineTime) && usable(context.duration)
        && usable(context.previousDuration) && usable(context.beat) && usable(context.sinceDrop))
        return LookRenderer::render(width, height, timeSeconds, text, params, bass, mid, treble,
                                    previewQuality, maxThreads, useTextCache, context);
    // Snapshots and their transitions are composed into a frame.
    auto image = RenderKit::layerImage(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(image);
        render(g, width, height, timeSeconds, text, params, bass, mid, treble, previewQuality, maxThreads, useTextCache, context);
    }
    return image;
}
}
