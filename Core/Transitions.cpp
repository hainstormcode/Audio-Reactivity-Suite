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

// --- The later transitions (Styled) ------------------------------------------------------------

namespace
{
// A premultiplied pixel as floats (0..255), and the pictures read with their
// edges clamped (or nothing past them).
struct Px
{
    float a = 0.0f, r = 0.0f, g = 0.0f, b = 0.0f;
    Px operator*(float k) const { return { a * k, r * k, g * k, b * k }; }
    Px operator+(const Px& o) const { return { a + o.a, r + o.r, g + o.g, b + o.b }; }
};

struct Picture
{
    explicit Picture(const juce::Image& image)
        : source(image.getFormat() == juce::Image::ARGB ? image : image.convertedToFormat(juce::Image::ARGB)),
          data(source, juce::Image::BitmapData::readOnly), width(source.getWidth()), height(source.getHeight()) {}

    Px at(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= width || y >= height) return {};
        const auto* p = reinterpret_cast<const juce::PixelARGB*>(data.getPixelPointer(x, y));
        return { (float)p->getAlpha(), (float)p->getRed(), (float)p->getGreen(), (float)p->getBlue() };
    }
    Px clamped(int x, int y) const { return at(juce::jlimit(0, width - 1, x), juce::jlimit(0, height - 1, y)); }
    // Light (0..1) of the picture there, over black.
    float light(int x, int y) const
    {
        const auto p = clamped(x, y);
        return (0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b) / 255.0f;
    }

    juce::Image source;
    juce::Image::BitmapData data;
    int width, height;
};

float smooth(float from, float to, float value)
{
    if (from == to) return value < from ? 0.0f : 1.0f;
    const float t = juce::jlimit(0.0f, 1.0f, (value - from) / (to - from));
    return t * t * (3.0f - 2.0f * t);
}

Px mixed(const Px& from, const Px& to, float w) { return from * (1.0f - w) + to * w; }
}

juce::Image styled(Styled kind, const juce::Image& firstImage, const juce::Image& secondImage, float eased,
                   float amount, float directionDegrees, int threads)
{
    const int width = juce::jmax(firstImage.getWidth(), secondImage.getWidth());
    const int height = juce::jmax(firstImage.getHeight(), secondImage.getHeight());
    juce::Image result(juce::Image::ARGB, juce::jmax(1, width), juce::jmax(1, height), true, juce::SoftwareImageType());
    if (width <= 0 || height <= 0 || !firstImage.isValid() || !secondImage.isValid()) return result;
    const Picture first(firstImage), second(secondImage);
    const float p = juce::jlimit(0.0f, 1.0f, eased);
    const float strength = juce::jlimit(0.0f, 1.0f, amount);
    const float radians = juce::degreesToRadians(directionDegrees);
    const float dx = std::cos(radians), dy = std::sin(radians);
    const float w = (float)width, h = (float)height;
    const float swell = std::sin(p * juce::MathConstants<float>::pi); // 0 at both ends, 1 in the middle.
    // How far along the direction a pixel is (0 where the travel starts, 1 where it ends).
    const float reach = std::abs(dx) * w + std::abs(dy) * h;
    const auto along = [&](int x, int y)
    {
        const float d = ((float)x - w * 0.5f) * dx + ((float)y - h * 0.5f) * dy;
        return juce::jlimit(0.0f, 1.0f, d / juce::jmax(1.0f, reach) + 0.5f);
    };
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    runRowsParallel([&](int y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(y));
        for (int x = 0; x < width; ++x)
        {
            Px c;
            switch (kind)
            {
                case Styled::luma:
                {
                    // Bright areas of the next picture first; a soft edge at low strength.
                    const float soft = 0.04f + 0.4f * (1.0f - strength);
                    const float light = second.light(x, y);
                    c = mixed(first.at(x, y), second.at(x, y), smooth(0.0f, soft, p * (1.0f + soft) - (1.0f - light)));
                    break;
                }
                case Styled::whip:
                {
                    // Both pictures travel a frame's length; taps along the travel streak them.
                    // (A whole frame along its longer part, so the last picture is gone at the end in any direction.)
                    const float longest = juce::jmax(std::abs(dx), std::abs(dy), 1.0e-3f);
                    const float frameX = dx / longest * w, frameY = dy / longest * h;
                    const float blur = strength * swell * 0.16f;
                    constexpr int taps = 9;
                    for (int i = 0; i < taps; ++i)
                    {
                        const float o = ((float)i / (float)(taps - 1) - 0.5f) * blur - p;
                        const float sx = (float)x + frameX * o, sy = (float)y + frameY * o;
                        // Past the outgoing picture's trailing edge: the incoming one, a frame behind it.
                        const int fx = juce::roundToInt(sx), fy = juce::roundToInt(sy);
                        const bool inFirst = fx >= 0 && fy >= 0 && fx < width && fy < height;
                        const auto tap = inFirst ? first.at(fx, fy)
                                                 : second.clamped(juce::roundToInt(sx + frameX), juce::roundToInt(sy + frameY));
                        c = c + tap * (1.0f / (float)taps);
                    }
                    break;
                }
                case Styled::flash:
                {
                    c = mixed(first.at(x, y), second.at(x, y), smooth(0.38f, 0.62f, p));
                    const float flash = swell * swell * strength;
                    // Towards white where there is picture (and a little where there is none).
                    const float cover = juce::jmax(c.a, 255.0f * flash * 0.6f);
                    c.r += (cover - c.r) * flash;
                    c.g += (cover - c.g) * flash;
                    c.b += (cover - c.b) * flash;
                    c.a = cover;
                    break;
                }
                case Styled::stagger:
                {
                    const float apart = 0.28f * strength, span = juce::jmax(0.05f, 1.0f - 2.0f * apart);
                    const auto a = first.at(x, y), b = second.at(x, y);
                    const float wr = smooth(0.0f, 1.0f, (p) / span), wg = smooth(0.0f, 1.0f, (p - apart) / span),
                                wb = smooth(0.0f, 1.0f, (p - 2.0f * apart) / span);
                    c.r = a.r + (b.r - a.r) * wr;
                    c.g = a.g + (b.g - a.g) * wg;
                    c.b = a.b + (b.b - a.b) * wb;
                    c.a = juce::jmax(a.a + (b.a - a.a) * wg, c.r, c.g, c.b);
                    break;
                }
                case Styled::gate:
                {
                    // The film slips up one frame: the next picture follows the last, a frame line between.
                    const float jitter = strength * swell * 0.012f * std::sin(p * 91.0f);
                    const float yy = (float)y + (p + jitter) * h;
                    const float line = h * (0.012f + 0.03f * strength);
                    c = yy < h ? first.at(x, juce::roundToInt(yy)) : second.at(x, juce::roundToInt(yy - h));
                    if (p > 0.0f && p < 1.0f)
                    {
                        const float dark = 1.0f - smooth(line * 0.5f, line, std::abs(yy - h));
                        c.r *= 1.0f - dark; c.g *= 1.0f - dark; c.b *= 1.0f - dark;
                        // (A frame line is opaque black over picture.)
                        c.a = juce::jmax(c.a, 255.0f * dark * juce::jmin(1.0f, (first.at(x, y).a + second.at(x, y).a) / 255.0f));
                    }
                    break;
                }
                case Styled::halftone:
                {
                    const float cell = juce::jmax(5.0f, w / 90.0f * (0.6f + 2.4f * strength));
                    const float cx = (std::floor((float)x / cell) + 0.5f) * cell, cy = (std::floor((float)y / cell) + 0.5f) * cell;
                    const float distance = std::hypot((float)x - cx, (float)y - cy) / cell; // 0 at a dot's centre, 0.707 at a cell's corner.
                    // Dots where the next picture is brighter grow sooner.
                    const float light = second.light(juce::roundToInt(cx), juce::roundToInt(cy));
                    const float radius = p * (0.78f + 0.3f * light) * (1.0f + 0.25f * p);
                    c = mixed(first.at(x, y), second.at(x, y), (1.0f - smooth(radius - 1.2f / cell, radius + 1.2f / cell, distance)) * smooth(0.0f, 0.04f, p));
                    break;
                }
                case Styled::slit:
                {
                    // Each line across the travel changes at its own moment; the next picture slides in as it does.
                    const float spread = 0.25f + 0.75f * strength;
                    const float local = juce::jlimit(0.0f, 1.0f, (p * (1.0f + spread) - along(x, y) * spread) / 1.0f);
                    const float settle = std::sin(local * juce::MathConstants<float>::pi); // (Still at both ends.)
                    const int ox = juce::roundToInt(-dx * settle * w * 0.08f), oy = juce::roundToInt(-dy * settle * h * 0.08f);
                    c = mixed(first.clamped(x - ox, y - oy), second.clamped(x + ox, y + oy), smooth(0.25f, 0.75f, local));
                    break;
                }
                case Styled::zoom:
                {
                    // Out from the middle: the last picture grows and streaks, the next comes up from small.
                    const float fx = (float)x - w * 0.5f, fy = (float)y - h * 0.5f;
                    const float blur = strength * swell * 0.22f;
                    const float firstScale = 1.0f + 1.6f * p * p, secondScale = 0.75f + 0.25f * smooth(0.0f, 1.0f, p);
                    const float mix = smooth(0.3f, 0.7f, p);
                    constexpr int taps = 8;
                    for (int i = 0; i < taps; ++i)
                    {
                        const float k = 1.0f + ((float)i / (float)(taps - 1) - 0.5f) * blur;
                        const auto a = mix < 1.0f ? first.at(juce::roundToInt(w * 0.5f + fx * k / firstScale), juce::roundToInt(h * 0.5f + fy * k / firstScale)) : Px();
                        // (Its edges carried outwards while it is small: no border around it.)
                        const auto b = mix > 0.0f ? second.clamped(juce::roundToInt(w * 0.5f + fx * k / secondScale), juce::roundToInt(h * 0.5f + fy * k / secondScale)) : Px();
                        c = c + mixed(a, b, mix) * (1.0f / (float)taps);
                    }
                    break;
                }
            }
            const float alpha = juce::jlimit(0.0f, 255.0f, c.a);
            const auto channel = [alpha](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, alpha, value)); };
            row[x].setARGB((juce::uint8)juce::roundToInt(alpha), channel(c.r), channel(c.g), channel(c.b));
        }
    }, height, juce::jmax(1, threads));
    return result;
}
}
