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

// --- Shared by the later ones ----------------------------------------------------------------------------------

// Veins: 1 at a noise field's ridges, falling off either side (several octaves).
float ridged(float x, float y)
{
    float sum = 0.0f, amplitude = 0.55f, weight = 1.0f;
    for (int octave = 0; octave < 4; ++octave)
    {
        const float r = 1.0f - std::abs(2.0f * noise(x, y) - 1.0f);
        sum += amplitude * r * r * weight;
        weight = juce::jlimit(0.0f, 1.0f, r * 1.6f);
        x = x * 2.07f + 11.3f;
        y = y * 2.07f + 3.1f;
        amplitude *= 0.5f;
    }
    return juce::jlimit(0.0f, 1.0f, sum / 0.95f);
}

C straightOf(const C& c) { float r, g, b; Subject::straight(c, r, g, b); return { r, g, b, c.a }; }
float lumaOf(float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; }

// --- Ransom-note collage -------------------------------------------------------------------------------------

juce::Image ransom(const Subject& sub, float p, float amount, double time, int threads)
{
    // Scraps torn from magazines, each printed its own way (newsprint
    // halftone, glossy, duotone, photocopy, yellowed newspaper, the photo),
    // slap onto it at angles, some taped down, shadows under their edges;
    // then they flatten into it.
    juce::ignoreUnused(time);
    const auto tapeColour = colourOf(0), paperColour = colourOf(1);
    const float s = sub.s;
    const float cell = (30.0f + 44.0f * amount) * s;
    const float settle = smooth(0.8f, 0.97f, p);
    struct Scrap { float cx, cy, hw, hh, angle, arrive, z, spin, ox, oy; int style, i, j; bool tape; int sx, sy; bool used; };
    const int gx0 = (int)std::floor((float)sub.bounds.getX() / cell) - 1, gy0 = (int)std::floor((float)sub.bounds.getY() / cell) - 1;
    const int gx1 = (int)std::floor((float)sub.bounds.getRight() / cell) + 1, gy1 = (int)std::floor((float)sub.bounds.getBottom() / cell) + 1;
    const int nx = gx1 - gx0 + 1, ny = gy1 - gy0 + 1;
    std::vector<Scrap> scraps((size_t)nx * (size_t)ny);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
        {
            const int gi = gx0 + i, gj = gy0 + j;
            auto& k = scraps[(size_t)j * (size_t)nx + (size_t)i];
            k.i = gi; k.j = gj;
            k.cx = ((float)gi + 0.5f + (hash(gi, gj * 3 + 1) - 0.5f) * 0.45f) * cell;
            k.cy = ((float)gj + 0.5f + (hash(gi * 5 + 2, gj) - 0.5f) * 0.45f) * cell;
            k.used = sub.sample(sub.outside, k.cx, k.cy) < cell * 0.42f;
            k.hw = cell * (0.6f + 0.28f * hash(gi * 7, gj * 11));
            k.hh = cell * (0.52f + 0.3f * hash(gi * 13, gj * 7 + 3));
            k.angle = (hash(gi * 3 + 9, gj * 17) - 0.5f) * (0.18f + 0.3f * amount);
            k.arrive = 0.04f + 0.5f * hash(gi * 19 + 4, gj * 23 + 1);
            k.z = hash(gi * 29 + 7, gj * 31 + 2);
            k.spin = (hash(gi, gj * 37 + 5) - 0.5f) * 1.6f;
            const float a = hash(gi * 41, gj * 43) * 2.0f * pi;
            k.ox = std::cos(a); k.oy = std::sin(a);
            k.style = juce::jlimit(0, 5, (int)(hash(gi * 47 + 1, gj * 53) * 6.0f));
            k.tape = hash(gi * 59, gj * 61 + 7) > 0.58f;
            k.sx = hash(gi * 67, gj) > 0.5f ? 1 : -1;
            k.sy = hash(gi, gj * 71) > 0.5f ? 1 : -1;
        }
    const float paperR = paperColour.getFloatRed(), paperG = paperColour.getFloatGreen(), paperB = paperColour.getFloatBlue();
    // How a scrap prints the picture under it.
    const auto print = [&](const Scrap& k, const C& under, float qx, float qy, float& r, float& g, float& b)
    {
        float sr, sg, sb;
        Subject::straight(under, sr, sg, sb);
        const float l = lumaOf(sr, sg, sb);
        switch (k.style)
        {
            case 0: // Newsprint halftone.
            {
                const float c = 4.2f * s;
                const float u = (qx + qy) * 0.7071f / c, v = (qx - qy) * 0.7071f / c;
                const float fx = u - std::floor(u) - 0.5f, fy = v - std::floor(v) - 0.5f;
                const float radius = std::sqrt(juce::jlimit(0.0f, 1.0f, 1.0f - l)) * 0.62f;
                const float dot = smooth(radius + 0.08f, radius - 0.08f, std::sqrt(fx * fx + fy * fy));
                const float v0 = 0.9f - 0.78f * dot;
                r = v0 * 0.97f; g = v0 * 0.95f; b = v0 * 0.88f;
                break;
            }
            case 1: // Glossy: contrast and saturation.
            {
                const auto boost = [l](float c) { return juce::jlimit(0.0f, 1.0f, (l + (c - l) * 1.5f - 0.5f) * 1.3f + 0.5f); };
                r = boost(sr); g = boost(sg); b = boost(sb);
                break;
            }
            case 2: // Duotone, magenta to yellow.
                r = 0.5f + 0.5f * l; g = 0.04f + 0.86f * l * l; b = 0.32f - 0.1f * l;
                break;
            case 3: // Photocopy: thresholded, grain.
            {
                const float grain = (hash((int)(qx / s * 1.7f) + k.i * 97, (int)(qy / s * 1.7f) + k.j * 89) - 0.5f) * 0.22f;
                const float v0 = smooth(0.38f, 0.5f, l + grain);
                r = g = b = 0.07f + 0.86f * v0;
                break;
            }
            case 4: // Yellowed newspaper, stained.
            {
                const float stain = fbm(qx / (40.0f * s) + (float)k.i, qy / (40.0f * s)) * 0.25f;
                r = juce::jmin(1.0f, l * 1.02f + 0.1f - stain * 0.3f); g = l * 0.9f + 0.06f - stain * 0.4f; b = l * 0.66f + 0.02f - stain * 0.5f;
                break;
            }
            default: // The photo, a little warm.
                r = juce::jmin(1.0f, sr * 1.04f); g = sg; b = sb * 0.95f;
                break;
        }
    };
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (settle >= 1.0f) return src;
        const float ox = (float)x + 0.5f, oy = (float)y + 0.5f;
        const int ci = (int)std::floor(ox / cell) - gx0, cj = (int)std::floor(oy / cell) - gy0;
        struct Item { float z; C c; };
        Item items[24];
        int count = 0;
        const auto add = [&](float z, const C& c)
        {
            if (c.a <= 0.002f || count >= 24) return;
            int at = count++;
            while (at > 0 && items[at - 1].z > z) { items[at] = items[at - 1]; --at; }
            items[at] = { z, c };
        };
        for (int dj = -2; dj <= 2; ++dj)
            for (int di = -2; di <= 2; ++di)
            {
                const int ii = ci + di, jj = cj + dj;
                if (ii < 0 || jj < 0 || ii >= nx || jj >= ny) continue;
                const auto& k = scraps[(size_t)jj * (size_t)nx + (size_t)ii];
                if (!k.used || p < k.arrive) continue;
                // Slapped down: big and turned, then flat, in place.
                const float t = smooth(k.arrive, k.arrive + 0.09f, p);
                const float e = (1.0f - t) * (1.0f - t);
                const float scale = 1.0f + 0.5f * e;
                const float angle = k.angle + k.spin * e;
                const float px = k.cx + k.ox * e * cell * 0.5f, py = k.cy + k.oy * e * cell * 0.5f;
                const float shown = smooth(k.arrive, k.arrive + 0.025f, p);
                const float reach = (k.hw + k.hh) * scale + 8.0f * s;
                if (std::abs(ox - px) > reach || std::abs(oy - py) > reach) continue;
                const float ca = std::cos(angle), sa = std::sin(angle);
                const auto local = [&](float wx, float wy, float& qx, float& qy)
                {
                    const float dx = wx - px, dy = wy - py;
                    qx = (dx * ca + dy * sa) / scale;
                    qy = (-dx * sa + dy * ca) / scale;
                };
                const auto torn = [&](float qx, float qy)
                {
                    return juce::jmin(k.hw - std::abs(qx), k.hh - std::abs(qy))
                         + (noise(qx / (2.6f * s) + (float)k.i * 5.0f, qy / (2.6f * s) + (float)k.j * 3.0f) - 0.5f) * 4.0f * s;
                };
                // Its shadow, under it, a little down and right.
                {
                    float qx, qy;
                    local(ox - 3.0f * s * scale, oy - 5.0f * s * scale, qx, qy);
                    const float edge = torn(qx, qy);
                    if (edge > -3.0f * s) add(k.z - 1.0e-4f, solid(0.0f, 0.0f, 0.0f, 0.32f * shown * smooth(-3.0f * s, 2.0f * s, edge)));
                }
                float qx, qy;
                local(ox, oy, qx, qy);
                const float edge = torn(qx, qy);
                if (edge > 0.0f)
                {
                    const C under = sub.sampleAt(k.cx + qx, k.cy + qy);
                    float r, g, b;
                    // The scrap's own paper where the picture is not: a page of print.
                    float br = paperR, bg = paperG, bb = paperB;
                    if (k.style == 0 || k.style == 4) { br *= 0.93f; bg *= 0.9f; bb *= 0.8f; }
                    if (k.style == 2) { br = 0.98f; bg = 0.42f; bb = 0.62f; }
                    const float lineY = std::fmod(qy + k.hh + 100.0f * s, 7.0f * s);
                    const float word = hash((int)std::floor((qx + k.hw) / ((3.0f + 4.0f * hash(k.i, k.j)) * s * 2.2f)) + k.i * 31,
                                            (int)std::floor((qy + k.hh) / (7.0f * s)) + k.j * 17);
                    const float text = (lineY < 3.0f * s && word > 0.22f) ? 0.6f : 0.0f;
                    br *= 1.0f - text * 0.8f; bg *= 1.0f - text * 0.8f; bb *= 1.0f - text * 0.8f;
                    print(k, under, qx, qy, r, g, b);
                    r = r * under.a + br * (1.0f - under.a);
                    g = g * under.a + bg * (1.0f - under.a);
                    b = b * under.a + bb * (1.0f - under.a);
                    // Its torn edge: the white core of the paper, fibrous.
                    const float rim = (1.0f + 2.2f * hash(k.i * 3, k.j * 5)) * s * (0.6f + 0.8f * noise(qx / (1.3f * s), qy / (1.3f * s)));
                    const float white = 1.0f - smooth(rim * 0.6f, rim, edge);
                    r += (0.98f - r) * white; g += (0.97f - g) * white; b += (0.94f - b) * white;
                    add(k.z, solid(r, g, b, smooth(0.0f, 0.9f * s, edge) * shown));
                }
                // A strip of tape across a corner, pressed on just after.
                if (k.tape)
                {
                    const float u = ((float)k.sx * qx - (float)k.sy * qy) * 0.7071f;
                    const float v = ((float)k.sx * qx + (float)k.sy * qy) * 0.7071f - (k.hw + k.hh) * 0.7071f * 0.78f;
                    const float halfWidth = 6.0f * s, halfLength = cell * 0.36f + (noise(v / s, (float)k.i) - 0.5f) * 3.0f * s;
                    const float on = smooth(k.arrive + 0.08f, k.arrive + 0.12f, p);
                    if (on > 0.0f && std::abs(v) < halfWidth && std::abs(u) < halfLength)
                    {
                        const float sheen = 0.1f * smooth(halfWidth * 0.2f, -halfWidth * 0.6f, v);
                        add(k.z + 1.0e-4f, solid(juce::jmin(1.0f, tapeColour.getFloatRed() + sheen), juce::jmin(1.0f, tapeColour.getFloatGreen() + sheen),
                                                 juce::jmin(1.0f, tapeColour.getFloatBlue() + sheen), 0.62f * on * shown));
                    }
                }
            }
        C colour;
        for (int n = 0; n < count; ++n) colour = over(items[n].c, colour);
        return mix(colour, src, settle);
    });
}

// --- Blueprint drafting ---------------------------------------------------------------------------------------

juce::Image blueprint(const Subject& sub, float p, float amount, float direction, int threads)
{
    // Drafted on a sheet of blueprint paper: the grid, then construction
    // lines out from its extremes, compass arcs, dimension lines with their
    // arrows and labels and a title block, its outline traced, its inner
    // edges, then section hatching swept across it; then the blue drains
    // from its edges inward as the lines become its real edges.
    const auto paper = colourOf(0), ink = colourOf(1);
    const float s = sub.s;
    const auto b = sub.bounds.toFloat();
    const float margin = b.getHeight() * 0.12f + 26.0f * s;
    const auto sheet = b.expanded(margin).getIntersection({ 0.0f, 0.0f, (float)sub.w, (float)sub.h });
    const float paperIn = smooth(0.0f, 0.1f, p), paperOut = 1.0f - smooth(0.76f, 0.96f, p);
    const float lines = 1.0f - smooth(0.8f, 0.96f, p);
    const float minor = (14.0f - 6.0f * amount) * s, major = minor * 5.0f;
    const float construct = smooth(0.06f, 0.32f, p), arcs = smooth(0.12f, 0.42f, p), dims = smooth(0.2f, 0.46f, p);
    const float outline = smooth(0.14f, 0.48f, p) * 1.03f, edges = smooth(0.3f, 0.58f, p);
    const float hatching = smooth(0.32f, 0.7f, p) * 1.12f;
    const float drain = smooth(0.58f, 0.92f, p) * (sub.maxInside + 14.0f * s);
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float w1 = 0.9f * s; // A fine line's half width.
    const float r1 = b.getHeight() * 0.56f, r2 = b.getHeight() * 0.36f;
    const float dimY = b.getBottom() + margin * 0.42f, dimX = b.getRight() + margin * 0.42f;
    const auto lineAt = [](float distance, float halfWidth) { return 1.0f - smooth(halfWidth * 0.5f, halfWidth + 0.6f, std::abs(distance)); };
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        const bool onSheet = sheet.contains(fx, fy);
        if (!onSheet && src.a <= 0.0f) return C {};
        // The paper: mottled, with its grid.
        const float mottle = 0.92f + 0.12f * fbm(fx / (70.0f * s), fy / (70.0f * s)) + 0.03f * (hash(x, y) - 0.5f);
        float r = paper.getFloatRed() * mottle, g = paper.getFloatGreen() * mottle, bl = paper.getFloatBlue() * mottle;
        float white = 0.0f;
        const auto mod = [](float v, float m) { return v - m * std::floor(v / m); };
        const float gx = juce::jmin(mod(fx - b.getX(), minor), minor - mod(fx - b.getX(), minor));
        const float gy = juce::jmin(mod(fy - b.getY(), minor), minor - mod(fy - b.getY(), minor));
        const float mx = juce::jmin(mod(fx - b.getX(), major), major - mod(fx - b.getX(), major));
        const float my = juce::jmin(mod(fy - b.getY(), major), major - mod(fy - b.getY(), major));
        white = juce::jmax(white, 0.14f * juce::jmax(lineAt(gx, 0.5f * s), lineAt(gy, 0.5f * s)));
        white = juce::jmax(white, 0.3f * juce::jmax(lineAt(mx, 0.7f * s), lineAt(my, 0.7f * s)));
        // Construction lines through its extremes and middle, drawn out from them.
        float drawn = 0.0f;
        const float reachX = construct * sheet.getWidth(), reachY = construct * sheet.getHeight();
        for (const float ly : { b.getY(), b.getBottom(), sub.cy })
            if (std::abs(fx - sub.cx) < reachX) drawn = juce::jmax(drawn, lineAt(fy - ly, w1) * 0.7f);
        for (const float lx : { b.getX(), b.getRight(), sub.cx })
            if (std::abs(fy - sub.cy) < reachY) drawn = juce::jmax(drawn, lineAt(fx - lx, w1) * 0.7f);
        // Diagonal guides, with the detail.
        if (amount > 0.3f)
        {
            const float dx = b.getWidth(), dy = b.getHeight(), len = std::hypot(dx, dy);
            const float d1 = ((fx - b.getX()) * dy - (fy - b.getY()) * dx) / len;
            const float d2 = ((fx - b.getX()) * dy + (fy - b.getBottom()) * dx) / len;
            const float t1 = ((fx - b.getX()) * dx + (fy - b.getY()) * dy) / (len * len);
            if (t1 > 0.0f && t1 < construct) drawn = juce::jmax(drawn, juce::jmax(lineAt(d1, w1 * 0.8f), lineAt(d2, w1 * 0.8f)) * 0.45f * amount);
        }
        // Compass arcs swept round from the top.
        {
            const float dist = std::hypot(fx - sub.cx, fy - sub.cy);
            const float turn = std::fmod(std::atan2(fy - sub.cy, fx - sub.cx) / (2.0f * pi) + 1.25f, 1.0f);
            if (turn < arcs) drawn = juce::jmax(drawn, juce::jmax(lineAt(dist - r1, w1), lineAt(dist - r2, w1 * 0.8f) * 0.7f) * 0.75f);
            if (std::abs(fx - sub.cx) < 7.0f * s && std::abs(fy - sub.cy) < 7.0f * s)
                drawn = juce::jmax(drawn, juce::jmax(lineAt(fx - sub.cx, w1), lineAt(fy - sub.cy, w1)) * arcs);
        }
        // Dimension lines: below and to the right, arrows at their ends, a label in the middle.
        if (dims > 0.0f)
        {
            const auto arrowed = [&](float along, float across, float from, float to, float labelAt)
            {
                float v = 0.0f;
                const float shown = from + (to - from) * dims;
                if (along >= from && along <= shown)
                {
                    const bool label = std::abs(along - labelAt) < 22.0f * s;
                    if (!label) v = lineAt(across, w1);
                    else if (std::abs(across) < 4.0f * s)
                    {
                        // A label: little strokes like lettering.
                        const int glyph = (int)std::floor((along - labelAt + 22.0f * s) / (5.5f * s));
                        const float inGlyph = std::fmod(along - labelAt + 22.0f * s, 5.5f * s);
                        if (inGlyph < 3.6f * s && hash(glyph, (int)(across / s) + 9) > 0.35f) v = 0.9f;
                    }
                }
                // The arrowheads.
                for (const float end : { from, to })
                {
                    const float into = end == from ? along - from : to - along;
                    if (into >= 0.0f && into < 9.0f * s && std::abs(across) < into * 0.38f) v = juce::jmax(v, dims);
                }
                return v;
            };
            drawn = juce::jmax(drawn, arrowed(fx, fy - dimY, b.getX(), b.getRight(), b.getCentreX()));
            drawn = juce::jmax(drawn, arrowed(fy, fx - dimX, b.getY(), b.getBottom(), b.getCentreY()));
            // Their extension lines.
            if (fy > b.getBottom() + 3.0f * s && fy < dimY + 6.0f * s) drawn = juce::jmax(drawn, juce::jmax(lineAt(fx - b.getX(), w1 * 0.7f), lineAt(fx - b.getRight(), w1 * 0.7f)) * dims * 0.8f);
            if (fx > b.getRight() + 3.0f * s && fx < dimX + 6.0f * s) drawn = juce::jmax(drawn, juce::jmax(lineAt(fy - b.getY(), w1 * 0.7f), lineAt(fy - b.getBottom(), w1 * 0.7f)) * dims * 0.8f);
            // The title block in the sheet's corner.
            const juce::Rectangle<float> block(sheet.getRight() - 120.0f * s, sheet.getBottom() - 46.0f * s, 112.0f * s, 38.0f * s);
            if (block.expanded(1.0f * s).contains(fx, fy))
            {
                const float inX = fx - block.getX(), inY = fy - block.getY();
                float v = juce::jmax(juce::jmax(lineAt(inX, w1), lineAt(inX - block.getWidth(), w1)), juce::jmax(lineAt(inY, w1), lineAt(inY - block.getHeight(), w1)));
                v = juce::jmax(v, lineAt(inY - block.getHeight() * 0.45f, w1 * 0.8f));
                v = juce::jmax(v, lineAt(inX - block.getWidth() * 0.62f, w1 * 0.8f) * (inY > block.getHeight() * 0.45f ? 1.0f : 0.0f));
                const float row = std::fmod(inY, block.getHeight() * 0.45f);
                if (row > 4.0f * s && row < 9.0f * s && inX > 5.0f * s && inX < block.getWidth() * 0.55f
                    && hash((int)(inX / (3.0f * s)), (int)(inY / (9.0f * s))) > 0.3f && std::fmod(inX, 3.0f * s) < 2.0f * s) v = 0.85f;
                drawn = juce::jmax(drawn, v * dims);
            }
        }
        white = juce::jmax(white, drawn);
        // Its outline, traced round from the top, and its inner edges.
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        if (sub.turnAt(x, y) < outline) white = juce::jmax(white, src.a > 0.0f ? 1.0f - smooth(1.1f * s, 2.0f * s, d) : 1.0f - smooth(0.0f, 0.8f * s, od));
        float hatch = 0.0f, edge = 0.0f;
        if (src.a > 0.0f)
        {
            const int o = juce::jmax(1, juce::roundToInt(s));
            const auto v = [&](int dx, int dy) { const C c = sub.at(x + dx * o, y + dy * o); return Subject::luma(c) * c.a; };
            const float ex = v(1, -1) + 2 * v(1, 0) + v(1, 1) - v(-1, -1) - 2 * v(-1, 0) - v(-1, 1);
            const float ey = v(-1, 1) + 2 * v(0, 1) + v(1, 1) - v(-1, -1) - 2 * v(0, -1) - v(1, -1);
            edge = juce::jlimit(0.0f, 1.0f, (std::abs(ex) + std::abs(ey)) * 1.8f - 0.25f) * edges * 0.85f;
            // Section hatching, swept across the way it comes, cross-hatched where it is dark.
            if (sub.along(fx, fy, ux, uy) < hatching)
            {
                const float spacing = (7.0f - 2.5f * amount) * s;
                const float l = Subject::luma(src);
                const float h1 = std::abs(mod((fx + fy) * 0.7071f, spacing) - spacing * 0.5f);
                const float h2 = std::abs(mod((fx - fy) * 0.7071f, spacing) - spacing * 0.5f);
                hatch = juce::jmax(lineAt(spacing * 0.5f - h1, 0.55f * s) * 0.55f, l < 0.42f ? lineAt(spacing * 0.5f - h2, 0.55f * s) * 0.5f : 0.0f);
            }
        }
        white = juce::jmax(white, juce::jmax(edge, hatch));
        white *= lines;
        r += (ink.getFloatRed() - r) * white; g += (ink.getFloatGreen() - g) * white; bl += (ink.getFloatBlue() - bl) * white;
        // The sheet only where the subject is, once its own paper goes.
        const float alpha = src.a > 0.0f ? juce::jmax(src.a * paperIn, onSheet ? paperIn * paperOut : 0.0f) : (onSheet ? paperIn * paperOut : 0.0f);
        C colour = solid(r, g, bl, alpha);
        if (src.a > 0.0f)
        {
            const float real = 1.0f - smooth(drain - 10.0f * s, drain, d);
            const C photo = over(solid(ink.getFloatRed(), ink.getFloatGreen(), ink.getFloatBlue(), white * src.a), src);
            colour = mix(colour, over(photo, solid(r, g, bl, onSheet ? paperIn * paperOut : 0.0f) * (1.0f - src.a)), real);
        }
        return colour;
    });
}

// --- Ferrofluid swarm -----------------------------------------------------------------------------------------

juce::Image ferrofluid(const Subject& sub, float p, float amount, double time, int threads)
{
    // Iron filings rush in along magnetic field lines that wrap its outline,
    // stand up in a spiky crown at its edge, melt into glossy black fluid
    // that ripples and catches the light, and the fluid thins into it.
    const auto fluid = colourOf(0);
    const float s = sub.s;
    const float t = (float)time;
    const float reach = (70.0f + 60.0f * amount) * s;
    const float converge = 1.0f - std::pow(1.0f - smooth(0.0f, 0.42f, p), 2.0f);
    const float filings = smooth(0.0f, 0.06f, p) * (1.0f - smooth(0.42f, 0.56f, p));
    const float spikes = smooth(0.3f, 0.5f, p) * (1.0f - smooth(0.66f, 0.86f, p));
    const float poured = smooth(0.36f, 0.54f, p);
    const float drain = smooth(0.6f, 0.95f, p);
    const float ripple = 1.0f - smooth(0.7f, 0.95f, p);
    const float perimeter = juce::jmax(60.0f * s, pi * 0.5f * (float)(sub.bounds.getWidth() + sub.bounds.getHeight()));
    const int count = 36 + (int)(64.0f * amount);
    const float spikeWidth = perimeter / (float)count;
    const float top = (float)sub.bounds.getY(), tall = juce::jmax(1.0f, (float)sub.bounds.getHeight());
    const float lx = -0.45f, ly = -0.72f, lz = 0.53f; // The light, up and to the left.
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        const float n = src.a > 0.0f ? -d : od; // Out from its edge.
        if (n > reach * 3.2f) return C {};
        const float turn = sub.turnAt(x, y);
        const float along = turn * perimeter;
        C colour;
        // The filings, at rest out along the field lines, drawn in.
        if (filings > 0.0f && n > -4.0f * s)
        {
            const float rest = n / juce::jmax(0.08f, 1.0f - 0.9f * converge);
            const float cn = 4.6f * s, ct = 6.5f * s;
            const int i = (int)std::floor(rest / cn), j = (int)std::floor(along / ct);
            float best = 0.0f, shade = 0.0f;
            for (int dj = -1; dj <= 1; ++dj)
            {
                const int jj = j + dj;
                if (hash(i * 7 + 3, jj * 13 + 1) < 0.42f) continue;
                const float shake = std::sin(t * 41.0f + hash(i, jj) * 30.0f) * 0.5f * s * (1.0f - converge);
                const float ccn = ((float)i + 0.5f) * cn + (hash(i, jj * 5) - 0.5f) * cn * 0.6f;
                const float cct = ((float)jj + 0.5f) * ct + (hash(i * 3, jj) - 0.5f) * ct * 0.5f;
                const float dn = (rest - ccn) * juce::jmax(0.08f, 1.0f - 0.9f * converge) + shake, dt = along - cct;
                const float lengthHalf = (2.0f + 1.6f * hash(i * 11, jj * 7)) * s;
                const float body = (1.0f - smooth(0.35f * s, 0.85f * s, std::abs(dn))) * (1.0f - smooth(lengthHalf * 0.6f, lengthHalf, std::abs(dt)));
                if (body > best) { best = body; shade = 0.5f + 0.5f * smooth(-lengthHalf, lengthHalf, dt); }
            }
            // The field lines themselves, faint dust between the filings.
            const float line = std::abs(std::fmod(rest + 1000.0f * s, 3.3f * s) - 1.65f * s);
            const float dust = (1.0f - smooth(0.2f * s, 0.7f * s, line)) * 0.18f * smooth(0.25f, 0.75f, noise(along / (5.0f * s), rest / (9.0f * s)));
            const float near = std::exp(-juce::jmax(0.0f, n) / (reach * (1.4f - converge)));
            const float a = juce::jlimit(0.0f, 1.0f, juce::jmax(best, dust) * filings * near);
            const float g0 = 0.42f + 0.5f * shade * best;
            colour = over(solid(g0, g0 * 1.02f, g0 * 1.1f, juce::jmin(1.0f, a * 1.3f)), colour);
        }
        // The fluid: in it, and in the spikes standing up off its edge.
        float liquid = 0.0f, height = 0.0f, slope = 0.0f;
        if (src.a > 0.0f) { liquid = poured; height = std::sqrt(juce::jlimit(0.0f, 1.0f, d / (16.0f * s))); }
        if (spikes > 0.0f && n >= 0.0f)
        {
            const float k = std::floor(along / spikeWidth + 0.5f);
            const float lateral = (along / spikeWidth - k);
            const float length = (12.0f + 30.0f * hash((int)k, 77)) * s * (0.6f + 0.8f * amount) * spikes;
            const float profile = std::pow(juce::jmax(0.0f, 1.0f - std::abs(lateral) * 2.0f), 1.6f);
            if (n < length * profile)
            {
                liquid = juce::jmax(liquid, juce::jmin(1.0f, spikes * 1.4f));
                height = 1.0f - n / juce::jmax(1.0f, length);
                slope = lateral * 2.0f;
            }
        }
        if (liquid > 0.0f)
        {
            // Its surface: domed from the edge, rippling out from inside.
            const float wave = std::sin(d / (5.0f * s) - t * 7.0f) * 0.3f * ripple + std::sin(((float)x + (float)y) / (9.0f * s) + t * 4.3f) * 0.12f * ripple;
            const float gx = sub.outsideAt(x + 1, y) - sub.outsideAt(x - 1, y) - (sub.insideAt(x + 1, y) - sub.insideAt(x - 1, y));
            const float gy = sub.outsideAt(x, y + 1) - sub.outsideAt(x, y - 1) - (sub.insideAt(x, y + 1) - sub.insideAt(x, y - 1));
            const float gl = std::sqrt(gx * gx + gy * gy) + 1.0e-4f;
            const float tilt = (1.0f - height) * 1.4f + wave;
            float nx = gx / gl * tilt + slope * 0.8f * (gy / gl), ny = gy / gl * tilt - slope * 0.8f * (gx / gl), nz = 1.0f;
            const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= nl; ny /= nl; nz /= nl;
            const float hx = lx, hy = ly, hz = lz + 1.0f, hl = std::sqrt(hx * hx + hy * hy + hz * hz);
            const float spec = std::pow(juce::jmax(0.0f, (nx * hx + ny * hy + nz * hz) / hl), 60.0f);
            const float studio = smooth(0.25f, 0.32f, -ny) * (1.0f - smooth(0.42f, 0.5f, -ny)) * 0.35f; // A softbox's strip.
            const float rim = std::pow(1.0f - nz, 3.0f) * 0.5f;
            const float fr = fluid.getFloatRed(), fg = fluid.getFloatGreen(), fb = fluid.getFloatBlue();
            const float lit = spec * 0.95f + studio + rim * 0.4f;
            // The fluid thins into the picture, top first, unevenly.
            const float value = ((float)y - top) / tall * 0.7f + fbm((float)x / (40.0f * s), (float)y / (40.0f * s)) * 0.3f;
            const float thick = 1.0f - smooth(1.08f - 1.22f * drain - 0.08f, 1.08f - 1.22f * drain, value);
            const float a = liquid * (src.a > 0.0f ? thick : 1.0f);
            const C shown = src * (src.a > 0.0f ? poured : 0.0f);
            colour = over(over(solid(juce::jmin(1.0f, fr + lit), juce::jmin(1.0f, fg + lit), juce::jmin(1.0f, fb + lit * 1.05f), a), shown), colour);
        }
        return colour;
    });
}

// --- Shatter reassembly -----------------------------------------------------------------------------------------

juce::Image shatter(const Subject& sub, const juce::Image& subject, float p, float amount, int threads)
{
    // Mirror shards spin in from every side, flipping (glinting when edge-on),
    // each showing a slightly wrong reflection of it, and lock together; the
    // cracks glow, then heal.
    const auto glint = colourOf(0);
    const float s = sub.s;
    const float cell = juce::jmax(10.0f * s, (64.0f - 36.0f * amount) * s);
    const auto b = sub.bounds.toFloat().expanded(cell * 0.6f);
    const int nx = juce::jmax(1, (int)std::ceil(b.getWidth() / cell)), ny = juce::jmax(1, (int)std::ceil(b.getHeight() / cell));
    const auto corner = [&](int i, int j)
    {
        const bool edge = i == 0 || j == 0 || i == nx || j == ny;
        const float jx = edge ? 0.0f : (hash(i * 3 + 1, j * 7 + 2) - 0.5f) * 0.7f, jy = edge ? 0.0f : (hash(i * 5 + 3, j * 11 + 1) - 0.5f) * 0.7f;
        return juce::Point<float>(b.getX() + ((float)i + jx) * cell, b.getY() + ((float)j + jy) * cell);
    };
    struct Shard { juce::Point<float> a, c2, c3, centre; float arrive, e, spin, flip, dist, angle; int id; };
    std::vector<Shard> shards;
    const float diagonal = std::hypot((float)sub.w, (float)sub.h);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
        {
            const auto p00 = corner(i, j), p10 = corner(i + 1, j), p01 = corner(i, j + 1), p11 = corner(i + 1, j + 1);
            const bool split = hash(i * 13, j * 17) > 0.5f;
            const juce::Point<float> tris[2][3] { { p00, p10, split ? p11 : p01 }, { split ? p00 : p10, p11, p01 } };
            for (int k = 0; k < 2; ++k)
            {
                Shard shard { tris[k][0], tris[k][1], tris[k][2], (tris[k][0] + tris[k][1] + tris[k][2]) / 3.0f, 0, 0, 0, 0, 0, 0, (j * nx + i) * 2 + k };
                if (sub.sample(sub.outside, shard.centre.x, shard.centre.y) > cell * 0.7f) continue;
                const int id = shard.id;
                shard.arrive = 0.03f + 0.48f * hash(id, 3);
                const float k01 = smooth(shard.arrive, shard.arrive + 0.3f, p);
                shard.e = 1.0f - (1.0f - k01) * (1.0f - k01) * (1.0f - k01);
                shard.spin = (hash(id, 5) - 0.5f) * 9.0f;
                shard.flip = (1.5f + 2.5f * hash(id, 7)) * pi;
                shard.dist = (0.45f + 0.55f * hash(id, 9)) * diagonal * 0.7f;
                shard.angle = std::atan2(shard.centre.y - sub.cy, shard.centre.x - sub.cx) + (hash(id, 11) - 0.5f) * 1.2f;
                shards.push_back(shard);
            }
        }
    // The furthest out drawn last: on top, nearest the camera.
    std::stable_sort(shards.begin(), shards.end(), [](const Shard& x, const Shard& y) { return x.e > y.e; });
    auto glass = blank(sub.w, sub.h), cracks = blank(sub.w, sub.h);
    {
        juce::Graphics g(glass), gc(cracks);
        const float heal = 1.0f - smooth(0.78f, 0.94f, p);
        for (const auto& shard : shards)
        {
            if (p <= shard.arrive) continue;
            const float away = 1.0f - shard.e;
            const float shown = smooth(shard.arrive, shard.arrive + 0.05f, p);
            const float flip = std::cos(away * shard.flip);
            const float xs = (std::abs(flip) < 0.08f ? (flip < 0.0f ? -0.08f : 0.08f) : flip) * (1.0f + 0.6f * away);
            const float ys = 1.0f + 0.6f * away;
            const auto move = juce::Point<float>(std::cos(shard.angle), std::sin(shard.angle)) * (away * shard.dist);
            const auto transform = juce::AffineTransform::translation(-shard.centre.x, -shard.centre.y).scaled(xs, ys)
                                       .rotated(away * shard.spin).translated(shard.centre.x + move.x, shard.centre.y + move.y);
            juce::Path triangle;
            triangle.addTriangle(shard.a, shard.c2, shard.c3);
            auto placed = triangle;
            placed.applyTransform(transform);
            {
                juce::Graphics::ScopedSaveState save(g);
                g.reduceClipRegion(placed);
                // A slightly wrong reflection: shifted, until it lands.
                const float shift = away * cell * 0.7f;
                g.setOpacity(shown);
                g.drawImageTransformed(subject, juce::AffineTransform::translation(shift * std::cos(shard.angle + 1.7f), shift * std::sin(shard.angle + 1.7f))
                                                    .followedBy(transform));
                g.setOpacity(1.0f);
                // A tint each, and the glint when it turns edge-on, a highlight sweeping across.
                const float tint = (hash(shard.id, 13) - 0.5f) * 0.25f * away;
                g.setColour((tint > 0.0f ? juce::Colours::white : juce::Colours::black).withAlpha(std::abs(tint) * shown));
                g.fillPath(placed);
                const float edgeOn = std::pow(1.0f - std::abs(flip), 4.0f) * (away > 0.001f ? 1.0f : 0.0f);
                g.setColour(glint.withAlpha(juce::jlimit(0.0f, 1.0f, edgeOn * 0.9f + 0.15f * away) * shown));
                g.fillPath(placed);
            }
            if (away > 0.001f)
            {
                g.setColour(glint.withAlpha(0.55f * away * shown));
                g.strokePath(placed, juce::PathStrokeType(1.3f * s));
                // A star where it catches the light.
                if (std::abs(flip) < 0.25f)
                {
                    const auto c = shard.centre.transformedBy(transform);
                    const float arm = (6.0f + 10.0f * (1.0f - std::abs(flip) / 0.25f)) * s;
                    g.setColour(glint.withAlpha(0.85f * shown));
                    g.drawLine(c.x - arm, c.y, c.x + arm, c.y, 1.2f * s);
                    g.drawLine(c.x, c.y - arm, c.x, c.y + arm, 1.2f * s);
                }
            }
            else if (heal > 0.0f)
            {
                // Landed: its cracks glow, then heal.
                const float glow = smooth(shard.arrive + 0.3f, shard.arrive + 0.34f, p) * heal;
                gc.setColour(glint.withAlpha(0.22f * glow));
                gc.strokePath(triangle, juce::PathStrokeType(4.5f * s));
                gc.setColour(glint.withAlpha(0.9f * glow));
                gc.strokePath(triangle, juce::PathStrokeType(1.1f * s));
            }
        }
    }
    const float whole = smooth(0.86f, 0.97f, p);
    const juce::Image::BitmapData glassData(glass, juce::Image::BitmapData::readOnly), crackData(cracks, juce::Image::BitmapData::readOnly);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const auto gp = glassData.getPixelColour(x, y), cp = crackData.getPixelColour(x, y);
        const C shard { gp.getFloatRed() * gp.getFloatAlpha(), gp.getFloatGreen() * gp.getFloatAlpha(), gp.getFloatBlue() * gp.getFloatAlpha(), gp.getFloatAlpha() };
        // The cracks only on it (the shards' sides past its edge carry nothing).
        const float on = juce::jmax(src.a, 1.0f - smooth(0.0f, 2.5f * s, sub.outsideAt(x, y)));
        const float ca = cp.getFloatAlpha() * on * src.a;
        const C crack { cp.getFloatRed() * ca, cp.getFloatGreen() * ca, cp.getFloatBlue() * ca, ca };
        return mix(over(crack, shard), src, whole);
    });
}

// --- VHS tape eat ------------------------------------------------------------------------------------------------

juce::Image vhs(const Subject& sub, float p, float amount, double time, int threads)
{
    // Warped, crinkled tape: rows wobbling and squeezed, colour bleeding to
    // the right, a ghost, a tracking bar rolling up through it, the head
    // switching smear at its bottom, dropouts, snow; the damage easing until
    // the picture locks in with a last flash of colour.
    const auto snowColour = colourOf(0);
    const float s = sub.s;
    const float t = (float)time;
    const int step = (int)std::floor(time * 29.97);
    const float damage = (0.4f + 0.6f * amount) * (1.0f - smooth(0.1f, 0.86f, p));
    const float clean = smooth(0.86f, 0.98f, p);
    const float appear = smooth(0.0f, 0.08f, p);
    const float snowLevel = (1.0f - smooth(0.02f, 0.36f, p)) * 0.9f;
    const float flash = std::exp(-std::pow((p - 0.83f) / 0.022f, 2.0f));
    const float top = (float)sub.bounds.getY(), bottom = (float)sub.bounds.getBottom(), tall = juce::jmax(1.0f, (float)sub.bounds.getHeight());
    const float barY = bottom - std::fmod(t * 0.45f * tall + tall * 0.3f, tall * 1.4f);
    const float barHalf = tall * 0.05f;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (clean >= 1.0f) return src;
        // Crinkled sections squeeze and stretch the rows.
        const float fy = (float)y;
        const float crinkle = smooth(0.55f, 0.8f, noise(fy / (110.0f * s) + t * 0.4f, 3.7f));
        const float sy = fy + (noise(fy / (22.0f * s), t * 1.3f) - 0.5f) * 18.0f * s * damage * crinkle;
        const int row = (int)(sy / (2.0f * s));
        const float inBar = 1.0f - smooth(0.0f, barHalf, std::abs(sy - barY));
        float hx = (noise(sy / (7.0f * s), (float)step * 0.37f) - 0.5f) * 7.0f * s * damage
                 + std::sin(sy / (37.0f * s) + t * 3.1f) * 3.0f * s * damage
                 + inBar * damage * (hash(row, step) - 0.5f) * 46.0f * s;
        const float head = smooth(bottom - 0.08f * tall, bottom, sy);
        hx += head * damage * (24.0f + 18.0f * hash(row, step + 7)) * s;
        const float sx = (float)x - hx;
        const C main = sub.sampleAt(sx + 0.5f, sy + 0.5f);
        if (main.a <= 0.0f) return C {};
        // Luma here; chroma smeared right, blurred.
        const float cs = (1.5f + 12.0f * damage) * s * (1.0f - clean);
        const C c1 = straightOf(sub.sampleAt(sx - cs * 0.5f, sy)), c2 = straightOf(sub.sampleAt(sx - cs, sy)), c3 = straightOf(sub.sampleAt(sx - cs * 1.6f, sy));
        const C m = straightOf(main);
        const float yv = lumaOf(m.r, m.g, m.b) + 0.2f * damage * Subject::luma(sub.sampleAt(sx - 20.0f * s, sy)) * sub.sampleAt(sx - 20.0f * s, sy).a;
        const float cr = (c1.r + c2.r + c3.r) / 3.0f, cg = (c1.g + c2.g + c3.g) / 3.0f, cb = (c1.b + c2.b + c3.b) / 3.0f;
        float i = 0.596f * cr - 0.274f * cg - 0.322f * cb, q = 0.211f * cr - 0.523f * cg + 0.312f * cb;
        // The colour wobbles row by row, and saturates.
        const float hue = (noise(sy / (30.0f * s), t * 0.7f) - 0.5f) * 0.6f * damage;
        const float sat = 1.0f + 0.45f * damage;
        const float ri = (i * std::cos(hue) - q * std::sin(hue)) * sat, rq = (i * std::sin(hue) + q * std::cos(hue)) * sat;
        float r = juce::jlimit(0.0f, 1.0f, yv + 0.956f * ri + 0.621f * rq);
        float g = juce::jlimit(0.0f, 1.0f, yv - 0.272f * ri - 0.647f * rq);
        float b = juce::jlimit(0.0f, 1.0f, yv - 1.106f * ri + 1.703f * rq);
        // Snow, strongest at first and in the bar; dropouts as white streaks.
        const float snow = hash((int)((float)x / (1.4f * s)) + step * 7919, (int)(fy / (1.4f * s)) + step * 104729);
        const float snowy = juce::jmin(1.0f, snowLevel + inBar * 0.55f * damage + head * 0.4f * damage);
        r += (snowColour.getFloatRed() * snow - r) * snowy; g += (snowColour.getFloatGreen() * snow - g) * snowy; b += (snowColour.getFloatBlue() * snow - b) * snowy;
        const int streakRow = (int)(fy / (1.6f * s));
        if (hash(streakRow, step * 3) > 1.0f - 0.05f * damage && hash((int)((float)x / (34.0f * s)) + streakRow * 13, step) > 0.55f)
        {
            r += (snowColour.getFloatRed() - r) * 0.85f; g += (snowColour.getFloatGreen() - g) * 0.85f; b += (snowColour.getFloatBlue() - b) * 0.85f;
        }
        // Scanlines, and the flash as it locks (magenta, then green).
        const float scan = 1.0f - (0.14f * (1.0f - clean)) * (float)((int)(fy / (2.0f * s)) % 2);
        r *= scan; g *= scan; b *= scan;
        if (flash > 0.01f)
        {
            const bool magenta = (step % 2) == 0;
            r = juce::jmin(1.0f, r + flash * (magenta ? 0.45f : 0.05f)); g = juce::jmin(1.0f, g + flash * (magenta ? 0.0f : 0.4f)); b = juce::jmin(1.0f, b + flash * (magenta ? 0.4f : 0.08f));
        }
        const C tape = solid(r, g, b, main.a * appear);
        return mix(tape, src, clean);
    });
}

// --- Paper marbling ----------------------------------------------------------------------------------------------

juce::Image marbling(const Subject& sub, float p, float amount, float direction, int threads)
{
    // Suminagashi and combed marbling (the drop and tine formulas of
    // Jaffer's mathematical marbling, exact inverses, so each pixel finds
    // where on the water it came from): ink drops of its own colours bloom
    // on water, each pushing the rings before it outward; a straight comb,
    // then a wavy one, drag through; a sheet of paper is laid down across
    // it and lifts the print; then the swirls unwind into the picture.
    const auto chosenInk = colourOf(0), paper = colourOf(1);
    const float s = sub.s;
    const auto b = sub.bounds.toFloat();
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float unwind = 1.0f - smooth(0.72f, 0.97f, p);
    const int count = 9 + (int)(9.0f * amount);
    struct Drop { float x, y, r; float cr, cg, cb; };
    std::vector<Drop> drops;
    const float span = juce::jmin(b.getWidth(), b.getHeight());
    for (int k = 0; k < count; ++k)
    {
        Drop drop;
        drop.x = b.getX() + b.getWidth() * (0.12f + 0.76f * hash(k, 101));
        drop.y = b.getY() + b.getHeight() * (0.1f + 0.8f * hash(k, 103));
        const float landed = 0.03f + 0.32f * (float)k / (float)count;
        drop.r = span * (0.09f + 0.16f * hash(k, 107)) * std::sqrt(smooth(landed, landed + 0.07f, p)) * unwind;
        // Its colour: one of the subject's own, lighter and darker by turns.
        const C at = sub.at(juce::roundToInt(b.getX() + b.getWidth() * hash(k, 109)), juce::roundToInt(b.getY() + b.getHeight() * hash(k, 113)));
        float r = sub.meanR, g = sub.meanG, bl = sub.meanB;
        if (at.a > 0.5f) Subject::straight(at, r, g, bl);
        const float shade = k % 3 == 0 ? 1.25f : k % 3 == 1 ? 0.6f : 1.0f;
        r = juce::jlimit(0.0f, 1.0f, r * shade + (k % 3 == 0 ? 0.08f : 0.0f));
        g = juce::jlimit(0.0f, 1.0f, g * shade + (k % 3 == 0 ? 0.08f : 0.0f));
        bl = juce::jlimit(0.0f, 1.0f, bl * shade + (k % 3 == 0 ? 0.08f : 0.0f));
        if (chosenInk.getAlpha() > 0)
        {
            r = r * 0.35f + chosenInk.getFloatRed() * shade * 0.65f;
            g = g * 0.35f + chosenInk.getFloatGreen() * shade * 0.65f;
            bl = bl * 0.35f + chosenInk.getFloatBlue() * shade * 0.65f;
        }
        drop.cr = juce::jlimit(0.0f, 1.0f, r); drop.cg = juce::jlimit(0.0f, 1.0f, g); drop.cb = juce::jlimit(0.0f, 1.0f, bl);
        drops.push_back(drop);
    }
    // The combs: straight tines across the way it comes, then a wave.
    const float unit = juce::jmax(1.0f, s); // (Never finer than a few pixels.)
    const float spacing = juce::jmax(12.0f, (52.0f - 16.0f * amount) * unit);
    const float sharp = juce::jmax(3.0f, 9.0f * unit);
    const float shift = smooth(0.36f, 0.5f, p) * spacing * (0.9f + 1.1f * amount) * unwind;
    const float wave = smooth(0.46f, 0.58f, p) * (6.0f + 9.0f * amount) * unit * unwind;
    const float wavelength = juce::jmax(24.0f, (110.0f - 30.0f * amount) * unit);
    const float sheet = smooth(0.56f, 0.72f, p) * 1.15f - 0.05f;
    const float printed = smooth(0.56f, 0.72f, p);
    const float settle = smooth(0.74f, 0.97f, p);
    const float appear = smooth(0.0f, 0.1f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (src.a <= 0.0f) return C {};
        float px = (float)x + 0.5f, py = (float)y + 0.5f;
        // Undo the wave (along the other way, by how far along it is).
        const float m = px * ux + py * uy;
        px -= -uy * wave * std::sin(2.0f * pi * m / wavelength);
        py -= ux * wave * std::sin(2.0f * pi * m / wavelength);
        // Undo the straight comb: alternate tines pull either way.
        const float across = -px * uy + py * ux;
        const float tine = std::round(across / spacing);
        const float dist = std::abs(across - tine * spacing);
        const float pull = shift * sharp / (dist + sharp) * (((int)tine & 1) ? -1.0f : 1.0f);
        px -= ux * pull; py -= uy * pull;
        // Undo the drops, the last first: inside one, its ink.
        int ink = -1;
        float rimness = 0.0f;
        for (int k = (int)drops.size() - 1; k >= 0; --k)
        {
            const auto& drop = drops[(size_t)k];
            if (drop.r <= 0.0f) continue;
            const float dx = px - drop.x, dy = py - drop.y;
            const float d2 = dx * dx + dy * dy, r2 = drop.r * drop.r;
            if (d2 < r2)
            {
                ink = k;
                rimness = smooth(drop.r * 0.82f, drop.r, std::sqrt(d2));
                break;
            }
            const float k2 = std::sqrt(1.0f - r2 / d2);
            px = drop.x + dx * k2;
            py = drop.y + dy * k2;
        }
        // The water: the picture itself, swirled, dim.
        const C under = sub.sampleAt(px, py);
        float r, g, bl;
        Subject::straight(under.a > 0.05f ? under : src, r, g, bl);
        const float water = 0.55f + 0.2f * settle;
        r *= water; g *= water; bl *= water;
        if (ink >= 0)
        {
            const auto& drop = drops[(size_t)ink];
            const float edge = 1.0f - 0.22f * rimness;
            r = drop.cr * edge; g = drop.cg * edge; bl = drop.cb * edge;
        }
        // The paper laid across it lifts the print: on its colour, fibrous.
        const float laid = sub.along((float)x, (float)y, ux, uy) < sheet ? 1.0f : 0.0f;
        const float lift = juce::jmax(laid, printed >= 1.0f ? 1.0f : 0.0f);
        if (lift > 0.0f)
        {
            const float fibre = 0.9f + 0.1f * noise((float)x / (1.2f * s), (float)y / (5.0f * s));
            r = r * paper.getFloatRed() * fibre * 1.05f; g = g * paper.getFloatGreen() * fibre * 1.05f; bl = bl * paper.getFloatBlue() * fibre * 1.05f;
        }
        // The sheet's front edge as it goes down, its shadow a little ahead.
        const float front = sub.along((float)x, (float)y, ux, uy) - sheet;
        if (printed > 0.0f && printed < 1.0f && front > 0.0f && front < 0.04f)
        {
            const float k = 1.0f - 0.35f * (1.0f - front / 0.04f);
            r *= k; g *= k; bl *= k;
        }
        const C marbled = solid(juce::jmin(1.0f, r), juce::jmin(1.0f, g), juce::jmin(1.0f, bl), src.a * appear);
        return mix(marbled, src, settle);
    });
}

// --- Lightning strike --------------------------------------------------------------------------------------------

juce::Image lightning(const Subject& sub, float p, float amount, double time, int threads)
{
    // Electric arcs crawl over its outline; each strike comes down from the
    // top of the frame, flashes it white and burns branching Lichtenberg
    // figures into it from where it hit, glowing, then orange, then ash;
    // between strikes it is lit only a little more each time.
    const auto arc = colourOf(0), burn = colourOf(1);
    const float s = sub.s;
    const int step = (int)std::floor(time * 24.0);
    const int strikes = 3 + (int)(2.0f * amount);
    struct Strike { float at, x, y; };
    std::vector<Strike> hits;
    for (int k = 0; k < strikes; ++k)
    {
        Strike hit;
        hit.at = 0.1f + 0.56f * (float)k / (float)(strikes - 1) + (hash(k, 201) - 0.5f) * 0.04f;
        hit.x = (float)sub.bounds.getX() + (float)sub.bounds.getWidth() * (0.2f + 0.6f * hash(k, 203));
        hit.y = (float)sub.bounds.getY();
        // Where it meets the subject: the top of it in that column.
        const int column = juce::jlimit(0, sub.w - 1, juce::roundToInt(hit.x));
        for (int y = sub.bounds.getY(); y < sub.bounds.getBottom(); ++y)
            if (sub.alphaAt(column, y) > 0.5f) { hit.y = (float)y; break; }
        hits.push_back(hit);
    }
    float flash = 0.0f;
    for (const auto& hit : hits) if (p >= hit.at) flash = juce::jmax(flash, std::exp(-(p - hit.at) / 0.016f));
    const float level = 0.16f + 0.84f * smooth(0.15f, 0.88f, p);
    const float arcs = smooth(0.0f, 0.06f, p) * (1.0f - smooth(0.7f, 0.86f, p));
    const float settle = smooth(0.86f, 0.97f, p);
    const float appear = smooth(0.0f, 0.08f, p);
    const float perimeter = juce::jmax(60.0f * s, pi * 0.5f * (float)(sub.bounds.getWidth() + sub.bounds.getHeight()));
    const float ar = arc.getFloatRed(), ag = arc.getFloatGreen(), ab = arc.getFloatBlue();
    // A bolt's line at a height: down from the top, jagged, meeting its point.
    const auto boltX = [&](const Strike& hit, int k, float y)
    {
        const float rest = juce::jlimit(0.0f, 1.0f, (hit.y - y) / juce::jmax(1.0f, hit.y));
        float wander = 0.0f, amplitude = 60.0f * s, frequency = 1.0f / (90.0f * s);
        for (int octave = 0; octave < 5; ++octave)
        {
            wander += (noise(y * frequency + (float)k * 7.3f, (float)step * 0.0f + (float)octave * 3.1f) - 0.5f) * 2.0f * amplitude;
            amplitude *= 0.5f;
            frequency *= 2.1f;
        }
        return hit.x + wander * rest;
    };
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        const float n = src.a > 0.0f ? -d : od;
        C colour;
        if (src.a > 0.0f)
        {
            // Lit by the strikes: dark and blue between them, white in each flash.
            float r, g, b;
            Subject::straight(src, r, g, b);
            const float l = lumaOf(r, g, b);
            r = r * level + l * 0.3f * (1.0f - level) * 0.6f; g = g * level + l * 0.3f * (1.0f - level) * 0.75f; b = b * level + l * 0.3f * (1.0f - level) * 1.2f;
            const float f = flash * 0.88f;
            r += (juce::jmin(1.0f, 0.75f + ar * 0.25f) - r) * f; g += (juce::jmin(1.0f, 0.75f + ag * 0.25f) - g) * f; b += (juce::jmin(1.0f, 0.75f + ab * 0.25f) - b) * f;
            colour = solid(juce::jmin(1.0f, r), juce::jmin(1.0f, g), juce::jmin(1.0f, b), src.a * appear);
            // The Lichtenberg figures burnt in from each strike: hot, orange, ash.
            const float vs = juce::jmax(6.0f, 46.0f * s);
            const float vein = ridged(fx / vs, fy / vs);
            const float fine = ridged(fx / (vs * 0.45f) + 7.0f, fy / (vs * 0.45f) + 3.0f);
            for (const auto& hit : hits)
            {
                const float age = p - hit.at;
                if (age <= 0.0f) continue;
                const float dist = std::hypot(fx - hit.x, fy - hit.y) * (0.8f + 0.5f * fbm(fx / (50.0f * s), fy / (50.0f * s)));
                const float grown = smooth(0.0f, 0.12f, age) * sub.maxInside * (1.6f + 0.8f * amount);
                if (dist > grown) continue;
                const float figure = juce::jmax(smooth(0.62f, 0.84f, vein), smooth(0.74f, 0.92f, fine) * 0.5f * smooth(0.5f, 0.7f, vein)) * (1.0f - smooth(grown * 0.7f, grown, dist));
                if (figure <= 0.0f) continue;
                const float hot = 1.0f - smooth(0.0f, 0.06f, age), orange = 1.0f - smooth(0.06f, 0.26f, age);
                const float gone = 1.0f - smooth(0.8f, 0.94f, p);
                const float vr = hot * 1.0f + (1.0f - hot) * (orange * burn.getFloatRed() + (1.0f - orange) * 0.2f);
                const float vg = hot * 1.0f + (1.0f - hot) * (orange * burn.getFloatGreen() + (1.0f - orange) * 0.18f);
                const float vb = hot * 1.0f + (1.0f - hot) * (orange * burn.getFloatBlue() + (1.0f - orange) * 0.17f);
                colour = over(solid(juce::jmin(1.0f, vr * (0.7f + 0.3f * ar)), juce::jmin(1.0f, vg * (0.7f + 0.3f * ag)), juce::jmin(1.0f, vb * (0.7f + 0.3f * ab)),
                                    figure * gone * src.a * (0.55f + 0.45f * orange)), colour);
            }
        }
        // Arcs crawling over its edge, flickering on and off in sections.
        if (arcs > 0.0f && std::abs(n) < 26.0f * s)
        {
            const float along = sub.turnAt(x, y) * perimeter;
            float glow = 0.0f, core = 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                const float active = smooth(0.5f - 0.15f * amount, 0.62f - 0.15f * amount, noise(along / (70.0f * s) + (float)step * 0.41f + (float)k * 9.0f, (float)k * 4.0f));
                if (active <= 0.0f) continue;
                const float wobble = (noise(along / (11.0f * s) + (float)k * 13.0f, (float)step * 0.93f) - 0.5f) * 14.0f * s
                                   + (noise(along / (3.5f * s), (float)step * 1.7f + (float)k) - 0.5f) * 4.0f * s;
                const float off = std::abs(n - wobble - 2.0f * s);
                core = juce::jmax(core, (1.0f - smooth(0.4f * s, 1.1f * s, off)) * active);
                glow = juce::jmax(glow, std::exp(-off / (5.0f * s)) * active * 0.55f);
            }
            const float a = juce::jlimit(0.0f, 1.0f, (core + glow) * arcs);
            colour = colour + solid(juce::jmin(1.0f, ar + 0.3f * core), juce::jmin(1.0f, ag + 0.3f * core), juce::jmin(1.0f, ab + 0.3f * core), a) * (1.0f - colour.a * 0.4f);
        }
        // The bolts, while each flashes.
        for (int k = 0; k < (int)hits.size(); ++k)
        {
            const auto& hit = hits[(size_t)k];
            const float age = p - hit.at;
            if (age < 0.0f || age > 0.05f || fy > hit.y + 2.0f * s) continue;
            const float strength = std::exp(-age / 0.016f);
            const float off = std::abs(fx - boltX(hit, k, fy));
            float a = (1.0f - smooth(1.0f * s, 2.4f * s, off)) + std::exp(-off / (9.0f * s)) * 0.5f;
            // Two branches off it.
            for (int branch = 0; branch < 2; ++branch)
            {
                const float from = hit.y * (0.25f + 0.35f * hash(k, 211 + branch));
                if (fy < from || fy > from + hit.y * 0.3f) continue;
                const float slope = (hash(k, 221 + branch) - 0.5f) * 1.6f;
                const float bx = boltX(hit, k, from) + (fy - from) * slope + (noise(fy / (14.0f * s), (float)(k * 5 + branch)) - 0.5f) * 14.0f * s;
                const float fade = 1.0f - (fy - from) / (hit.y * 0.3f);
                const float boff = std::abs(fx - bx);
                a = juce::jmax(a, ((1.0f - smooth(0.6f * s, 1.6f * s, boff)) + std::exp(-boff / (6.0f * s)) * 0.35f) * fade);
            }
            a = juce::jlimit(0.0f, 1.0f, a * strength);
            if (a > 0.0f) colour = colour + solid(juce::jmin(1.0f, 0.85f + ar * 0.15f), juce::jmin(1.0f, 0.85f + ag * 0.15f), 1.0f, a) * (1.0f - colour.a * 0.3f);
        }
        colour.r = juce::jmin(colour.r, 1.0f); colour.g = juce::jmin(colour.g, 1.0f); colour.b = juce::jmin(colour.b, 1.0f);
        colour.a = juce::jlimit(0.0f, 1.0f, juce::jmax(colour.a, juce::jmax(colour.r, juce::jmax(colour.g, colour.b))));
        return mix(colour, src, settle);
    });
}

// --- Frost bloom -------------------------------------------------------------------------------------------------

juce::Image frost(const Subject& sub, float p, float amount, double time, int threads)
{
    // Ice crystals branch in from its edges (feathery dendrites ahead of the
    // freezing front) until it is a frosted pane, glinting; then it thaws
    // from the inside out, wet at the thaw's edge, beads of meltwater
    // running down it.
    const auto ice = colourOf(0);
    const float s = sub.s;
    const float t = (float)time;
    const float scale = (20.0f - 8.0f * amount) * s;
    const float freeze = smooth(0.0f, 0.5f, p) * (sub.maxInside + 24.0f * s);
    const float branch = (26.0f + 40.0f * amount) * s;
    const float thaw = smooth(0.52f, 0.92f, p);
    const float thawFront = (1.0f - thaw) * (sub.maxInside + 16.0f * s);
    const float beads = smooth(0.55f, 0.65f, p) * (1.0f - smooth(0.88f, 0.97f, p));
    const float top = (float)sub.bounds.getY(), tall = juce::jmax(1.0f, (float)sub.bounds.getHeight());
    const float ir = ice.getFloatRed(), ig = ice.getFloatGreen(), ib = ice.getFloatBlue();
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        if (src.a <= 0.0f) return C {};
        const float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        const float d = sub.insideAt(x, y);
        // The crystals: a vein field, and six-way feathers along it.
        const float veins = ridged(fx / scale, fy / scale);
        float feather = 0.0f;
        for (int k = 0; k < 3; ++k)
        {
            const float angle = (float)k * pi / 3.0f + 0.3f;
            const float u = (fx * std::cos(angle) + fy * std::sin(angle)) / (3.2f * s) + noise(fx / (30.0f * s), fy / (30.0f * s) + (float)k) * 4.0f;
            feather = juce::jmax(feather, smooth(0.86f, 0.98f, 1.0f - std::abs(std::sin(u))) * smooth(0.45f, 0.75f, veins));
        }
        const float crystal = juce::jmax(smooth(0.7f, 0.9f, veins), feather * 0.8f);
        const float reach = freeze + (veins - 0.55f) * branch;
        const float frozen = 1.0f - smooth(reach - 4.0f * s, reach, d);
        const float tips = (1.0f - smooth(reach, reach + branch * 0.6f, d)) * crystal * (frozen < 1.0f ? 1.0f : 0.0f);
        const float iced = juce::jmax(frozen, tips);
        if (iced <= 0.0f) return C {};
        // Frosted: the picture blurred, milky, tinted with the ice.
        float r = 0.0f, g = 0.0f, b = 0.0f;
        {
            const float o = 3.0f * s;
            const C taps[5] { src, sub.at(x - (int)o, y), sub.at(x + (int)o, y), sub.at(x, y - (int)o), sub.at(x, y + (int)o) };
            for (const auto& tap : taps) { const C c = straightOf(tap.a > 0.0f ? tap : src); r += c.r * 0.2f; g += c.g * 0.2f; b += c.b * 0.2f; }
        }
        const float milk = 0.5f + 0.15f * fbm(fx / (16.0f * s), fy / (16.0f * s));
        r = r * (1.0f - milk) + ir * milk; g = g * (1.0f - milk) + ig * milk; b = b * (1.0f - milk) + ib * milk;
        const float white = crystal * (0.55f + 0.45f * tips);
        r += (1.0f - r) * white * 0.8f; g += (1.0f - g) * white * 0.8f; b += (1.0f - b) * white * 0.85f;
        // Glints that twinkle.
        {
            const float cell = 7.0f * s;
            const int ci = (int)std::floor(fx / cell), cj = (int)std::floor(fy / cell);
            if (hash(ci * 3 + 1, cj * 5 + 2) > 0.94f)
            {
                const float tw = std::sin(t * 7.0f + hash(ci, cj) * 40.0f);
                if (tw > 0.4f)
                {
                    const float dx = std::abs(fx - ((float)ci + 0.5f) * cell), dy = std::abs(fy - ((float)cj + 0.5f) * cell);
                    const float arm = (2.0f + 3.0f * (tw - 0.4f)) * s;
                    const float star = juce::jmax((1.0f - smooth(0.0f, 0.6f * s, dx)) * (1.0f - smooth(0.0f, arm, dy)),
                                                  (1.0f - smooth(0.0f, 0.6f * s, dy)) * (1.0f - smooth(0.0f, arm, dx)));
                    r += (1.0f - r) * star; g += (1.0f - g) * star; b += (1.0f - b) * star;
                }
            }
        }
        C colour = solid(juce::jmin(1.0f, r), juce::jmin(1.0f, g), juce::jmin(1.0f, b), src.a * iced);
        // Thawing from the inside out, wet at its edge.
        if (thaw > 0.0f)
        {
            const float edge = thawFront + (fbm(fx / (26.0f * s), fy / (26.0f * s)) - 0.5f) * 22.0f * s;
            const float thawed = smooth(edge - 3.0f * s, edge + 3.0f * s, d);
            const float wet = (1.0f - smooth(0.0f, 6.0f * s, std::abs(d - edge))) * (1.0f - thaw * thaw);
            const C clear = over(solid(1.0f, 1.0f, 1.0f, wet * 0.35f), src);
            colour = mix(colour, clear, juce::jmax(thawed, thaw >= 1.0f ? 1.0f : 0.0f));
        }
        // Beads of meltwater running down.
        if (beads > 0.0f)
        {
            const float lane = 9.0f * s;
            const int column = (int)std::floor(fx / lane);
            if (hash(column, 301) > 0.55f)
            {
                const float centre = ((float)column + 0.5f) * lane + (noise(fy / (20.0f * s), (float)column) - 0.5f) * 3.0f * s;
                const float headY = top + (hash(column, 303) * 0.3f + smooth(0.55f, 0.95f, p) * (0.9f + 0.4f * hash(column, 305))) * tall;
                const float dx = fx - centre, dy = fy - headY;
                const float radius = (1.8f + 1.4f * hash(column, 307)) * s;
                const float bead = 1.0f - smooth(radius * 0.8f, radius, std::hypot(dx, dy * 0.8f));
                const float trail = dy < 0.0f && dy > -tall * 0.25f ? (1.0f - smooth(0.3f * s, 0.9f * s, std::abs(dx))) * (1.0f + dy / (tall * 0.25f)) * 0.5f : 0.0f;
                const float water = juce::jmax(bead, trail) * beads;
                if (water > 0.0f)
                {
                    // Seen through the bead: the picture bent, a highlight on its top.
                    const C bent = sub.sampleAt(fx - dx * 1.4f, fy - dy * 1.4f);
                    const float spot = (1.0f - smooth(0.0f, radius * 0.45f, std::hypot(dx + radius * 0.3f, dy + radius * 0.35f))) * bead;
                    colour = mix(colour, over(solid(1.0f, 1.0f, 1.0f, spot * 0.9f), bent.a > 0.0f ? bent : colour), water);
                }
            }
        }
        return colour;
    });
}

// --- Liquid chrome -----------------------------------------------------------------------------------------------

juce::Image chrome(const Subject& sub, float p, float amount, double time, int threads)
{
    // A pool of mercury spreads at its feet and rises up it, a wavering
    // front with blobs fusing ahead of it; the mirror surface reflects a
    // warped studio and its own picture, ripples running across from where
    // drops land; then the chrome turns into its skin and colour, top down.
    const auto tint = colourOf(0);
    const float s = sub.s;
    const float t = (float)time;
    const float top = (float)sub.bounds.getY(), bottom = (float)sub.bounds.getBottom(), tall = juce::jmax(1.0f, (float)sub.bounds.getHeight());
    const float rise = smooth(0.06f, 0.62f, p);
    const float pool = smooth(0.0f, 0.14f, p) * (1.0f - smooth(0.58f, 0.78f, p));
    const float skin = smooth(0.66f, 0.95f, p);
    const float ripples = (0.4f + 0.6f * amount) * (1.0f - smooth(0.8f, 0.96f, p));
    struct Blob { float x, y, r; };
    Blob blobs[7];
    for (int k = 0; k < 7; ++k)
    {
        const float head = 0.05f + 0.25f * hash(k, 401);
        blobs[k].x = (float)sub.bounds.getX() + (float)sub.bounds.getWidth() * (0.15f + 0.7f * hash(k, 403));
        blobs[k].y = bottom - juce::jmin(1.15f, rise * 1.1f + head * rise) * tall;
        blobs[k].r = (10.0f + 14.0f * hash(k, 405)) * s * smooth(0.05f, 0.2f, p);
    }
    struct Impact { float x, y, at; };
    Impact impacts[4];
    for (int k = 0; k < 4; ++k)
        impacts[k] = { (float)sub.bounds.getX() + (float)sub.bounds.getWidth() * (0.2f + 0.6f * hash(k, 411)),
                       top + tall * (0.2f + 0.6f * hash(k, 413)), 0.25f + 0.4f * (float)k / 4.0f };
    const float tr = tint.getFloatRed(), tg = tint.getFloatGreen(), tb = tint.getFloatBlue();
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        // The pool at its feet (past its mask).
        C colour;
        if (pool > 0.0f)
        {
            const float rx = (float)sub.bounds.getWidth() * (0.35f + 0.25f * smooth(0.0f, 0.3f, p)), ry = 9.0f * s + (float)sub.bounds.getWidth() * 0.035f;
            const float e = std::hypot((fx - sub.cx) / rx, (fy - bottom) / ry) + (noise(fx / (18.0f * s), t) - 0.5f) * 0.12f;
            if (e < 1.0f)
            {
                const float shine = 0.25f + 0.6f * std::pow(juce::jmax(0.0f, 1.0f - std::abs((fy - bottom) / ry + 0.3f) * 2.0f), 3.0f);
                colour = solid(juce::jmin(1.0f, tr * shine + 0.05f), juce::jmin(1.0f, tg * shine + 0.05f), juce::jmin(1.0f, tb * shine + 0.07f), pool * smooth(1.0f, 0.9f, e));
            }
        }
        if (src.a <= 0.0f) return colour;
        // The chrome: below its front, or in a blob.
        const float front = bottom - rise * (tall + 24.0f * s) + std::sin(fx / (24.0f * s) + t * 3.0f) * 5.0f * s + (noise(fx / (40.0f * s), t * 0.7f) - 0.5f) * 14.0f * s;
        float field = 0.0f;
        for (const auto& blob : blobs) field += blob.r * blob.r / juce::jmax(1.0f, (fx - blob.x) * (fx - blob.x) + (fy - blob.y) * (fy - blob.y));
        const float wet = juce::jmax(smooth(front - 1.5f * s, front + 1.5f * s, fy), smooth(0.9f, 1.1f, field));
        if (wet <= 0.0f) return colour;
        // Its surface: domed in from its edge, rippled.
        const float d = sub.insideAt(x, y);
        const float gx = sub.insideAt(x + 1, y) - sub.insideAt(x - 1, y), gy = sub.insideAt(x, y + 1) - sub.insideAt(x, y - 1);
        const float slope = 1.6f * (1.0f - std::sqrt(juce::jlimit(0.0f, 1.0f, d / (24.0f * s))));
        float nx = -gx * 0.5f * slope, ny = -gy * 0.5f * slope;
        for (const auto& impact : impacts)
        {
            const float age = p - impact.at;
            if (age <= 0.0f) continue;
            const float dx = fx - impact.x, dy = fy - impact.y, dist = std::hypot(dx, dy) + 1.0e-3f;
            const float w = std::cos(dist / juce::jmax(2.5f, 9.0f * s) - age * 60.0f) * std::exp(-dist / (90.0f * s)) * std::exp(-age * 7.0f) * ripples * 0.45f;
            nx += dx / dist * w; ny += dy / dist * w;
        }
        nx += std::sin(fy / juce::jmax(3.0f, 12.0f * s) + t * 5.0f) * 0.06f * ripples;
        const float nl = std::sqrt(nx * nx + ny * ny + 1.0f);
        nx /= nl; ny /= nl;
        const float nz = 1.0f / nl;
        // A studio in the mirror: bright sky above, a dark horizon, a warm floor.
        float env;
        const float vy = ny * 1.6f + (fy - top) / tall * 0.5f - 0.25f;
        if (vy < -0.1f) env = 0.75f + 0.25f * smooth(-0.1f, -0.7f, vy);
        else if (vy < 0.08f) env = 0.06f;
        else env = 0.32f + 0.12f * smooth(0.08f, 0.6f, vy);
        env += 0.5f * smooth(0.55f, 0.62f, nx) * (1.0f - smooth(0.7f, 0.78f, nx)); // A softbox at the side.
        // Tall studio panels, bent by the surface.
        const float panel = (fx - sub.cx) / juce::jmax(1.0f, (float)sub.bounds.getWidth() * 0.75f) + nx * 0.9f + 0.35f;
        const float band = panel - std::floor(panel);
        env = env * 0.7f + 0.55f * smooth(0.05f, 0.2f, band) * (1.0f - smooth(0.32f, 0.5f, band)) - 0.08f * smooth(0.6f, 0.85f, band);
        // And its own picture, warped and flipped.
        const C seen = sub.sampleAt(fx + nx * 40.0f * s, (2.0f * sub.cy - fy) + ny * 40.0f * s);
        const float seenL = seen.a > 0.0f ? Subject::luma(seen) : env;
        const float hx = -0.4f, hy = -0.6f, hz = 1.7f, hl = std::sqrt(hx * hx + hy * hy + hz * hz);
        const float spec = std::pow(juce::jmax(0.0f, (nx * hx + ny * hy + nz * hz) / hl), 90.0f);
        const float fresnel = std::pow(1.0f - nz, 2.0f) * 0.45f;
        float v = env * 0.7f + seenL * 0.38f + spec + fresnel;
        v = smooth(0.05f, 0.95f, v) * 1.05f;
        C metal = solid(juce::jmin(1.0f, v * tr), juce::jmin(1.0f, v * tg), juce::jmin(1.0f, v * tb * 1.03f), src.a * wet);
        // Into skin, from the top down.
        const float value = (fy - top) / tall + (fbm(fx / (40.0f * s), fy / (40.0f * s)) - 0.5f) * 0.3f;
        const float turned = 1.0f - smooth(skin * 1.35f - 0.12f, skin * 1.35f - 0.05f, value);
        metal = mix(metal, src, skin >= 1.0f ? 1.0f : turned);
        return over(metal, colour);
    });
}

// --- Thermal bloom -----------------------------------------------------------------------------------------------

juce::Image thermal(const Subject& sub, float p, float amount, double time, int threads)
{
    // Through a heat camera: heat spreads from its core outward in an iron
    // palette, a cool halo around it, the air shimmering, sensor grain and
    // fixed-pattern stripes, a spot meter's brackets locked on its hottest
    // point with a seven-segment readout, a scale bar; then the false colour
    // fades into the picture.
    const auto hottest = colourOf(0), coldest = colourOf(1);
    const float s = sub.s;
    const float t = (float)time;
    const int step = (int)std::floor(time * 30.0);
    const float spread = smooth(0.04f, 0.6f, p) * 1.25f;
    const float appear = smooth(0.0f, 0.08f, p);
    const float real = smooth(0.68f, 0.96f, p);
    const float hud = smooth(0.08f, 0.16f, p) * (1.0f - smooth(0.7f, 0.84f, p)) * (0.82f + 0.18f * hash(step, 501));
    // The hottest point (bright and deep inside).
    float best = -1.0f, spotX = sub.cx, spotY = sub.cy;
    for (int y = sub.bounds.getY(); y < sub.bounds.getBottom(); y += 6)
        for (int x = sub.bounds.getX(); x < sub.bounds.getRight(); x += 6)
        {
            const C c = sub.at(x, y);
            if (c.a < 0.5f) continue;
            const float score = Subject::luma(c) * 0.6f + sub.insideAt(x, y) / sub.maxInside * 0.4f;
            if (score > best) { best = score; spotX = (float)x; spotY = (float)y; }
        }
    struct Stop { float at, r, g, b; };
    const Stop stops[6] { { 0.0f, coldest.getFloatRed(), coldest.getFloatGreen(), coldest.getFloatBlue() }, { 0.25f, 0.32f, 0.02f, 0.56f },
                          { 0.45f, 0.84f, 0.08f, 0.36f }, { 0.65f, 1.0f, 0.44f, 0.0f }, { 0.83f, 1.0f, 0.82f, 0.16f },
                          { 1.0f, hottest.getFloatRed(), hottest.getFloatGreen(), hottest.getFloatBlue() } };
    const auto iron = [&](float v, float& r, float& g, float& b)
    {
        v = juce::jlimit(0.0f, 1.0f, v);
        for (int k = 1; k < 6; ++k)
            if (v <= stops[k].at)
            {
                const float u = (v - stops[k - 1].at) / (stops[k].at - stops[k - 1].at);
                r = stops[k - 1].r + (stops[k].r - stops[k - 1].r) * u;
                g = stops[k - 1].g + (stops[k].g - stops[k - 1].g) * u;
                b = stops[k - 1].b + (stops[k].b - stops[k - 1].b) * u;
                return;
            }
        r = stops[5].r; g = stops[5].g; b = stops[5].b;
    };
    // A seven-segment digit's lit segments (a b c d e f g).
    static constexpr int segments[10] { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
    const auto segmentAt = [&](int digit, float u, float v, float w, float h, float th)
    {
        const int lit = segments[juce::jlimit(0, 9, digit)];
        const auto bar = [&](float x0, float y0, float x1, float y1) { return u >= x0 && u <= x1 && v >= y0 && v <= y1; };
        const bool on = ((lit & 1) && bar(th, 0, w - th, th)) || ((lit & 2) && bar(w - th, th, w, h * 0.5f)) || ((lit & 4) && bar(w - th, h * 0.5f, w, h - th))
                     || ((lit & 8) && bar(th, h - th, w - th, h)) || ((lit & 16) && bar(0, h * 0.5f, th, h - th)) || ((lit & 32) && bar(0, th, th, h * 0.5f))
                     || ((lit & 64) && bar(th, h * 0.5f - th * 0.5f, w - th, h * 0.5f + th * 0.5f));
        return on ? 1.0f : 0.0f;
    };
    const int reading = 340 + (int)(60.0f * spread) + (int)(hash(step / 6, 503) * 4.0f);
    const auto b = sub.bounds.toFloat();
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        const float d = sub.insideAt(x, y), od = sub.outsideAt(x, y);
        C colour;
        const float grain = (hash((int)(fx / (1.5f * s)) + step * 7919, (int)(fy / (1.5f * s)) + step * 6151) - 0.5f) * 0.14f * (0.4f + amount);
        const float stripes = (hash((int)(fx / (2.0f * s)), 509) - 0.5f) * 0.05f * amount;
        if (src.a > 0.0f)
        {
            // The air shimmers over it.
            const float haze = (noise(fx / (9.0f * s), fy / (9.0f * s) - t * 3.0f) - 0.5f) * 3.0f * s * spread;
            float lsum = 0.0f;
            const float o = 4.0f * s;
            for (const auto& off : { juce::Point<float>(0, 0), { o, 0 }, { -o, 0 }, { 0, o }, { 0, -o } })
            {
                const C c = sub.sampleAt(fx + haze + off.x, fy + off.y);
                lsum += (c.a > 0.0f ? Subject::luma(c) : 0.2f) * 0.2f;
            }
            const float core = d / sub.maxInside;
            const float warm = smooth(1.0f - spread - 0.2f, 1.0f - spread, core);
            float heat = (0.22f + 0.62f * lsum + 0.32f * core) * (0.3f + 0.7f * warm) * (0.82f + 0.18f * smooth(0.0f, 10.0f * s, d));
            heat += grain + stripes;
            float r, g, bl;
            iron(heat, r, g, bl);
            colour = solid(r, g, bl, src.a * appear);
        }
        else if (od < 40.0f * s)
        {
            // A cool halo of warm air around it.
            const float heat = 0.2f * std::exp(-od / (12.0f * s)) * juce::jmin(1.0f, spread) + grain * 0.5f;
            float r, g, bl;
            iron(heat, r, g, bl);
            colour = solid(r, g, bl, std::exp(-od / (14.0f * s)) * 0.75f * appear * (1.0f - real));
        }
        if (src.a > 0.0f) colour = mix(colour, src, real);
        // The camera's marks over it.
        if (hud > 0.01f)
        {
            float mark = 0.0f;
            const float m = juce::jmax(1.0f, s); // (Marks never smaller than a screen's.)
            const float th = 1.2f * m;
            // The spot meter: brackets round the hottest point, a cross at it.
            const float half = 20.0f * m, arm = 8.0f * m;
            const float dx = std::abs(fx - spotX), dy = std::abs(fy - spotY);
            if ((dx > half - th && dx < half && dy < half && dy > half - arm) || (dy > half - th && dy < half && dx < half && dx > half - arm)) mark = 1.0f;
            if ((dx < th * 0.5f && dy > 3.0f * m && dy < 9.0f * m) || (dy < th * 0.5f && dx > 3.0f * m && dx < 9.0f * m)) mark = 1.0f;
            // Its reading, beside it: three digits and a point.
            const float gw = 6.0f * m, gh = 10.0f * m, gap = 2.5f * m;
            const float rx = fx - (spotX + half + 5.0f * m), ry = fy - (spotY - half);
            if (rx >= 0.0f && ry >= 0.0f && ry <= gh && rx < 3.0f * (gw + gap) + 3.0f * m)
            {
                const int digits[3] { reading / 100 % 10, reading / 10 % 10, reading % 10 };
                float u = rx;
                for (int k = 0; k < 3; ++k)
                {
                    if (k == 2) { if (u >= 0.0f && u < 2.0f * m && ry > gh - 2.0f * m) mark = 1.0f; u -= 3.0f * m; }
                    if (u >= 0.0f && u < gw) mark = juce::jmax(mark, segmentAt(digits[k], u, ry, gw, gh, th));
                    u -= gw + gap;
                }
            }
            // The frame's corners round it, and the scale bar at its side.
            const auto frame = b.expanded(12.0f * s);
            // (Inside the frame only: each corner's two arms point in.)
            if (frame.expanded(th).contains(fx, fy))
            {
                const float fx0 = fx - frame.getX(), fx1 = frame.getRight() - fx, fy0 = fy - frame.getY(), fy1 = frame.getBottom() - fy;
                const float cornerArm = 18.0f * m;
                const float nearX = juce::jmin(fx0, fx1), nearY = juce::jmin(fy0, fy1);
                if ((std::abs(nearX) < th && nearY < cornerArm) || (std::abs(nearY) < th && nearX < cornerArm)) mark = 1.0f;
            }
            const float barX = frame.getX() - 14.0f * m;
            C barColour;
            if (fx > barX && fx < barX + 6.0f * m && fy > frame.getY() && fy < frame.getBottom())
            {
                float r, g, bl;
                iron(1.0f - (fy - frame.getY()) / frame.getHeight(), r, g, bl);
                barColour = solid(r, g, bl, hud);
            }
            if (fx > barX - 4.0f * m && fx < barX && fy > frame.getY() && fy < frame.getBottom() && std::fmod(fy - frame.getY(), frame.getHeight() / 8.0f) < th) mark = 1.0f;
            colour = over(barColour, colour);
            colour = over(solid(0.6f + 0.4f * hottest.getFloatRed(), 0.6f + 0.4f * hottest.getFloatGreen(), 0.6f + 0.4f * hottest.getFloatBlue(), mark * hud), colour);
        }
        return colour;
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
        case TransitionKind::ransom: case TransitionKind::blueprint: case TransitionKind::ferrofluid: case TransitionKind::shatter:
        case TransitionKind::vhs: case TransitionKind::marbling: case TransitionKind::lightning: case TransitionKind::frost:
        case TransitionKind::chrome: case TransitionKind::thermal:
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
        case TransitionKind::ransom: case TransitionKind::blueprint: case TransitionKind::ferrofluid: case TransitionKind::shatter:
        case TransitionKind::lightning: case TransitionKind::chrome: case TransitionKind::thermal:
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
        case TransitionKind::ransom: return ransom(sub, p, a, time, threads);
        case TransitionKind::blueprint: return blueprint(sub, p, a, direction, threads);
        case TransitionKind::ferrofluid: return ferrofluid(sub, p, a, time, threads);
        case TransitionKind::shatter: return shatter(sub, subject, p, a, threads);
        case TransitionKind::vhs: return vhs(sub, p, a, time, threads);
        case TransitionKind::marbling: return marbling(sub, p, a, direction, threads);
        case TransitionKind::lightning: return lightning(sub, p, a, time, threads);
        case TransitionKind::frost: return frost(sub, p, a, time, threads);
        case TransitionKind::chrome: return chrome(sub, p, a, time, threads);
        case TransitionKind::thermal: return thermal(sub, p, a, time, threads);
        default: return subject.createCopy();
    }
}
}
