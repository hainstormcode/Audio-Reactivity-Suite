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
        colour = mix(colour, solid(0.93f, 0.93f, 0.9f, src.a * juce::jmax(filled, dust)), dust * grain);
        const C chalkLine = solid(0.95f, 0.95f, 0.92f, juce::jlimit(0.0f, 1.0f, rim) * src.a);
        return over(chalkLine, colour);
    });
}

// --- Thermal cool-down ------------------------------------------------------------------------------------

C iron(float heat, float alpha)
{
    // Black, indigo, magenta, red, amber, white.
    static const float stops[6][3] { { 0.0f, 0.0f, 0.0f }, { 0.14f, 0.0f, 0.4f }, { 0.65f, 0.0f, 0.58f },
                                     { 0.93f, 0.25f, 0.08f }, { 1.0f, 0.72f, 0.0f }, { 1.0f, 1.0f, 0.88f } };
    const float t = juce::jlimit(0.0f, 0.999f, heat) * 5.0f;
    const int i = (int)t;
    const float k = t - (float)i;
    return solid(stops[i][0] + (stops[i + 1][0] - stops[i][0]) * k, stops[i][1] + (stops[i + 1][1] - stops[i][1]) * k,
                 stops[i][2] + (stops[i + 1][2] - stops[i][2]) * k, alpha);
}

juce::Image thermal(const Subject& sub, float p, float amount, double time, int threads)
{
    const float s = sub.s;
    const float appear = smooth(0.0f, 0.3f, p);
    const float gain = 0.55f + 0.45f * smooth(0.0f, 0.4f, p);
    const float front = smooth(0.42f, 0.95f, p) * (sub.maxInside + 8.0f * s);
    const float shimmer = 2.5f * s * (0.3f + amount) * (1.0f - smooth(0.45f, 1.0f, p));
    const float halo = (1.0f - smooth(0.4f, 0.85f, p)) * appear;
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        const float wobble = std::sin((float)y * 0.09f / s + (float)time * 11.0f + noise((float)y * 0.02f / s, (float)time) * 3.0f);
        const int sx = x + juce::roundToInt(shimmer * wobble);
        const C seen = sub.at(sx, y);
        const float d = sub.insideAt(sx, y);
        const float core = smooth(0.0f, sub.maxInside * 0.6f, d);
        const float heat = juce::jlimit(0.0f, 1.0f, (0.18f + 0.62f * Subject::luma(seen) + 0.25f * core) * gain);
        const float scan = 0.9f + 0.1f * (float)((int)((float)y / (2.0f * s)) % 2);
        C camera = iron(heat, seen.a * appear) * scan;
        camera.a = seen.a * appear;
        // A heat halo around it.
        if (seen.a < 1.0f && halo > 0.0f)
        {
            const float glow = std::exp(-sub.outsideAt(x, y) / (7.0f * s)) * 0.45f * halo;
            camera = over(camera, iron(0.5f, glow));
        }
        // Cooled from its edges inward into its colours.
        const float cooled = src.a > 0.0f ? 1.0f - smooth(front - 7.0f * s, front, sub.insideAt(x, y)) : 0.0f;
        return mix(camera, src, cooled);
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
    const Ink inks[3] { { 1.0f, 0.86f, 0.05f, 0.0f, 0.5f, 0.9f }, { 0.93f, 0.1f, 0.52f, 75.0f, 1.0f, -0.6f },
                        { 0.05f, 0.62f, 0.86f, 15.0f, -0.8f, 0.5f } };
    float pulled[3];
    for (int k = 0; k < 3; ++k) pulled[k] = smooth(0.12f + (float)k * 0.2f, 0.38f + (float)k * 0.2f, p);
    return perPixel(sub, threads, [&](int x, int y)
    {
        const C src = sub.at(x, y);
        float r = 0.96f, g = 0.94f, b = 0.88f; // The paper.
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
            const float coverage = std::pow(juce::jlimit(0.0f, 1.0f, k == 0 ? 1.0f - sb : k == 1 ? 1.0f - sg : 1.0f - sr), 0.9f);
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
        float pr = 0.97f, pg = 0.96f, pb = 0.93f;
        pr += (poster(r) - pr) * hatch; pg += (poster(g) - pg) * hatch; pb += (poster(b) - pb) * hatch;
        C drawing = solid(pr, pg, pb, src.a * paperIn);
        drawing = mix(drawing, src, photo);
        return over(solid(0.16f, 0.16f, 0.19f, juce::jlimit(0.0f, 1.0f, graphite)), drawing);
    });
}

// --- Shard reassembly ----------------------------------------------------------------------------------------

juce::Image shards(const Subject& sub, float p, float amount, float direction)
{
    const float s = sub.s;
    const float cellSize = juce::jmax(6.0f, (float)sub.h / (5.0f + 9.0f * amount));
    const auto area = sub.bounds.expanded(juce::roundToInt(cellSize));
    const int columns = juce::jmax(1, (int)std::ceil((float)area.getWidth() / cellSize));
    const int rows = juce::jmax(1, (int)std::ceil((float)area.getHeight() / cellSize));
    const auto seedOf = [&](int i, int j)
    {
        return juce::Point<float>((float)area.getX() + ((float)i + 0.15f + 0.7f * hash(i, j * 31 + 7)) * cellSize,
                                  (float)area.getY() + ((float)j + 0.15f + 0.7f * hash(i * 17 + 3, j)) * cellSize);
    };
    // Each pixel's shard: its nearest seed.
    const int count = columns * rows;
    std::vector<int> label((size_t)sub.w * (size_t)sub.h, -1);
    std::vector<juce::Rectangle<int>> box((size_t)count);
    for (int y = sub.bounds.getY(); y < sub.bounds.getBottom(); ++y)
        for (int x = sub.bounds.getX(); x < sub.bounds.getRight(); ++x)
        {
            if (sub.pixels[(size_t)y * (size_t)sub.w + (size_t)x].getAlpha() == 0) continue;
            const int ci = juce::jlimit(0, columns - 1, (int)(((float)x - (float)area.getX()) / cellSize));
            const int cj = juce::jlimit(0, rows - 1, (int)(((float)y - (float)area.getY()) / cellSize));
            float best = 1.0e30f;
            int chosen = -1;
            for (int j = juce::jmax(0, cj - 1); j <= juce::jmin(rows - 1, cj + 1); ++j)
                for (int i = juce::jmax(0, ci - 1); i <= juce::jmin(columns - 1, ci + 1); ++i)
                {
                    const auto seed = seedOf(i, j);
                    const float d = (seed.x - (float)x) * (seed.x - (float)x) + (seed.y - (float)y) * (seed.y - (float)y);
                    if (d < best) { best = d; chosen = j * columns + i; }
                }
            label[(size_t)y * (size_t)sub.w + (size_t)x] = chosen;
            auto& b = box[(size_t)chosen];
            b = b.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : b.getUnion({ x, y, 1, 1 });
        }
    const float ux = std::cos(juce::degreesToRadians(direction)), uy = std::sin(juce::degreesToRadians(direction));
    const float seams = smooth(0.8f, 0.88f, p) * (1.0f - smooth(0.9f, 1.0f, p));
    auto result = blank(sub.w, sub.h);
    juce::Graphics g(result);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    for (int k = 0; k < count; ++k)
    {
        const auto& b = box[(size_t)k];
        if (b.isEmpty()) continue;
        const auto seed = seedOf(k % columns, k / columns);
        // Those on the side it comes from land first.
        const float start = 0.5f * sub.along(seed.x, seed.y, ux, uy) + 0.06f * hash(k, 91);
        const float e = smooth(start, start + 0.42f, p);
        if (e <= 0.0f) continue;
        juce::Image piece(juce::Image::ARGB, b.getWidth(), b.getHeight(), true, RenderKit::LayerImageType());
        juce::Image edges(juce::Image::ARGB, b.getWidth(), b.getHeight(), true, RenderKit::LayerImageType());
        {
            juce::Image::BitmapData pieceData(piece, juce::Image::BitmapData::writeOnly);
            juce::Image::BitmapData edgeData(edges, juce::Image::BitmapData::writeOnly);
            for (int y = b.getY(); y < b.getBottom(); ++y)
                for (int x = b.getX(); x < b.getRight(); ++x)
                {
                    const size_t i = (size_t)y * (size_t)sub.w + (size_t)x;
                    if (label[i] != k) continue;
                    reinterpret_cast<juce::PixelARGB*>(pieceData.getPixelPointer(x - b.getX(), y - b.getY()))->set(sub.pixels[i]);
                    const bool seam = x + 1 >= sub.w || y + 1 >= sub.h || label[i + 1] != k || label[i + (size_t)sub.w] != k
                                   || x == 0 || y == 0 || label[i - 1] != k || label[i - (size_t)sub.w] != k;
                    if (seam) reinterpret_cast<juce::PixelARGB*>(edgeData.getPixelPointer(x - b.getX(), y - b.getY()))->setARGB(255, 255, 255, 255);
                }
        }
        // In flight: from beyond the way it comes, scattered across it, tumbling.
        const float away = 1.0f - e;
        const float far = ((float)sub.w * 0.55f + hash(k, 5) * (float)sub.w * 0.35f) * away * away;
        const float side = (hash(k, 11) - 0.5f) * (float)sub.h * 0.5f * away * away;
        const float turn = (hash(k, 13) - 0.5f) * 5.0f * away * away;
        const float dx = -ux * far - uy * side, dy = -uy * far + ux * side;
        if (e >= 0.999f)
            g.drawImageAt(piece, b.getX(), b.getY());
        else
        {
            g.setOpacity(smooth(0.0f, 0.3f, e));
            g.drawImageTransformed(piece, juce::AffineTransform::rotation(turn, seed.x - (float)b.getX(), seed.y - (float)b.getY())
                                              .translated((float)b.getX() + dx, (float)b.getY() + dy));
            g.setOpacity(1.0f);
        }
        // Its seams flash as it lands, and all of them once more before they heal.
        const float flash = juce::jmax(e > 0.85f ? std::sin(pi * juce::jlimit(0.0f, 1.0f, (e - 0.85f) / 0.15f)) : 0.0f, seams);
        if (flash > 0.01f && e >= 0.999f)
        {
            g.setOpacity(flash * 0.75f);
            g.drawImageAt(edges, b.getX(), b.getY());
            g.setOpacity(1.0f);
        }
    }
    juce::ignoreUnused(s);
    return result;
}

// --- Smoke conjuring ---------------------------------------------------------------------------------------

juce::Image smoke(const Subject& sub, float p, float amount, double time, int threads)
{
    const float s = sub.s;
    const float threshold = 1.35f - 1.75f * smooth(0.05f, 0.9f, p);
    const float wisps = smooth(0.0f, 0.2f, p) * (1.0f - smooth(0.68f, 1.0f, p));
    const float settle = smooth(0.92f, 1.0f, p);
    const float reach = (40.0f + 60.0f * amount) * s;
    const float greyR = sub.meanR * 0.3f + 0.55f, greyG = sub.meanG * 0.3f + 0.55f, greyB = sub.meanB * 0.3f + 0.58f;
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
    const auto tube = juce::Colour::fromHSV(sub.hue, 0.75f, 1.0f, 1.0f);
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
        const C leadLine = solid(0.08f, 0.07f, 0.06f, came * src.a * leadIn * leadOut);
        return mix(over(leadLine, glass), src, smooth(0.97f, 1.0f, p));
    });
}

// --- Chronophotograph ---------------------------------------------------------------------------------------

juce::Image chrono(const Subject& sub, const juce::Image& subject, float p, float amount, float direction, double time, int threads)
{
    // The sepia print of it, grained.
    const int grainStep = (int)std::floor(time * 24.0);
    const auto sepia = perPixel(sub, threads, [&](int x, int y)
    {
        const C c = sub.at(x, y);
        if (c.a <= 0.0f) return C {};
        const float l = Subject::luma(c) * (0.92f + 0.16f * hash(x + grainStep * 131, y));
        return solid(juce::jmin(1.0f, l * 1.07f + 0.05f), juce::jmin(1.0f, l * 0.86f + 0.03f), juce::jmin(1.0f, l * 0.62f), c.a);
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
}

bool handles(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::chalk: case TransitionKind::thermal: case TransitionKind::silkscreen: case TransitionKind::rotoscope:
        case TransitionKind::shards: case TransitionKind::smoke: case TransitionKind::pixelSort: case TransitionKind::neon:
        case TransitionKind::stainedGlass: case TransitionKind::chrono:
            return true;
        default:
            return false;
    }
}

juce::Image render(TransitionKind kind, const juce::Image& subject, float progress, float amount, float direction, double time, int threads)
{
    const int w = subject.getWidth(), h = subject.getHeight();
    if (!subject.isValid() || progress <= 0.0f) return blank(w, h);
    if (progress >= 1.0f) return subject.createCopy(); // Exactly itself at the end.
    const Subject sub(subject);
    if (sub.empty) return blank(w, h);
    const float p = progress, a = juce::jlimit(0.0f, 1.0f, amount);
    switch (kind)
    {
        case TransitionKind::chalk: return chalk(sub, p, a, threads);
        case TransitionKind::thermal: return thermal(sub, p, a, time, threads);
        case TransitionKind::silkscreen: return silkscreen(sub, p, a, direction, threads);
        case TransitionKind::rotoscope: return rotoscope(sub, p, a, time, threads);
        case TransitionKind::shards: return shards(sub, p, a, direction);
        case TransitionKind::smoke: return smoke(sub, p, a, time, threads);
        case TransitionKind::pixelSort: return pixelSort(sub, p, a, threads);
        case TransitionKind::neon: return neon(sub, p, a, threads);
        case TransitionKind::stainedGlass: return stainedGlass(sub, p, a, direction, time, threads);
        case TransitionKind::chrono: return chrono(sub, subject, p, a, direction, time, threads);
        default: return subject.createCopy();
    }
}
}
