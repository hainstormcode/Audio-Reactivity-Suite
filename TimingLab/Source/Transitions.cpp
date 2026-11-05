#include "Transitions.h"
#include "RenderKit.h"

using namespace RenderKit;

namespace Transitions
{
namespace
{
uint32_t hash(uint32_t v)
{
    v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
    v *= 0x846ca68bU; return v ^ (v >> 16);
}
}

void dissolve(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased,
              bool alpha, int threads)
{
    if (alpha)
    {
        // Drawing the second look over the first would leave the first
        // showing through the second's transparent background to the end:
        // mix the premultiplied pixels instead, alpha included.
        const int width = first.getWidth(), height = first.getHeight();
        const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
        const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
        juce::Image mixed(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
        juce::Image::BitmapData pixels(mixed, juce::Image::BitmapData::writeOnly);
        const float keep = 1.0f - eased;
        runRowsParallel([&](int y)
        {
            const auto* a = reinterpret_cast<const juce::PixelARGB*>(firstPixels.getLinePointer(y));
            const auto* b = reinterpret_cast<const juce::PixelARGB*>(secondPixels.getLinePointer(y));
            auto* out = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
            const auto mix = [&](juce::uint8 from, juce::uint8 to)
            {
                return (juce::uint8)juce::roundToInt((float)from * keep + (float)to * eased);
            };
            for (int x = 0; x < width; ++x)
                out[x].setARGB(mix(a[x].getAlpha(), b[x].getAlpha()), mix(a[x].getRed(), b[x].getRed()),
                               mix(a[x].getGreen(), b[x].getGreen()), mix(a[x].getBlue(), b[x].getBlue()));
        }, height, threads);
        g.drawImageAt(mixed, 0, 0);
        return;
    }
    g.drawImageAt(first, 0, 0);
    const juce::Graphics::ScopedSaveState save(g);
    g.setOpacity(eased);
    g.drawImageAt(second, 0, 0);
}

void swipe(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased)
{
    const int width = first.getWidth();
    // A weighted push: accelerate, carry through, then gently settle.
    const int displacement = juce::roundToInt(eased * (float)width);
    g.drawImageAt(first, -displacement, 0);
    g.drawImageAt(second, width - displacement, 0);
}

void crtChannel(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float position,
                float eased, float amount, double timeline, int threads, bool alpha)
{
    const int width = first.getWidth(), height = first.getHeight();
    // The two looks crossfade underneath a detuned channel: faint snow
    // over the whole frame, with fully opaque static only in glitched
    // horizontal bars. Everything is seeded from song time so preview,
    // export and a seek back to the same frame agree.
    const auto tick = (uint32_t)std::fmod(std::abs(timeline) * 30.0, 4294967295.0);
    const float envelope = std::sin(position * juce::MathConstants<float>::pi);
    // Static opacity (the node's amount) scales the snow and the bars.
    const float staticOpacity = juce::jlimit(0.0f, 1.0f, amount);
    const float snow = 0.16f * juce::jmin(1.0f, envelope * 4.0f) * staticOpacity;
    const float barChance = 0.34f * envelope * std::sqrt(envelope);
    const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
    juce::Image channel(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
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
            const bool inBar = x >= barStart && x < barEnd;
            if (alpha)
            {
                // (Jittered past the frame's edge: nothing there, not the far side.)
                if (x + shift < 0 || x + shift >= width)
                {
                    outRow[x].setARGB(0, 0, 0, 0);
                    continue;
                }
                // Premultiplied: the looks mix with their alpha, and the
                // snow and static bars are solid picture over transparency.
                const float mix = inBar ? staticOpacity : snow, level = noise * 255.0f;
                const auto& a = firstRow[sourceX];
                const auto& b = secondRow[sourceX];
                const auto channel = [&](juce::uint8 from, juce::uint8 to, float solid)
                {
                    const float scene = (float)from + ((float)to - (float)from) * eased;
                    return (juce::uint8)juce::jlimit(0, 255, juce::roundToInt(scene + (solid - scene) * mix));
                };
                // The static goes only where there is picture (a cut-out or a
                // lyric gets none past its edges), as opaque as the picture is there.
                const auto outAlpha = channel(a.getAlpha(), b.getAlpha(), (float)juce::jmax(a.getAlpha(), b.getAlpha()));
                outRow[x].setARGB(outAlpha, juce::jmin(outAlpha, channel(a.getRed(), b.getRed(), level)),
                                  juce::jmin(outAlpha, channel(a.getGreen(), b.getGreen(), level)),
                                  juce::jmin(outAlpha, channel(a.getBlue(), b.getBlue(), level)));
                continue;
            }
            const auto scene = juce::Colour(firstRow[sourceX].getUnpremultiplied())
                                   .interpolatedWith(juce::Colour(secondRow[sourceX].getUnpremultiplied()), eased);
            outRow[x] = scene.interpolatedWith(colour, inBar ? staticOpacity : snow).getPixelARGB();
        }
    }, height, threads);
    g.drawImageAt(channel, 0, 0);
}

void tapeTear(juce::Graphics& g, const juce::Image& first, const juce::Image& second, float eased,
              float amount, int threads, bool alpha)
{
    const int width = first.getWidth(), height = first.getHeight();
    // Tape tear: the picture is torn into horizontal strips like a
    // chewed VHS tape. Each strip flips to the next look at its own
    // moment, and is dragged sideways, with a colour-fringed edge, as
    // it passes through the tear. Strips come from fixed seeds and the
    // Blend position alone, so seeking and export agree.
    const float strength = juce::jlimit(0.0f, 1.0f, amount);
    const auto unit = [&](uint32_t v) { return (float)(hash(v) & 0xffffU) / 65535.0f; };
    // Strip boundaries on a 720-row reference, uneven heights.
    std::vector<int> edges { 0 };
    for (uint32_t k = 0; edges.back() < 720; ++k)
        edges.push_back(edges.back() + 6 + (int)(unit(k * 31U + 7U) * 46.0f));
    const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
    juce::Image torn(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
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
        if (alpha)
        {
            // Premultiplied samples keep each look's transparency; the flare
            // is solid white light.
            const auto raw = [&](int x) { return row[((x % width) + width) % width]; };
            for (int x = 0; x < width; ++x)
            {
                const int sx = x + shift;
                const auto centre = raw(sx);
                const auto lift = [flare](float v) { return (juce::uint8)juce::jlimit(0.0f, 255.0f, v + (255.0f - v) * flare); };
                const auto a = lift((float)centre.getAlpha());
                outRow[x].setARGB(a, juce::jmin(a, lift((float)raw(sx + fringe).getRed())),
                                  juce::jmin(a, lift((float)centre.getGreen())),
                                  juce::jmin(a, lift((float)raw(sx - fringe).getBlue())));
            }
            return;
        }
        for (int x = 0; x < width; ++x)
        {
            const int sx = x + shift;
            const auto centre = at(sx);
            auto r = (float)at(sx + fringe).getRed(), gr = (float)centre.getGreen(), b = (float)at(sx - fringe).getBlue();
            r += (255.0f - r) * flare; gr += (255.0f - gr) * flare; b += (255.0f - b) * flare;
            outRow[x].setARGB(255, (uint8_t)juce::jlimit(0.0f, 255.0f, r), (uint8_t)juce::jlimit(0.0f, 255.0f, gr),
                              (uint8_t)juce::jlimit(0.0f, 255.0f, b));
        }
    }, height, threads);
    g.drawImageAt(torn, 0, 0);
}
}
