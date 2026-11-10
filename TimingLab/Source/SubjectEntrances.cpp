#include "SubjectEntrances.h"
#include "MaterialMath.h"
#include "RenderKit.h"
#include <algorithm>
#include <cmath>
#include <cstring>

using MaterialMath::hash;
using MaterialMath::noise;
using MaterialMath::smooth;

namespace SubjectEntrances
{
namespace
{
constexpr float pi = juce::MathConstants<float>::pi;

// A colour, premultiplied, 0..1.
struct C
{
    float r = 0, g = 0, b = 0, a = 0;
    C operator*(float k) const { return { r * k, g * k, b * k, a * k }; }
    C operator+(const C& o) const { return { r + o.r, g + o.g, b + o.b, a + o.a }; }
};
C mix(const C& x, const C& y, float t) { return x * (1.0f - t) + y * t; }
C over(const C& top, const C& under) { return top + under * (1.0f - top.a); }
// A straight colour at a coverage.
C solid(float r, float g, float b, float a) { return { r * a, g * a, b * a, a }; }
C solid(juce::Colour c, float a) { return solid(c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), a); }

// The transition's colours, for the one being drawn (set by render).
thread_local const TimingNames::TransitionPalette* palette = nullptr;
thread_local TransitionKind paletteKind = TransitionKind::dissolve;
juce::Colour colourOf(int slot)
{
    static const TimingNames::TransitionPalette none {};
    return TimingNames::transitionColour(palette != nullptr ? *palette : none, paletteKind, slot);
}

juce::Image blank(int w, int h)
{
    return juce::Image(juce::Image::ARGB, juce::jmax(1, w), juce::jmax(1, h), true, RenderKit::LayerImageType());
}

float fbm(float x, float y)
{
    float sum = 0.0f, amplitude = 0.5f;
    for (int octave = 0; octave < 4; ++octave)
    {
        sum += amplitude * noise(x, y);
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 5.3f;
        amplitude *= 0.5f;
    }
    return sum / 0.9375f;
}

// The subject, and what the transitions measure on it.
struct Subject
{
    int w = 0, h = 0;
    std::vector<juce::PixelARGB> pixels;
    juce::Rectangle<int> bounds;
    float cx = 0, cy = 0;
    float s = 1;         // The frame's scale (its height / 720): sizes are in 720-line pixels.
    // Distances (frame pixels) inside the silhouette to its edge, and outside it to it, on a coarser grid.
    int f = 1, sw = 0, sh = 0;
    std::vector<float> inside, outside;
    float maxInside = 1;
    // Its mean colour (straight) and the hue of its most saturated part.
    float meanR = 0.7f, meanG = 0.7f, meanB = 0.7f, hue = 0.85f;
    bool empty = true;

    explicit Subject(const juce::Image& image)
    {
        w = image.getWidth();
        h = image.getHeight();
        s = juce::jmax(90.0f, (float)h) / 720.0f;
        pixels.resize((size_t)w * (size_t)h);
        {
            const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
            const bool direct = image.getFormat() == juce::Image::ARGB && data.pixelStride == 4;
            for (int y = 0; y < h; ++y)
            {
                auto* row = pixels.data() + (size_t)y * (size_t)w;
                if (direct) std::memcpy(row, data.getLinePointer(y), (size_t)w * 4);
                else
                    for (int x = 0; x < w; ++x) row[x] = data.getPixelColour(x, y).getPixelARGB();
            }
        }
        int x1 = w, y1 = h, x2 = -1, y2 = -1;
        double sum = 0, sx = 0, sy = 0, r = 0, g = 0, b = 0, hx = 0, hy = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto& p = pixels[(size_t)y * (size_t)w + (size_t)x];
                const int a = p.getAlpha();
                if (a == 0) continue;
                x1 = juce::jmin(x1, x); y1 = juce::jmin(y1, y); x2 = juce::jmax(x2, x); y2 = juce::jmax(y2, y);
                sum += a; sx += (double)x * a; sy += (double)y * a;
                r += p.getRed(); g += p.getGreen(); b += p.getBlue();
                const auto colour = juce::Colour(p.getUnpremultiplied());
                const float sat = colour.getSaturation() * colour.getBrightness();
                const float angle = colour.getHue() * 2.0f * pi;
                hx += std::cos(angle) * sat * sat;
                hy += std::sin(angle) * sat * sat;
            }
        if (x2 < 0) return;
        empty = false;
        bounds = { x1, y1, x2 - x1 + 1, y2 - y1 + 1 };
        cx = (float)(sx / sum);
        cy = (float)(sy / sum);
        meanR = (float)(r / sum);
        meanG = (float)(g / sum);
        meanB = (float)(b / sum);
        if (std::abs(hx) + std::abs(hy) > 1.0e-3) hue = std::fmod((float)std::atan2(hy, hx) / (2.0f * pi) + 1.0f, 1.0f);
        // The distances, on a grid of at most 720 across.
        f = juce::jmax(1, (juce::jmax(w, h) + 719) / 720);
        sw = (w + f - 1) / f;
        sh = (h + f - 1) / f;
        inside.assign((size_t)sw * (size_t)sh, 0.0f);
        outside.assign(inside.size(), 0.0f);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x)
            {
                const bool in = alphaAt(juce::jmin(w - 1, x * f + f / 2), juce::jmin(h - 1, y * f + f / 2)) >= 0.5f;
                inside[(size_t)y * (size_t)sw + (size_t)x] = in ? 10000.0f : 0.0f;
                outside[(size_t)y * (size_t)sw + (size_t)x] = in ? 0.0f : 10000.0f;
            }
        MaterialMath::distanceTransform(inside, sw, sh);
        MaterialMath::distanceTransform(outside, sw, sh);
        for (auto& d : inside) d = juce::jmin(d, 9000.0f) * (float)f;
        for (auto& d : outside) d = juce::jmin(d, 9000.0f) * (float)f;
        maxInside = juce::jmax(1.0f, *std::max_element(inside.begin(), inside.end()));
    }

    C at(int x, int y) const
    {
        const auto& p = pixels[(size_t)juce::jlimit(0, h - 1, y) * (size_t)w + (size_t)juce::jlimit(0, w - 1, x)];
        return { p.getRed() / 255.0f, p.getGreen() / 255.0f, p.getBlue() / 255.0f, p.getAlpha() / 255.0f };
    }
    // Between pixels (premultiplied, bilinear; nothing past its edges).
    C sampleAt(float x, float y) const
    {
        x -= 0.5f; y -= 0.5f;
        const int ix = (int)std::floor(x), iy = (int)std::floor(y);
        const float fx = x - (float)ix, fy = y - (float)iy;
        const auto get = [&](int px, int py) { return px < 0 || py < 0 || px >= w || py >= h ? C {} : at(px, py); };
        return mix(mix(get(ix, iy), get(ix + 1, iy), fx), mix(get(ix, iy + 1), get(ix + 1, iy + 1), fx), fy);
    }
    float alphaAt(int x, int y) const { return pixels[(size_t)juce::jlimit(0, h - 1, y) * (size_t)w + (size_t)juce::jlimit(0, w - 1, x)].getAlpha() / 255.0f; }
    // Its colour without the alpha.
    static void straight(const C& c, float& r, float& g, float& b)
    {
        const float k = c.a > 1.0e-4f ? 1.0f / c.a : 0.0f;
        r = juce::jmin(1.0f, c.r * k); g = juce::jmin(1.0f, c.g * k); b = juce::jmin(1.0f, c.b * k);
    }
    static float luma(const C& c)
    {
        float r, g, b;
        straight(c, r, g, b);
        return 0.299f * r + 0.587f * g + 0.114f * b;
    }
    float sample(const std::vector<float>& field, float x, float y) const
    {
        const float gx = juce::jlimit(0.0f, (float)sw - 1.001f, x / (float)f - 0.5f);
        const float gy = juce::jlimit(0.0f, (float)sh - 1.001f, y / (float)f - 0.5f);
        const int ix = (int)gx, iy = (int)gy;
        const float fx = gx - (float)ix, fy = gy - (float)iy;
        const auto v = [&](int a, int b) { return field[(size_t)b * (size_t)sw + (size_t)a]; };
        const int jx = juce::jmin(sw - 1, ix + 1), jy = juce::jmin(sh - 1, iy + 1);
        return (v(ix, iy) * (1 - fx) + v(jx, iy) * fx) * (1 - fy) + (v(ix, jy) * (1 - fx) + v(jx, jy) * fx) * fy;
    }
    float insideAt(int x, int y) const { return sample(inside, (float)x + 0.5f, (float)y + 0.5f); }
    float outsideAt(int x, int y) const { return sample(outside, (float)x + 0.5f, (float)y + 0.5f); }
    // Around its centre, from its top, clockwise (0..1).
    float turnAt(int x, int y) const
    {
        const float angle = std::atan2((float)y - cy, (float)x - cx) + pi * 0.5f;
        return std::fmod(angle / (2.0f * pi) + 2.0f, 1.0f);
    }
    // How far along the way it comes a point is, over its bounds (0 the side it comes from, 1 the far side).
    float along(float x, float y, float ux, float uy) const
    {
        const float half = 0.5f * (std::abs(ux) * (float)bounds.getWidth() + std::abs(uy) * (float)bounds.getHeight());
        const float t = ((x - (float)bounds.getCentreX()) * ux + (y - (float)bounds.getCentreY()) * uy) / juce::jmax(1.0f, 2.0f * half);
        return juce::jlimit(0.0f, 1.0f, t + 0.5f);
    }
};

// Each pixel of a frame worked out by `pixel(x, y)`, rows on the render threads.
template <typename Fn>
juce::Image perPixel(const Subject& sub, int threads, const Fn& pixel)
{
    auto out = blank(sub.w, sub.h);
    juce::Image::BitmapData data(out, juce::Image::BitmapData::writeOnly);
    RenderKit::runRowsParallel([&](int y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(data.getLinePointer(y));
        for (int x = 0; x < sub.w; ++x)
        {
            const C c = pixel(x, y);
            const float a = juce::jlimit(0.0f, 1.0f, c.a);
            const auto q = [a](float v) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, a, v) * 255.0f); };
            row[x].setARGB((juce::uint8)juce::roundToInt(a * 255.0f), q(c.r), q(c.g), q(c.b));
        }
    }, sub.h, RenderKit::renderThreadCount(threads));
    return out;
}

// --- Chalk outline ---------------------------------------------------------------------------------------

juce::Image chalk(const Subject& sub, float p, float amount, int threads)
{
    const auto chalkColour = colourOf(0);
    const float s = sub.s;
    const float line = (2.4f + 2.6f * amount) * s;
    const float trace = smooth(0.0f, 0.45f, p) * 1.04f;
    const float front = smooth(0.38f, 0.92f, p) * (sub.maxInside + line * 2.0f);
    const float fade = 1.0f - smooth(0.80f, 1.0f, p);
    const float band = 5.0f * s;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (src.a <= 0.0f) return C {};
        const float d = sub.insideAt(x, y);
        // The line: a rim inside the silhouette, drawn round from its top.
        const float u = sub.turnAt(x, y);
        const float drawn = u < trace ? 1.0f : 0.0f;
        const float grain = 0.62f + 0.38f * noise((float)x / (1.4f * s), (float)y / (1.4f * s)) * (0.7f + 0.3f * hash(x, y));
        const float rim = (1.0f - smooth(line * 0.55f, line, d)) * drawn * grain * fade;
        // Filled in from the line inward, chalk dust where it is filling.
        const float filled = 1.0f - smooth(front - 3.0f * s, front, d);
        const float dust = (1.0f - smooth(0.0f, band, std::abs(d - front))) * (1.0f - smooth(0.85f, 1.0f, p)) * 0.6f;
        C colour = src * filled;
        colour = mix(colour, solid(chalkColour.withMultipliedBrightness(0.98f), src.a * juce::jmax(filled, dust)), dust * grain);
        const C chalkLine = solid(chalkColour, juce::jlimit(0.0f, 1.0f, rim) * src.a);
        return over(chalkLine, colour);
    });
}

// --- Silkscreen pull ---------------------------------------------------------------------------------------

juce::Image silkscreen(const Subject& sub, float p, float amount, float direction, int threads)
{
    const float s = sub.s;
    const float cell = (5.0f + 7.0f * amount) * s;
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float paperIn = smooth(0.0f, 0.14f, p);
    const float photo = smooth(0.8f, 0.98f, p);
    struct Ink { float r, g, b, angle, ox, oy; };
    const auto ink = [](int slot, float angle, float ox, float oy)
    {
        const auto c = colourOf(slot);
        return Ink { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), angle, ox, oy };
    };
    const Ink inks[3] { ink(0, 0.0f, 0.5f, 0.9f), ink(1, 75.0f, 1.0f, -0.6f), ink(2, 15.0f, -0.8f, 0.5f) };
    const auto paper = colourOf(3);
    float pulled[3];
    for (int k = 0; k < 3; ++k) pulled[k] = smooth(0.12f + (float)k * 0.2f, 0.38f + (float)k * 0.2f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        float r = paper.getFloatRed(), g = paper.getFloatGreen(), b = paper.getFloatBlue(); // The paper.
        for (int k = 0; k < 3; ++k)
        {
            if (pulled[k] <= 0.0f) continue;
            // Behind the squeegee, out of register until it lands.
            const float t = sub.along((float)x, (float)y, ux, uy);
            const float behind = 1.0f - smooth(pulled[k] * 1.1f - 0.06f, pulled[k] * 1.1f - 0.02f, t);
            if (behind <= 0.0f) continue;
            const float off = (1.0f - pulled[k]) * 14.0f * s;
            const C under = sub.at(x - juce::roundToInt(inks[k].ox * off), y - juce::roundToInt(inks[k].oy * off));
            if (under.a <= 0.0f) continue;
            float sr, sg, sb;
            Subject::straight(under, sr, sg, sb);
            // As much of this ink as the picture takes in of what the ink takes in (yellow: its blue).
            const float ar = 1.0f - inks[k].r, ag = 1.0f - inks[k].g, ab = 1.0f - inks[k].b;
            const float absorbed = ((1.0f - sr) * ar + (1.0f - sg) * ag + (1.0f - sb) * ab) / juce::jmax(1.0e-3f, ar + ag + ab);
            const float coverage = std::pow(juce::jlimit(0.0f, 1.0f, absorbed), 0.9f);
            // A halftone dot of it, on its own screen angle.
            const float angle = juce::degreesToRadians(inks[k].angle);
            const float rx = (float)x * std::cos(angle) + (float)y * std::sin(angle);
            const float ry = -(float)x * std::sin(angle) + (float)y * std::cos(angle);
            const float fx = rx / cell - std::floor(rx / cell) - 0.5f, fy = ry / cell - std::floor(ry / cell) - 0.5f;
            const float distance = std::sqrt(fx * fx + fy * fy) * cell;
            const float radius = std::sqrt(coverage) * cell * 0.64f;
            const float dot = smooth(radius + 0.7f, radius - 0.7f, distance) * behind * under.a;
            r *= 1.0f - dot * (1.0f - inks[k].r);
            g *= 1.0f - dot * (1.0f - inks[k].g);
            b *= 1.0f - dot * (1.0f - inks[k].b);
        }
        const C print = solid(r, g, b, src.a * paperIn);
        return mix(print, src, photo);
    });
}

// --- Rotoscope sketch ----------------------------------------------------------------------------------------

juce::Image rotoscope(const Subject& sub, float p, float amount, double time, int threads)
{
    const auto pencil = colourOf(0), sketchPaper = colourOf(1);
    const float s = sub.s;
    const int step = (int)std::floor(time * 12.0); // On twos.
    const float boil = (0.6f + 2.4f * amount) * s * (1.0f - smooth(0.8f, 1.0f, p));
    const float sketched = smooth(0.0f, 0.35f, p) * 1.15f;
    const float hatched = smooth(0.3f, 0.78f, p);
    const float photo = smooth(0.75f, 0.97f, p);
    const float lines = 1.0f - smooth(0.78f, 1.0f, p);
    const float paperIn = smooth(0.0f, 0.2f, p);
    const float hatchStep = 4.0f * s;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        // The edges, where the line boils to this time.
        const float jx = (noise((float)x / (30.0f * s), (float)y / (30.0f * s) + (float)step * 7.1f) - 0.5f) * 2.0f * boil;
        const float jy = (noise((float)x / (30.0f * s) + 13.0f, (float)y / (30.0f * s) + (float)step * 3.7f) - 0.5f) * 2.0f * boil;
        const int bx = x + juce::roundToInt(jx), by = y + juce::roundToInt(jy);
        const int o = juce::jmax(1, juce::roundToInt(s));
        const auto v = [&](int dx, int dy) { const C c = sub.at(bx + dx * o, by + dy * o); return Subject::luma(c) * c.a + (1.0f - c.a) * 0.97f; };
        const float gx = v(1, -1) + 2 * v(1, 0) + v(1, 1) - v(-1, -1) - 2 * v(-1, 0) - v(-1, 1);
        const float gy = v(-1, 1) + 2 * v(0, 1) + v(1, 1) - v(-1, -1) - 2 * v(0, -1) - v(1, -1);
        const float edge = juce::jlimit(0.0f, 1.0f, (std::abs(gx) + std::abs(gy)) * 1.6f - 0.18f);
        const float stroke = noise((float)x / (14.0f * s) + 3.0f, (float)y / (14.0f * s)) < sketched ? 1.0f : 0.0f;
        const float near = juce::jmax(src.a, sub.alphaAt(bx, by));
        const float graphite = edge * stroke * lines * 0.9f * near;
        // Hatched with colour, flat (posterised), then the picture.
        float r, g, b;
        Subject::straight(src, r, g, b);
        const auto poster = [](float c) { return std::round(c * 4.0f) / 4.0f; };
        const float diagonal = 0.5f + 0.5f * std::sin(((float)(x + y) / hatchStep) * pi + jx * 0.3f);
        const float cross = 0.5f + 0.5f * std::sin(((float)(x - y) / hatchStep) * pi + jy * 0.3f);
        const float hatch = juce::jmax(smooth(1.0f - hatched * 1.1f, 1.05f - hatched * 1.1f, 1.0f - diagonal),
                                       smooth(0.5f, 1.0f, hatched) * smooth(1.0f - hatched, 1.05f - hatched, 1.0f - cross));
        float pr = sketchPaper.getFloatRed(), pg = sketchPaper.getFloatGreen(), pb = sketchPaper.getFloatBlue();
        pr += (poster(r) - pr) * hatch; pg += (poster(g) - pg) * hatch; pb += (poster(b) - pb) * hatch;
        C drawing = solid(pr, pg, pb, src.a * paperIn);
        drawing = mix(drawing, src, photo);
        return over(solid(pencil, juce::jlimit(0.0f, 1.0f, graphite)), drawing);
    });
}

// --- Smoke conjuring ---------------------------------------------------------------------------------------

juce::Image smoke(const Subject& sub, float p, float amount, double time, int threads)
{
    const float s = sub.s;
    const float threshold = 1.35f - 1.75f * smooth(0.05f, 0.9f, p);
    const float wisps = smooth(0.0f, 0.2f, p) * (1.0f - smooth(0.68f, 1.0f, p));
    const float settle = smooth(0.92f, 1.0f, p);
    const float reach = (40.0f + 60.0f * amount) * s;
    float greyR = sub.meanR * 0.3f + 0.55f, greyG = sub.meanG * 0.3f + 0.55f, greyB = sub.meanB * 0.3f + 0.58f;
    if (const auto chosen = colourOf(0); chosen.getAlpha() > 0) // (Else from the subject's colours.)
    {
        greyR = chosen.getFloatRed();
        greyG = chosen.getFloatGreen();
        greyB = chosen.getFloatBlue();
    }
    const float top = (float)sub.bounds.getY(), tall = juce::jmax(1.0f, (float)sub.bounds.getHeight());
    const float t = (float)time;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float u = (float)x / (90.0f * s), v = (float)y / (90.0f * s);
        const float wx = fbm(u * 1.7f + t * 0.15f, v * 1.7f + 4.0f), wy = fbm(u * 1.7f + 9.0f, v * 1.7f + t * 0.2f);
        const float n = fbm(u + 1.3f * wx, v + t * 0.35f + 1.3f * wy); // Curling, rising.
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        // From its feet and its core outward.
        const float feet = 0.35f * juce::jlimit(0.0f, 1.0f, ((float)y - top) / tall);
        const float core = src.a > 0.0f ? 0.3f * juce::jmin(1.0f, d / (sub.maxInside * 0.5f)) : 0.0f;
        const float formed = src.a > 0.0f ? smooth(threshold, threshold + 0.12f, n + feet + core) : 0.0f;
        C colour = src * formed;
        const float density = smooth(0.42f, 0.85f, n) * std::exp(-od / reach) * wisps * (src.a > 0.0f ? 1.0f - formed : 0.7f);
        colour = over(colour, solid(greyR, greyG, greyB, juce::jlimit(0.0f, 0.85f, density)));
        return mix(colour, src, settle);
    });
}

// --- Pixel-sort drip ----------------------------------------------------------------------------------------

juce::Image pixelSort(const Subject& sub, float p, float amount, int threads)
{
    const float s = sub.s;
    const float sorting = smooth(0.35f, 0.95f, p);
    auto out = blank(sub.w, sub.h);
    juce::Image::BitmapData data(out, juce::Image::BitmapData::writeOnly);
    const int top = sub.bounds.getY(), bottom = sub.bounds.getBottom();
    // A column at a time (on the render threads).
    RenderKit::runRowsParallel([&](int column)
    {
        const int x = sub.bounds.getX() + column;
        int first = -1, last = -1;
        for (int y = top; y < bottom; ++y)
            if (sub.pixels[(size_t)y * (size_t)sub.w + (size_t)x].getAlpha() > 0)
            {
                if (first < 0) first = y;
                last = y;
            }
        if (first < 0) return;
        const int span = last - first + 1;
        const float delay = 0.35f * noise((float)x / (40.0f * s), 0.5f);
        const float arrived = smooth(delay, delay + 0.5f, p);
        const float trail = 0.3f * (float)span * amount * (1.0f - sorting);
        const int front = first + (int)std::floor(arrived * ((float)span + trail));
        const int chunk = juce::jmax(1, juce::roundToInt((1.0f - sorting) * (float)span * 0.5f * amount) + 1 - (sorting >= 1.0f ? 1 : 0));
        std::vector<juce::PixelARGB> run;
        const auto brightness = [](const juce::PixelARGB& c) { return (int)c.getRed() * 3 + (int)c.getGreen() * 6 + (int)c.getBlue(); };
        for (int y0 = first; y0 <= last; y0 += chunk)
        {
            const int y1 = juce::jmin(last, y0 + chunk - 1);
            run.clear();
            for (int y = y0; y <= y1; ++y) run.push_back(sub.pixels[(size_t)y * (size_t)sub.w + (size_t)x]);
            if (chunk > 1) std::stable_sort(run.begin(), run.end(), [&](const juce::PixelARGB& a, const juce::PixelARGB& b) { return brightness(a) < brightness(b); });
            for (int y = y0; y <= y1; ++y)
            {
                if (y > front) break;
                auto pixel = run[(size_t)(y - y0)];
                // The drip's leading edge thins out.
                const float edge = trail > 1.0f ? smooth(0.0f, juce::jmax(1.0f, 8.0f * s), (float)(front - y)) : 1.0f;
                if (edge < 1.0f) pixel.multiplyAlpha(edge);
                reinterpret_cast<juce::PixelARGB*>(data.getPixelPointer(x, y))->set(pixel);
            }
        }
    }, sub.bounds.getWidth(), RenderKit::renderThreadCount(threads));
    return out;
}

// --- Neon ignition ----------------------------------------------------------------------------------------

juce::Image neon(const Subject& sub, float p, float amount, int threads)
{
    const float s = sub.s;
    const auto chosenTube = colourOf(0);
    const auto tube = chosenTube.getAlpha() > 0 ? chosenTube : juce::Colour::fromHSV(sub.hue, 0.75f, 1.0f, 1.0f);
    const float nr = tube.getFloatRed(), ng = tube.getFloatGreen(), nb = tube.getFloatBlue();
    const float width = (2.0f + 2.5f * amount) * s;
    constexpr int sections = 7;
    float lit[sections];
    for (int k = 0; k < sections; ++k)
    {
        // Each section buzzes on in its own time, stuttering first.
        const float ignite = 0.05f + 0.25f * hash(k, 3);
        const float since = p - ignite;
        const bool on = since > 0.0f && (since > 0.12f || hash(k, (int)std::floor(p * 90.0f)) > 0.45f);
        lit[k] = (on ? 1.0f : 0.05f) * (1.0f - smooth(0.85f, 1.0f, p));
    }
    const float front = smooth(0.4f, 0.88f, p) * (sub.maxInside + 10.0f * s);
    const float photo = smooth(0.84f, 1.0f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        const float level = lit[juce::jlimit(0, sections - 1, (int)(sub.turnAt(x, y) * (float)sections))];
        // The lightbox, lit from the tube inward.
        float r, g, b;
        Subject::straight(src, r, g, b);
        const float box = src.a > 0.0f ? 1.0f - smooth(front - 8.0f * s, front, d) : 0.0f;
        const C backlit = solid(juce::jmin(1.0f, r * 1.25f + nr * 0.15f), juce::jmin(1.0f, g * 1.25f + ng * 0.15f),
                                juce::jmin(1.0f, b * 1.25f + nb * 0.15f), src.a);
        C colour = mix(backlit, src, photo) * box;
        // The tube at its rim, and its glow around.
        const float rim = src.a > 0.0f ? 1.0f - smooth(width * 0.5f, width, d) : 1.0f - smooth(0.0f, width * 0.35f, od);
        const float glow = src.a > 0.0f ? std::exp(-d / (10.0f * s)) * 0.35f : std::exp(-od / (14.0f * s)) * 0.6f;
        const float core = juce::jlimit(0.0f, 1.0f, rim * level);
        const float halo = juce::jlimit(0.0f, 1.0f, glow * level);
        colour = over(solid(nr + (1.0f - nr) * 0.55f, ng + (1.0f - ng) * 0.55f, nb + (1.0f - nb) * 0.55f, core * juce::jmax(src.a, 1.0f - smooth(0.0f, width * 0.35f, od))), colour);
        colour = colour + solid(nr, ng, nb, halo) * (1.0f - colour.a * 0.5f);
        colour.r = juce::jmin(colour.r, 1.0f); colour.g = juce::jmin(colour.g, 1.0f); colour.b = juce::jmin(colour.b, 1.0f);
        colour.a = juce::jlimit(0.0f, 1.0f, juce::jmax(colour.a, juce::jmax(colour.r, juce::jmax(colour.g, colour.b))));
        return colour;
    });
}

// --- Stained glass dawn ----------------------------------------------------------------------------------------

juce::Image stainedGlass(const Subject& sub, float p, float amount, float direction, double time, int threads)
{
    const auto leadColour = colourOf(0);
    const float s = sub.s;
    const float cellSize = juce::jmax(6.0f, (float)sub.h / (9.0f + 12.0f * amount));
    const auto area = sub.bounds.expanded(juce::roundToInt(cellSize));
    const int columns = juce::jmax(1, (int)std::ceil((float)area.getWidth() / cellSize));
    const int rows = juce::jmax(1, (int)std::ceil((float)area.getHeight() / cellSize));
    const auto seedOf = [&](int i, int j)
    {
        return juce::Point<float>((float)area.getX() + ((float)i + 0.1f + 0.8f * hash(i * 5 + 1, j * 29 + 3)) * cellSize,
                                  (float)area.getY() + ((float)j + 0.1f + 0.8f * hash(i * 23 + 7, j * 3 + 1)) * cellSize);
    };
    const auto nearest = [&](float x, float y, int& chosen, float& firstDistance, float& secondDistance)
    {
        const int ci = juce::jlimit(0, columns - 1, (int)((x - (float)area.getX()) / cellSize));
        const int cj = juce::jlimit(0, rows - 1, (int)((y - (float)area.getY()) / cellSize));
        firstDistance = secondDistance = 1.0e30f;
        chosen = 0;
        for (int j = juce::jmax(0, cj - 1); j <= juce::jmin(rows - 1, cj + 1); ++j)
            for (int i = juce::jmax(0, ci - 1); i <= juce::jmin(columns - 1, ci + 1); ++i)
            {
                const auto seed = seedOf(i, j);
                const float d = std::hypot(seed.x - x, seed.y - y);
                if (d < firstDistance) { secondDistance = firstDistance; firstDistance = d; chosen = j * columns + i; }
                else if (d < secondDistance) secondDistance = d;
            }
    };
    // Each pane's colour: the mean of the subject under it.
    std::vector<float> sums((size_t)columns * (size_t)rows * 4, 0.0f);
    for (int y = sub.bounds.getY(); y < sub.bounds.getBottom(); y += 2)
        for (int x = sub.bounds.getX(); x < sub.bounds.getRight(); x += 2)
        {
            const C c = sub.at(x, y);
            if (c.a <= 0.0f) continue;
            int k;
            float d1, d2;
            nearest((float)x, (float)y, k, d1, d2);
            sums[(size_t)k * 4] += c.r; sums[(size_t)k * 4 + 1] += c.g; sums[(size_t)k * 4 + 2] += c.b; sums[(size_t)k * 4 + 3] += c.a;
        }
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float lead = 2.2f * s;
    const float leadIn = smooth(0.0f, 0.16f, p);
    const float leadOut = 1.0f - smooth(0.85f, 1.0f, p);
    const float photo = smooth(0.66f, 0.92f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (src.a <= 0.0f) return C {};
        int k;
        float d1, d2;
        nearest((float)x, (float)y, k, d1, d2);
        const float weight = juce::jmax(1.0e-4f, sums[(size_t)k * 4 + 3]);
        float r = juce::jmin(1.0f, sums[(size_t)k * 4] / weight), g = juce::jmin(1.0f, sums[(size_t)k * 4 + 1] / weight),
              b = juce::jmin(1.0f, sums[(size_t)k * 4 + 2] / weight);
        // Richer, as glass is.
        const float grey = (r + g + b) / 3.0f;
        r = juce::jlimit(0.0f, 1.0f, grey + (r - grey) * 1.5f);
        g = juce::jlimit(0.0f, 1.0f, grey + (g - grey) * 1.5f);
        b = juce::jlimit(0.0f, 1.0f, grey + (b - grey) * 1.5f);
        // Lit pane by pane as the light passes, the way it comes; rays in the glass.
        const auto seed = seedOf(k % columns, k / columns);
        const float start = 0.15f + 0.45f * sub.along(seed.x, seed.y, ux, uy);
        const float lit = smooth(start, start + 0.12f, p);
        const float ray = 0.5f + 0.5f * std::sin(((float)x * -uy + (float)y * ux) / (9.0f * s) + (float)time * 0.8f);
        const float light = 0.22f + (1.0f + 0.35f * ray - 0.22f) * lit;
        float sr, sg, sb;
        Subject::straight(src, sr, sg, sb);
        const float cr = juce::jmin(1.0f, r * light) + (sr - juce::jmin(1.0f, r * light)) * photo;
        const float cg = juce::jmin(1.0f, g * light) + (sg - juce::jmin(1.0f, g * light)) * photo;
        const float cb = juce::jmin(1.0f, b * light) + (sb - juce::jmin(1.0f, b * light)) * photo;
        const C glass = solid(cr, cg, cb, src.a * leadIn);
        // The lead between the panes and around its edge.
        const float came = juce::jmax(1.0f - smooth(lead * 0.5f, lead, d2 - d1), 1.0f - smooth(lead * 0.6f, lead * 1.2f, sub.insideAt(x, y)));
        const C leadLine = solid(leadColour, came * src.a * leadIn * leadOut);
        return mix(over(leadLine, glass), src, smooth(0.97f, 1.0f, p));
    });
}

// --- Chronophotograph ---------------------------------------------------------------------------------------

juce::Image chrono(const Subject& sub, const juce::Image& subject, float p, float amount, float direction, double time, int threads)
{
    // The sepia print of it (its tone), grained.
    const auto toneColour = colourOf(0);
    const float tone[3] { toneColour.getFloatRed(), toneColour.getFloatGreen(), toneColour.getFloatBlue() };
    const int grainStep = (int)std::floor(time * 24.0);
    const auto sepia = perPixel(sub, threads, [&](int x, int y)
    {
        const C c = sub.at(x, y);
        if (c.a <= 0.0f) return C {};
        const float l = Subject::luma(c) * (0.92f + 0.16f * hash(x + grainStep * 131, y));
        return solid(juce::jmin(1.0f, (l * 1.07f + 0.05f) * tone[0]), juce::jmin(1.0f, (l * 1.07f + 0.03f) * tone[1]),
                     juce::jmin(1.0f, l * 1.07f * tone[2]), c.a);
    });
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float travel = (0.55f + 0.35f * amount) * (float)sub.w;
    const auto eased = [](float q) { return 1.0f - (1.0f - q) * (1.0f - q) * (1.0f - q); };
    const float moving = smooth(0.0f, 0.82f, p);
    const auto offsetAt = [&](float q) { const float back = (1.0f - eased(q)) * travel; return juce::Point<int>(juce::roundToInt(-ux * back), juce::roundToInt(-uy * back)); };
    const float collapse = 1.0f - smooth(0.7f, 1.0f, p);
    auto result = blank(sub.w, sub.h);
    juce::Graphics g(result);
    // The exposures the strobe caught on the way.
    constexpr int ticks = 9;
    for (int k = 0; k < ticks; ++k)
    {
        const float q = (float)k / (float)ticks;
        if (q >= moving) break;
        const auto at = offsetAt(q);
        g.setOpacity(0.42f * (0.35f + 0.65f * (float)k / (float)ticks) * collapse);
        g.drawImageAt(sepia, at.x, at.y);
    }
    const auto at = offsetAt(moving);
    const float colour = smooth(0.6f, 0.95f, p);
    const float shown = smooth(0.0f, 0.1f, p); // (The first exposure comes up out of the dark.)
    g.setOpacity((1.0f - colour) * shown);
    g.drawImageAt(sepia, at.x, at.y);
    g.setOpacity(colour);
    g.drawImageAt(subject, at.x, at.y);
    g.setOpacity(1.0f);
    return result;
}
// --- Hologram projection --------------------------------------------------------------------------------------

juce::Image hologram(const Subject& sub, float p, float amount, double time, int threads)
{
    // Its beam's colour, and the scanlines tinted from the cyan they were made in towards it.
    const auto beamColour = colourOf(0);
    const float tint[3] { beamColour.getFloatRed() / 0.4f, beamColour.getFloatGreen() / 0.9f, beamColour.getFloatBlue() / 1.0f };
    // Projected up from an emitter at its feet: a cone of light, the picture
    // scanned in from the bottom as cyan scanlines with a bright scan front,
    // flickering, rows glitching sideways, then solid.
    const float s = sub.s;
    const float scan = smooth(0.08f, 0.6f, p);
    const float frontY = (float)sub.bounds.getBottom() - scan * ((float)sub.bounds.getHeight() + 4.0f * s);
    const float solidity = smooth(0.6f, 0.95f, p);
    const float cone = smooth(0.0f, 0.12f, p) * (1.0f - smooth(0.55f, 0.9f, p));
    const int step = (int)std::floor(time * 30.0);
    const float flicker = 0.82f + 0.18f * hash(step, 41);
    const float glitch = (0.3f + amount) * 10.0f * s * (1.0f - solidity);
    const float emitterX = sub.cx, emitterY = (float)sub.bounds.getBottom() + 6.0f * s;
    const float halfTop = (float)sub.bounds.getWidth() * 0.6f;
    const float band = juce::jmax(2.0f, 14.0f * s);
    return perPixel(sub, threads, [&](int x, int y)
    {
        // A band of rows may jump sideways for a frame.
        const int row = (int)((float)y / band);
        const float jump = hash(row, step) > 0.86f ? (hash(row * 7, step) - 0.5f) * 2.0f * glitch : 0.0f;
        const int sx = x + juce::roundToInt(jump);
        const C src = sub.at(sx, y);
        C colour;
        if ((float)y >= frontY && src.a > 0.0f)
        {
            const float l = Subject::luma(src);
            const float lines = 0.55f + 0.45f * (float)((int)((float)y / (3.0f * s)) % 2);
            const C red = sub.at(sx + juce::roundToInt(2.0f * s), y); // The red gun out of step.
            const C holo = solid(juce::jmin(1.0f, (0.2f + 0.35f * Subject::luma(red)) * tint[0]), juce::jmin(1.0f, (0.45f + 0.6f * l) * tint[1]),
                                 juce::jmin(1.0f, (0.6f + 0.5f * l) * tint[2]), src.a * 0.78f * lines * flicker);
            colour = mix(holo, src, solidity);
            // The scan front, bright.
            const float atFront = 1.0f - smooth(0.0f, 3.0f * s, (float)y - frontY);
            colour = over(solid(juce::jmin(1.0f, 0.75f * tint[0]), juce::jmin(1.0f, tint[1]), juce::jmin(1.0f, tint[2]), atFront * src.a * (1.0f - solidity)), colour);
        }
        // The cone of light up from the emitter.
        if (cone > 0.0f && (float)y < emitterY && (float)y > (float)sub.bounds.getY())
        {
            const float rise = (emitterY - (float)y) / juce::jmax(1.0f, emitterY - (float)sub.bounds.getY());
            const float half = halfTop * rise + 2.0f * s;
            const float across = std::abs((float)x - emitterX) / half;
            const float beam = (1.0f - smooth(0.7f, 1.0f, across)) * 0.16f * cone * (1.0f - 0.5f * rise);
            colour = over(colour, solid(beamColour, beam * (1.0f - colour.a)));
        }
        return colour;
    });
}

// --- Rorschach blot -------------------------------------------------------------------------------------------

juce::Image rorschach(const Subject& sub, float p, float amount, int threads)
{
    const auto inkColour = colourOf(0);
    // An ink blot pressed in half: it spreads from the subject's middle line,
    // mirrored, pooling dark at its edges; then it resolves into the subject,
    // the mirrored half of the ink drawing back off it.
    const float s = sub.s;
    const float spread = smooth(0.0f, 0.5f, p);
    const float resolve = smooth(0.42f, 0.9f, p);
    const float half = juce::jmax(1.0f, (float)sub.bounds.getWidth() * 0.5f);
    const float front = resolve * (sub.maxInside + 6.0f * s);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float mx = std::abs((float)x - sub.cx);
        const int mirror = juce::roundToInt(2.0f * sub.cx - (float)x);
        const float either = juce::jmax(src.a, sub.alphaAt(mirror, y));
        const float n = fbm(mx / (38.0f * s), (float)y / (38.0f * s));
        const float shape = 0.55f * n + 0.65f * either - 0.45f * (mx / half) * (0.6f + 0.4f * amount);
        const float threshold = 1.0f - 0.75f * spread + 0.6f * resolve * (1.0f - src.a);
        const float ink = smooth(threshold, threshold + 0.06f, shape);
        const float pooled = 1.0f - 0.55f * (1.0f - smooth(threshold + 0.06f, threshold + 0.22f, shape));
        const C blot = solid(inkColour.getFloatRed() * (0.78f * pooled + 0.22f), inkColour.getFloatGreen() * (0.78f * pooled + 0.22f), inkColour.getFloatBlue() * (0.78f * pooled + 0.22f), ink * 0.95f);
        // Resolving: the subject comes through the ink from its edge inward.
        const float through = src.a > 0.0f ? (1.0f - smooth(front - 6.0f * s, front, sub.insideAt(x, y))) : 0.0f;
        return mix(blot, src, through);
    });
}

// --- Terminal type-in ------------------------------------------------------------------------------------------

juce::Image terminal(const Subject& sub, float p, float amount, double time, int threads)
{
    const auto phosphor = colourOf(0);
    // Typed in as green phosphor characters, row after row, a block cursor
    // where it is typing, darker to lighter characters for its shades; then
    // each character gives way to the picture.
    const float s = sub.s;
    const float cw = juce::jmax(2.0f, (5.0f + 5.0f * amount) * s), chh = cw * 1.7f;
    // A 5 by 7 font of the ramp " .:-=+*#%@" (rows top down, bits left to right).
    static const int glyphs[10][7] {
        { 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 4 }, { 0, 0, 4, 0, 0, 4, 0 }, { 0, 0, 0, 14, 0, 0, 0 },
        { 0, 0, 31, 0, 31, 0, 0 }, { 0, 4, 4, 31, 4, 4, 0 }, { 0, 21, 14, 31, 14, 21, 0 }, { 0, 10, 31, 10, 31, 10, 0 },
        { 0, 25, 26, 4, 11, 19, 0 }, { 14, 17, 23, 21, 23, 16, 14 } };
    const int x0 = sub.bounds.getX(), y0 = sub.bounds.getY();
    const int columns = juce::jmax(1, (int)std::ceil((float)sub.bounds.getWidth() / cw));
    const int rows = juce::jmax(1, (int)std::ceil((float)sub.bounds.getHeight() / chh));
    const float typed = smooth(0.0f, 0.55f, p) * (float)(columns * rows);
    const float give = smooth(0.55f, 0.95f, p);
    const bool cursorOn = std::fmod(time * 2.0, 1.0) < 0.6;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const int i = (int)(((float)x - (float)x0) / cw), j = (int)(((float)y - (float)y0) / chh);
        if (i < 0 || j < 0 || i >= columns || j >= rows) return C {};
        const int order = j * columns + i;
        // The cell's shade (at its middle).
        const int mx = juce::roundToInt((float)x0 + ((float)i + 0.5f) * cw), my = juce::roundToInt((float)y0 + ((float)j + 0.5f) * chh);
        const C middle = sub.at(mx, my);
        if ((float)order >= typed)
        {
            const bool cursor = (int)typed == order && cursorOn && give <= 0.0f;
            return cursor ? solid(phosphor, 0.9f) : C {};
        }
        if (give > 0.0f && hash(i, j * 13 + 5) < give * 1.08f) return src;
        if (middle.a < 0.3f) return C {};
        const int shade = juce::jlimit(1, 9, (int)(Subject::luma(middle) * 9.0f + 1.0f));
        const int gx = juce::jlimit(0, 4, (int)(((float)x - (float)x0 - (float)i * cw) / cw * 6.0f) - 0);
        const int gy = juce::jlimit(0, 6, (int)(((float)y - (float)y0 - (float)j * chh) / chh * 8.0f) - 0);
        const bool lit = ((glyphs[shade][gy] >> (4 - gx)) & 1) != 0;
        const float scanline = 0.85f + 0.15f * (float)(y % 2);
        return lit ? solid(phosphor.getFloatRed() * scanline, phosphor.getFloatGreen() * scanline, phosphor.getFloatBlue() * scanline, middle.a)
                   : solid(phosphor.getFloatRed() * 0.06f, phosphor.getFloatGreen() * 0.06f, phosphor.getFloatBlue() * 0.06f, middle.a * 0.55f);
    });
}

// --- Film burn ---------------------------------------------------------------------------------------------------

juce::Image filmBurn(const Subject& sub, float p, float amount, double time, int threads)
{
    const auto edgeColour = colourOf(0);
    // A hole burns open in the celluloid from deep inside the subject, its
    // edge glowing white, orange, then charred; the subject shows through
    // the hole, warm and flickering, until the frame steadies.
    const float s = sub.s;
    float best = -1.0f, bx = sub.cx, by = sub.cy;
    for (int j = 0; j < sub.sh; ++j)
        for (int i = 0; i < sub.sw; ++i)
            if (const float d = sub.inside[(size_t)j * (size_t)sub.sw + (size_t)i]; d > best)
            {
                best = d;
                bx = ((float)i + 0.5f) * (float)sub.f;
                by = ((float)j + 0.5f) * (float)sub.f;
            }
    const float far = std::hypot(juce::jmax(bx - (float)sub.bounds.getX(), (float)sub.bounds.getRight() - bx),
                                 juce::jmax(by - (float)sub.bounds.getY(), (float)sub.bounds.getBottom() - by)) * 1.15f;
    const float radius = smooth(0.03f, 0.88f, p) * far;
    const float rim = (6.0f + 10.0f * amount) * s;
    const float warmth = 1.0f - smooth(0.7f, 1.0f, p);
    const float flicker = 1.0f + 0.08f * (hash((int)std::floor(time * 24.0), 17) - 0.5f) * warmth;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float near = src.a > 0.0f ? 1.0f : 1.0f - smooth(0.0f, rim, sub.outsideAt(x, y));
        if (near <= 0.0f) return C {};
        const float d = std::hypot((float)x - bx, (float)y - by) + (fbm((float)x / (30.0f * s), (float)y / (30.0f * s)) - 0.5f) * radius * 0.5f;
        const float hole = 1.0f - smooth(radius - 2.0f * s, radius, d);
        float r, g, b;
        Subject::straight(src, r, g, b);
        C colour = solid(juce::jmin(1.0f, (r * 1.08f + 0.05f * warmth) * flicker), juce::jmin(1.0f, (g + 0.02f * warmth) * flicker),
                         juce::jmin(1.0f, b * (1.0f - 0.12f * warmth) * flicker), src.a) * hole;
        // The burning edge just outside the hole: white, orange, then char.
        const float into = d - radius;
        if (into > -2.0f * s && into < rim * 1.6f && warmth > 0.0f)
        {
            const float t = juce::jlimit(0.0f, 1.0f, into / (rim * 1.6f));
            const float er = edgeColour.getFloatRed(), eg = edgeColour.getFloatGreen() - 0.6f * t, eb = edgeColour.getFloatBlue() - 0.68f * t;
            const float charred = smooth(0.5f, 1.0f, t);
            const float level = (1.0f - smooth(0.85f, 1.0f, t)) * warmth * near;
            colour = over(solid(er * (1.0f - charred) + 0.15f * charred, eg * (1.0f - charred) + 0.07f * charred,
                                juce::jmax(0.0f, eb) * (1.0f - charred) + 0.02f * charred, level), colour);
        }
        return colour;
    });
}

// --- Polaroid develop ---------------------------------------------------------------------------------------------

juce::Image polaroid(const Subject& sub, float p, float amount, int threads)
{
    const auto cardColour = colourOf(0);
    // It is on an instant photo: the white card comes up, the picture in it
    // develops from a murky olive through a cold ghost to warm colour, the
    // chemicals spreading unevenly; then the card goes, leaving it.
    const float s = sub.s;
    const auto window = sub.bounds.toFloat().expanded((float)sub.bounds.getHeight() * 0.06f);
    const auto card = window.withTrimmedTop(-(float)sub.bounds.getHeight() * 0.05f).withTrimmedLeft(-(float)sub.bounds.getHeight() * 0.05f)
                          .withTrimmedRight(-(float)sub.bounds.getHeight() * 0.05f).withTrimmedBottom(-(float)sub.bounds.getHeight() * 0.2f);
    const float cardIn = smooth(0.0f, 0.12f, p), cardOut = 1.0f - smooth(0.8f, 1.0f, p);
    const float developing = smooth(0.1f, 0.85f, p);
    const float uneven = 0.15f + 0.25f * amount;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const juce::Point<float> at((float)x + 0.5f, (float)y + 0.5f);
        const bool onCard = card.contains(at), inWindow = window.contains(at);
        if (!onCard && src.a <= 0.0f) return C {};
        // How far this part has developed (the chemicals spread unevenly).
        const float dev = smooth(-uneven, uneven, developing * (1.0f + 2.0f * uneven) - uneven - (fbm((float)x / (60.0f * s), (float)y / (60.0f * s)) - 0.5f) * 2.0f * uneven);
        float r, g, b;
        Subject::straight(src, r, g, b);
        const float l = 0.299f * r + 0.587f * g + 0.114f * b;
        const float ghost = smooth(0.0f, 0.5f, dev), warm = smooth(0.4f, 1.0f, dev);
        float pr = 0.13f + (l * 0.62f - 0.13f) * ghost, pg = 0.14f + (l * 0.75f - 0.14f) * ghost, pb = 0.1f + (l * 0.82f - 0.1f) * ghost;
        pr += (juce::jmin(1.0f, r * 1.06f) - pr) * warm; pg += (g - pg) * warm; pb += (b * 0.96f - pb) * warm;
        // The subject developing, only as much as its mask covers (its edge
        // stays the mask's), over the photo's own background: undeveloped
        // emulsion in the window, murky while it develops, gone with the card.
        const C developed = solid(pr, pg, pb, src.a * cardIn);
        const float emulsion = inWindow ? (1.0f - dev) * cardOut * cardIn : 0.0f;
        C colour = over(developed, solid(0.13f, 0.14f, 0.1f, emulsion));
        if (src.a > 0.0f) colour = mix(colour, over(src, solid(0.13f, 0.14f, 0.1f, emulsion)), smooth(0.9f, 1.0f, p));
        if (onCard && !inWindow) colour = over(colour, solid(cardColour, cardIn * cardOut));
        return colour;
    });
}

// --- Cross-stitch --------------------------------------------------------------------------------------------------

juce::Image crossStitch(const Subject& sub, float p, float amount, int threads)
{
    const auto cloth = colourOf(0);
    // Embroidered on aida cloth: the cloth of its shape, then its colours as
    // cross-stitches, row by row up from its feet (each X's two legs one
    // after the other, a few stitches ahead here and there); then the
    // stitches settle into the picture.
    const float s = sub.s;
    const float cell = juce::jmax(3.0f, (5.0f + 7.0f * amount) * s);
    const int x0 = sub.bounds.getX(), y0 = sub.bounds.getY();
    const int rows = juce::jmax(1, (int)std::ceil((float)sub.bounds.getHeight() / cell));
    const float clothIn = smooth(0.0f, 0.1f, p), settle = smooth(0.74f, 0.97f, p);
    const float stitching = smooth(0.06f, 0.72f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (src.a <= 0.0f) return C {};
        const int i = (int)(((float)x - (float)x0) / cell), j = (int)(((float)y - (float)y0) / cell);
        const float fx = ((float)x - (float)x0) / cell - (float)i, fy = ((float)y - (float)y0) / cell - (float)j;
        // The cloth: cream, with its holes at the cells' corners.
        const float hole = std::hypot(fx - std::round(fx), fy - std::round(fy));
        const float weave = 0.93f - 0.25f * (1.0f - smooth(0.06f, 0.16f, hole));
        C colour = solid(weave * cloth.getFloatRed(), weave * cloth.getFloatGreen(), weave * cloth.getFloatBlue(), src.a * clothIn);
        // The cell's thread: its colour at the middle, a few shades only.
        const C middle = sub.at(juce::roundToInt((float)x0 + ((float)i + 0.5f) * cell), juce::roundToInt((float)y0 + ((float)j + 0.5f) * cell));
        if (middle.a > 0.35f)
        {
            float r, g, b;
            Subject::straight(middle, r, g, b);
            const auto shade = [](float c) { return std::round(c * 5.0f) / 5.0f; };
            const float order = (float)(rows - 1 - j) / (float)rows + 0.04f * hash(i, j) - 0.02f;
            const float first = smooth(order, order + 0.02f, stitching * 1.04f);
            const float second = smooth(order + 0.015f, order + 0.035f, stitching * 1.04f);
            const float width = 0.17f;
            const float legA = std::abs(fx - fy) / 1.41421f, legB = std::abs(fx + fy - 1.0f) / 1.41421f;
            const float a1 = (1.0f - smooth(width * 0.6f, width, legA)) * first, a2 = (1.0f - smooth(width * 0.6f, width, legB)) * second;
            const float threadOn = juce::jmax(a1, a2);
            if (threadOn > 0.0f)
            {
                // Thread shading: lighter along a leg's middle.
                const float sheen = 0.8f + 0.3f * (1.0f - (a2 >= a1 ? legB : legA) / width);
                colour = mix(colour, solid(juce::jmin(1.0f, shade(r) * sheen), juce::jmin(1.0f, shade(g) * sheen), juce::jmin(1.0f, shade(b) * sheen),
                                           src.a * juce::jmax(clothIn, threadOn)), threadOn);
            }
        }
        return mix(colour, src, settle);
    });
}

}

bool handles(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::chalk: case TransitionKind::silkscreen: case TransitionKind::rotoscope: case TransitionKind::smoke:
        case TransitionKind::pixelSort: case TransitionKind::neon: case TransitionKind::stainedGlass: case TransitionKind::chrono:
        case TransitionKind::hologram: case TransitionKind::rorschach: case TransitionKind::terminal:
        case TransitionKind::filmBurn: case TransitionKind::polaroid: case TransitionKind::crossStitch:
            return true;
        default:
            return false;
    }
}

bool drawsPastMask(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::chrono: case TransitionKind::polaroid: case TransitionKind::smoke: case TransitionKind::neon:
        case TransitionKind::hologram: case TransitionKind::filmBurn: case TransitionKind::rorschach:
            return true;
        default:
            return false;
    }
}

juce::Image render(TransitionKind kind, const juce::Image& subject, float progress, float amount, float direction, double time, int threads,
                   const TimingNames::TransitionPalette& colours)
{
    // (Read by colourOf on this thread; the per-pixel work runs elsewhere, so the colours are read before it.)
    struct Using
    {
        Using(const TimingNames::TransitionPalette& c, TransitionKind k) { palette = &c; paletteKind = k; }
        ~Using() { palette = nullptr; }
    } using_(colours, kind);
    const int w = subject.getWidth(), h = subject.getHeight();
    if (!subject.isValid() || progress <= 0.0f) return blank(w, h);
    if (progress >= 1.0f) return subject.createCopy(); // Exactly itself at the end.
    const Subject sub(subject);
    if (sub.empty) return blank(w, h);
    const float p = progress, a = juce::jlimit(0.0f, 1.0f, amount);
    switch (kind)
    {
        case TransitionKind::chalk: return chalk(sub, p, a, threads);
        case TransitionKind::silkscreen: return silkscreen(sub, p, a, direction, threads);
        case TransitionKind::rotoscope: return rotoscope(sub, p, a, time, threads);
        case TransitionKind::smoke: return smoke(sub, p, a, time, threads);
        case TransitionKind::pixelSort: return pixelSort(sub, p, a, threads);
        case TransitionKind::neon: return neon(sub, p, a, threads);
        case TransitionKind::stainedGlass: return stainedGlass(sub, p, a, direction, time, threads);
        case TransitionKind::chrono: return chrono(sub, subject, p, a, direction, time, threads);
        case TransitionKind::hologram: return hologram(sub, p, a, time, threads);
        case TransitionKind::rorschach: return rorschach(sub, p, a, threads);
        case TransitionKind::terminal: return terminal(sub, p, a, time, threads);
        case TransitionKind::filmBurn: return filmBurn(sub, p, a, time, threads);
        case TransitionKind::polaroid: return polaroid(sub, p, a, threads);
        case TransitionKind::crossStitch: return crossStitch(sub, p, a, threads);
        default: return subject.createCopy();
    }
}
}
