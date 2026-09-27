#include "FrameRenderer.h"
#include "LookRenderer.h"
#include "PresetBlend.h"
#include "RenderKit.h"

using namespace RenderKit;

namespace FrameRenderer
{
void render(juce::Graphics& g, int width, int height,
                                       double timeSeconds, const juce::String& text,
                                       const LookParams& params,
                                       float bass, float mid, float treble,
                                       float previewQuality,
                                       int maxThreads,
                                       bool useTextCache,
                                       const LyricRenderContext& context)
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
        const auto first = scene(firstLook);
        const auto second = scene(secondLook);
        if (segment.transition == PresetTransition::swipe)
        {
            // A weighted push: accelerate, carry through, then gently settle.
            const int displacement = juce::roundToInt(eased * (float)width);
            g.drawImageAt(first, -displacement, 0);
            g.drawImageAt(second, width - displacement, 0);
        }
        else if (segment.transition == PresetTransition::tear)
        {
            // Tape tear: the picture is torn into horizontal strips like a
            // chewed VHS tape. Each strip flips to the next look at its own
            // moment, and is dragged sideways, with a colour-fringed edge, as
            // it passes through the tear. Strips come from fixed seeds and the
            // Blend position alone, so seeking and export agree.
            const float strength = juce::jlimit(0.0f, 1.0f, segment.amount);
            const auto hash = [](uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
                                               v *= 0x846ca68bU; return v ^ (v >> 16); };
            const auto unit = [&](uint32_t v) { return (float)(hash(v) & 0xffffU) / 65535.0f; };
            // Strip boundaries on a 720-row reference, uneven heights.
            std::vector<int> edges { 0 };
            for (uint32_t k = 0; edges.back() < 720; ++k)
                edges.push_back(edges.back() + 6 + (int)(unit(k * 31U + 7U) * 46.0f));
            const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
            juce::Image torn(juce::Image::ARGB, width, height, true);
            juce::Image::BitmapData pixels(torn, juce::Image::BitmapData::writeOnly);
            runRowsParallel([&](int y)
            {
                const int referenceY = y * 720 / height;
                const auto strip = (uint32_t)(std::upper_bound(edges.begin(), edges.end(), referenceY) - edges.begin());
                // When this strip switches (spread over the middle 80%).
                const float moment = 0.1f + 0.8f * unit(strip * 2654435761U + 11U);
                const float distance = (eased - moment) / 0.16f;
                const float pull = std::exp(-distance * distance) * strength;
                const float side = unit(strip * 97U + 3U) < 0.5f ? -1.0f : 1.0f;
                const int shift = juce::roundToInt(side * pull * (0.06f + 0.22f * unit(strip * 13U + 5U)) * (float)width);
                const int fringe = juce::roundToInt(pull * 0.012f * (float)width) + (pull > 0.05f ? 1 : 0);
                const bool next = eased >= moment;
                const auto& source = next ? secondPixels : firstPixels;
                const auto* row = reinterpret_cast<const juce::PixelARGB*>(source.getLinePointer(y));
                auto* outRow = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
                const auto at = [&](int x) { return row[((x % width) + width) % width].getUnpremultiplied(); };
                // A torn edge: the strip's top rows flare and lose sync.
                const float flare = pull * (referenceY - edges[strip - 1] < 3 ? 0.55f : 0.0f);
                for (int x = 0; x < width; ++x)
                {
                    const int sx = x + shift;
                    const auto centre = at(sx);
                    auto r = (float)at(sx + fringe).getRed(), gr = (float)centre.getGreen(), b = (float)at(sx - fringe).getBlue();
                    r += (255.0f - r) * flare; gr += (255.0f - gr) * flare; b += (255.0f - b) * flare;
                    outRow[x].setARGB(255, (uint8_t)juce::jlimit(0.0f, 255.0f, r), (uint8_t)juce::jlimit(0.0f, 255.0f, gr),
                                      (uint8_t)juce::jlimit(0.0f, 255.0f, b));
                }
            }, height, renderThreadCount(maxThreads));
            g.drawImageAt(torn, 0, 0);
        }
        else if (segment.transition == PresetTransition::blend)
        {
            g.drawImageAt(first, 0, 0);
            const juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(eased);
            g.drawImageAt(second, 0, 0);
        }
        else
        {
            // The two looks crossfade underneath a detuned channel: faint snow
            // over the whole frame, with fully opaque static only in glitched
            // horizontal bars. Everything is seeded from song time so preview,
            // export and a seek back to the same frame agree.
            const double timeline = context.timed ? context.timelineTime : timeSeconds;
            const auto tick = (uint32_t)std::fmod(std::abs(timeline) * 30.0, 4294967295.0);
            const float envelope = std::sin(position * juce::MathConstants<float>::pi);
            // Static opacity (the node's amount) scales the snow and the bars.
            const float staticOpacity = juce::jlimit(0.0f, 1.0f, segment.amount);
            const float snow = 0.16f * juce::jmin(1.0f, envelope * 4.0f) * staticOpacity;
            const float barChance = 0.34f * envelope * std::sqrt(envelope);
            const auto hash = [](uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
                                               v *= 0x846ca68bU; return v ^ (v >> 16); };
            const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
            juce::Image channel(juce::Image::ARGB, width, height, true);
            juce::Image::BitmapData pixels(channel, juce::Image::BitmapData::writeOnly);
            // Every row depends only on its y, x and the tick: rows run in parallel.
            runRowsParallel([&](int y)
            {
                const int referenceY = y * 720 / height;
                // Bars are built from uneven row bands; neighbouring hits merge
                // into thicker tears. Some only cover part of the scanline.
                const uint32_t band = (uint32_t)(referenceY / (18 + (int)(hash(tick * 7919U) % 30U)));
                const auto barSeed = hash(band * 2654435761U ^ tick);
                const bool bar = (float)(barSeed % 1000U) / 1000.0f < barChance;
                const int barStart = bar && (barSeed & 0x10000U) ? (int)((barSeed >> 20) % (uint32_t)width) : 0;
                const int barEnd = bar ? ((barSeed & 0x20000U) ? juce::jmin(width, barStart + width / 3
                                              + (int)((barSeed >> 8) % (uint32_t)juce::jmax(1, width / 2))) : width) : 0;
                const int shift = juce::roundToInt(((int)(hash((uint32_t)(referenceY / 14) ^ tick) % 101) - 50)
                                                       * envelope * width / (bar ? 400.0f : 1000.0f));
                const auto* firstRow = reinterpret_cast<const juce::PixelARGB*>(firstPixels.getLinePointer(y));
                const auto* secondRow = reinterpret_cast<const juce::PixelARGB*>(secondPixels.getLinePointer(y));
                auto* outRow = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
                for (int x = 0; x < width; ++x)
                {
                    const auto seed = hash((uint32_t)(x * 1280 / width) + (uint32_t)referenceY * 1280U + tick * 1664525U);
                    const float noise = (float)(seed & 255U) / 255.0f;
                    const auto colour = juce::Colour::fromFloatRGBA(noise, noise, noise, 1.0f);
                    const int sourceX = (x + shift + width) % width;
                    const auto scene = juce::Colour(firstRow[sourceX].getUnpremultiplied())
                                           .interpolatedWith(juce::Colour(secondRow[sourceX].getUnpremultiplied()), eased);
                    const bool inBar = x >= barStart && x < barEnd;
                    outRow[x] = scene.interpolatedWith(colour, inBar ? staticOpacity : snow).getPixelARGB();
                }
            }, height, renderThreadCount(maxThreads));
            g.drawImageAt(channel, 0, 0);
        }
        return;
    }

    g.setOpacity(1.0f);
    g.drawImage(LookRenderer::render(width, height, timeSeconds, text, params, bass, mid, treble,
                                previewQuality, maxThreads, useTextCache, context),
                bounds.toFloat());
}
}
