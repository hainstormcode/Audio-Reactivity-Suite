#include "ChromaKey.h"
#include "RenderKit.h"
#include <cmath>

namespace ChromaKey
{
namespace
{
struct Chroma
{
    float y = 0.0f, cb = 0.0f, cr = 0.0f;
};

Chroma chromaOf(float r, float g, float b)
{
    // BT.601, as the colour of a video's pixels.
    const float y = 0.299f * r + 0.587f * g + 0.114f * b;
    return { y, (b - y) * 0.564f, (r - y) * 0.713f };
}

float smoothstep(float edge0, float edge1, float x)
{
    if (edge1 <= edge0) return x < edge0 ? 0.0f : 1.0f;
    const float t = juce::jlimit(0.0f, 1.0f, (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// The key colour worked out once.
struct Prepared
{
    Chroma key;
    float keyChroma = 0.0f;      // How coloured the key is (0: a grey).
    float dirCb = 0.0f, dirCr = 0.0f; // Its chroma's direction.
    float lumaWeight = 1.0f;     // How much brightness counts.
    float inner = 0.0f, outer = 0.0f, spill = 0.0f;
    bool invert = false;
};

Prepared prepare(const ChromaKeySettings& settings)
{
    Prepared p;
    p.key = chromaOf(settings.colour.getFloatRed(), settings.colour.getFloatGreen(), settings.colour.getFloatBlue());
    p.keyChroma = std::sqrt(p.key.cb * p.key.cb + p.key.cr * p.key.cr);
    if (p.keyChroma > 1.0e-4f)
    {
        p.dirCb = p.key.cb / p.keyChroma;
        p.dirCr = p.key.cr / p.keyChroma;
    }
    // A coloured key: mostly by chroma (a screen lit unevenly is still the
    // screen); a grey one: by brightness alone.
    p.lumaWeight = juce::jmap(juce::jlimit(0.0f, 1.0f, p.keyChroma / 0.25f), 1.0f, 0.12f);
    p.inner = juce::jlimit(0.0f, 1.0f, settings.tolerance) * 0.5f;
    p.outer = p.inner + 0.01f + juce::jlimit(0.0f, 1.0f, settings.softness) * 0.3f;
    // (No spill to take out of a grey key: it has no tint.)
    p.spill = juce::jlimit(0.0f, 1.0f, settings.spill) * juce::jlimit(0.0f, 1.0f, p.keyChroma / 0.1f);
    p.invert = settings.invert;
    if (p.invert) p.spill = 0.0f; // (What stays is the key colour itself: its tint is the point.)
    return p;
}

float keepWith(const Prepared& p, float& r, float& g, float& b)
{
    auto c = chromaOf(r, g, b);
    const float dcb = c.cb - p.key.cb, dcr = c.cr - p.key.cr, dy = c.y - p.key.y;
    const float distance = std::sqrt(dcb * dcb + dcr * dcr + p.lumaWeight * dy * dy);
    const float near = smoothstep(p.inner, p.outer, distance);
    const float alpha = p.invert ? 1.0f - near : near;
    if (alpha > 0.0f && p.spill > 0.0f)
    {
        // The key's tint taken out: its share of the pixel's chroma, along
        // the key's direction, removed (no further than grey).
        const float along = c.cb * p.dirCb + c.cr * p.dirCr;
        if (along > 0.0f)
        {
            c.cb -= p.spill * along * p.dirCb;
            c.cr -= p.spill * along * p.dirCr;
            r = c.y + c.cr / 0.713f;
            b = c.y + c.cb / 0.564f;
            g = (c.y - 0.299f * r - 0.114f * b) / 0.587f;
            r = juce::jlimit(0.0f, 1.0f, r);
            g = juce::jlimit(0.0f, 1.0f, g);
            b = juce::jlimit(0.0f, 1.0f, b);
        }
    }
    return alpha;
}
}

float keep(const ChromaKeySettings& key, float& r, float& g, float& b)
{
    if (!key.on) return 1.0f;
    return keepWith(prepare(key), r, g, b);
}

juce::Image apply(const juce::Image& picture, const ChromaKeySettings& key, int threads)
{
    if (!key.on || !picture.isValid()) return picture;
    const auto prepared = prepare(key);
    const int width = picture.getWidth(), height = picture.getHeight();
    juce::Image result(juce::Image::ARGB, width, height, false, RenderKit::LayerImageType());
    const juce::Image::BitmapData in(picture, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    RenderKit::runRowsParallel([&](int y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(y));
        const auto* source = in.getLinePointer(y);
        for (int x = 0; x < width; ++x)
        {
            // (Unpremultiplied: a see-through pixel keeps its colour.)
            const auto colour = in.pixelFormat == juce::Image::ARGB
                                  ? reinterpret_cast<const juce::PixelARGB*>(source)[x].getUnpremultiplied()
                                  : in.getPixelColour(x, y).getPixelARGB();
            float r = colour.getRed() / 255.0f, g = colour.getGreen() / 255.0f, b = colour.getBlue() / 255.0f;
            const float a = colour.getAlpha() / 255.0f * keepWith(prepared, r, g, b);
            const auto channel = [a](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, 1.0f, value) * a * 255.0f); };
            row[x].setARGB((juce::uint8)juce::roundToInt(a * 255.0f), channel(r), channel(g), channel(b));
        }
    }, height, threads);
    return result;
}

juce::Colour sample(const juce::Image& picture, juce::Point<int> point, int radius)
{
    if (!picture.isValid()) return {};
    double r = 0.0, g = 0.0, b = 0.0, weight = 0.0;
    for (int y = point.y - radius; y <= point.y + radius; ++y)
        for (int x = point.x - radius; x <= point.x + radius; ++x)
        {
            if (x < 0 || y < 0 || x >= picture.getWidth() || y >= picture.getHeight()) continue;
            const auto colour = picture.getPixelAt(x, y); // (Unpremultiplied.)
            const double a = colour.getFloatAlpha();
            if (a < 0.5) continue;
            r += colour.getFloatRed() * a;
            g += colour.getFloatGreen() * a;
            b += colour.getFloatBlue() * a;
            weight += a;
        }
    if (weight <= 0.0) return {};
    return juce::Colour::fromFloatRGBA((float)(r / weight), (float)(g / weight), (float)(b / weight), 1.0f);
}
}
