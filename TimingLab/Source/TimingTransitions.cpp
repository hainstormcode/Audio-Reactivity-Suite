#include "TimingTransitions.h"
#include "SubjectEntrances.h"
#include "SubjectStages.h"
#include "RenderKit.h"
#include "Transitions.h"
#include <algorithm>
#include <cmath>

using namespace RenderKit;

namespace TimingTransitions
{
namespace
{
float smoothstep(float edge0, float edge1, float x)
{
    const float t = juce::jlimit(0.0f, 1.0f, (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

float eased(float p) { return smoothstep(0.0f, 1.0f, p); }

// A weighted push: accelerates, carries through, then settles.
float weighted(float p)
{
    p = juce::jlimit(0.0f, 1.0f, p);
    return p < 0.5f ? 4.0f * p * p * p : 1.0f - std::pow(-2.0f * p + 2.0f, 3.0f) * 0.5f;
}

uint32_t hash(uint32_t v)
{
    v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
    v *= 0x846ca68bU; return v ^ (v >> 16);
}

float unit(uint32_t v) { return (float)(hash(v) & 0xffffU) / 65535.0f; }

// Value noise in octaves, 0..1.
float fbm(float x, float y)
{
    float sum = 0.0f, scale = 1.0f, weight = 0.5f, total = 0.0f;
    for (int octave = 0; octave < 3; ++octave)
    {
        sum += hwNoise2d(x * scale + 11.3f * (float)octave, y * scale - 7.1f * (float)octave) * weight;
        total += weight;
        scale *= 2.03f;
        weight *= 0.5f;
    }
    return sum / total;
}

juce::Image blank(int width, int height) { return juce::Image(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType()); }

juce::Image swipe(const Inputs& in)
{
    const int width = juce::jmax(in.first.getWidth(), in.second.getWidth());
    const int height = juce::jmax(in.first.getHeight(), in.second.getHeight());
    auto result = blank(width, height);
    juce::Graphics g(result);
    // The next picture comes from `direction` and pushes the current one out.
    const float angle = juce::degreesToRadians(in.direction);
    const float dx = std::cos(angle), dy = std::sin(angle);
    const float travel = weighted(in.progress);
    // How far to move a picture off the frame that way (its full width or height).
    const float span = std::abs(dx) * (float)width + std::abs(dy) * (float)height;
    const float sx = dx * span, sy = dy * span;
    g.drawImageAt(in.first, juce::roundToInt(sx * travel), juce::roundToInt(sy * travel));
    g.drawImageAt(in.second, juce::roundToInt(sx * (travel - 1.0f)), juce::roundToInt(sy * (travel - 1.0f)));
    return result;
}
}

// --- Watercolor ---------------------------------------------------------------------------------------

juce::Image watercolor(const Inputs& in)
{
    const int width = juce::jmax(in.first.getWidth(), in.second.getWidth());
    const int height = juce::jmax(in.first.getHeight(), in.second.getHeight());
    auto result = blank(width, height);
    if (width <= 0 || height <= 0) return result;
    const float amount = juce::jlimit(0.0f, 2.0f, in.amount);
    const float p = juce::jlimit(0.0f, 1.0f, in.progress);
    const float aspect = (float)width / (float)height;
    // The wet front travels from the side the next picture comes from.
    const float angle = juce::degreesToRadians(in.direction);
    const float dx = std::cos(angle), dy = std::sin(angle);
    // Where the frame's corners fall along the way, to span it 0..1.
    float lowest = 1.0e9f, highest = -1.0e9f;
    for (const auto& corner : { std::pair<float, float> { -0.5f, -0.5f }, { 0.5f, -0.5f }, { -0.5f, 0.5f }, { 0.5f, 0.5f } })
    {
        const float s = corner.first * aspect * dx + corner.second * dy;
        lowest = juce::jmin(lowest, s);
        highest = juce::jmax(highest, s);
    }
    const float span = juce::jmax(1.0e-3f, highest - lowest);
    const float edge = 0.025f + 0.035f * amount;     // How soft the wet edge is.
    const float ragged = 0.22f + 0.18f * amount;     // How far it wanders.
    const float reach = 1.0f + 2.0f * edge + ragged;
    const float front = p * reach - edge - ragged * 0.5f;
    // A few drops ahead of the front that soak in early (seeded: the same every time).
    struct Drop { float u, v, start, size; };
    std::vector<Drop> drops;
    for (uint32_t k = 0; k < 6; ++k)
        drops.push_back({ unit(k * 7919U + 3U), unit(k * 104729U + 11U), 0.15f + 0.5f * unit(k * 31U + 5U),
                          (0.08f + 0.1f * unit(k * 13U + 17U)) * (0.6f + 0.4f * amount) });

    const juce::Image::BitmapData firstPixels(in.first, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData secondPixels(in.second, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    const bool haveFirst = in.first.isValid() && in.first.getWidth() == width;
    const bool haveSecond = in.second.isValid() && in.second.getWidth() == width;
    runRowsParallel([&](int py)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(py));
        const auto* a = haveFirst ? reinterpret_cast<const juce::PixelARGB*>(firstPixels.getLinePointer(py)) : nullptr;
        for (int px = 0; px < width; ++px)
        {
            const float u = ((float)px + 0.5f) / (float)width, v = ((float)py + 0.5f) / (float)height;
            const float along = (((u - 0.5f) * aspect * dx + (v - 0.5f) * dy) - lowest) / span;
            const float wander = (fbm(u * aspect * 3.2f, v * 3.2f) - 0.5f) * ragged;
            const float passed = front - (along + wander);
            float wet = smoothstep(-edge, edge, passed);
            for (const auto& drop : drops)
            {
                const float radius = juce::jmax(0.0f, p - drop.start) * drop.size * 3.0f;
                if (radius <= 0.0f) continue;
                const float du = (u - drop.u) * aspect, dv = v - drop.v;
                const float distance = std::sqrt(du * du + dv * dv) + (fbm(u * 9.0f, v * 9.0f) - 0.5f) * 0.05f;
                wet = juce::jmax(wet, smoothstep(radius, radius * 0.6f, distance));
            }
            // Pigment pools at the wet edge, and bleeds ahead of it.
            const float rim = std::exp(-(passed / edge) * (passed / edge)) * juce::jlimit(0.0f, 1.0f, amount);
            const int bleed = juce::roundToInt(rim * 0.012f * (float)height);
            const int sx = juce::jlimit(0, width - 1, px - juce::roundToInt(dx * (float)bleed));
            const int sy = juce::jlimit(0, height - 1, py - juce::roundToInt(dy * (float)bleed));
            juce::PixelARGB next;
            if (haveSecond) next = reinterpret_cast<const juce::PixelARGB*>(secondPixels.getLinePointer(sy))[sx];
            const juce::PixelARGB current = a != nullptr ? a[px] : juce::PixelARGB();
            const float darken = 1.0f - 0.32f * rim;
            const float w = wet, keep = 1.0f - wet;
            const auto mix = [&](float from, float to, bool colourChannel)
            {
                return from * keep + to * w * (colourChannel ? darken : 1.0f);
            };
            const float alpha = mix(current.getAlpha(), next.getAlpha(), false);
            const auto channel = [&](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, alpha, value)); };
            row[px].setARGB((juce::uint8)juce::roundToInt(alpha), channel(mix(current.getRed(), next.getRed(), true)),
                            channel(mix(current.getGreen(), next.getGreen(), true)), channel(mix(current.getBlue(), next.getBlue(), true)));
        }
    }, height, renderThreadCount(in.threads));
    return result;
}

// --- Cut paper ------------------------------------------------------------------------------------------

namespace
{
// A torn edge between two grid points: the same for both pieces it divides.
std::vector<juce::Point<float>> tornEdge(juce::Point<float> from, juce::Point<float> to, uint32_t seed, float roughness)
{
    std::vector<juce::Point<float>> points;
    constexpr int steps = 7;
    const auto across = juce::Point<float>(-(to.y - from.y), to.x - from.x);
    for (int i = 1; i < steps; ++i)
    {
        const float f = (float)i / (float)steps;
        const float jitter = (unit(seed * 2654435761U + (uint32_t)i * 40503U) - 0.5f) * roughness;
        points.push_back(from + (to - from) * f + across * jitter);
    }
    return points;
}

// The polygon pushed out by `distance` along its corners' normals.
juce::Path outset(const std::vector<juce::Point<float>>& polygon, float distance)
{
    juce::Path path;
    const size_t n = polygon.size();
    if (n < 3) return path;
    float area = 0.0f;
    for (size_t i = 0; i < n; ++i)
        area += polygon[i].x * polygon[(i + 1) % n].y - polygon[(i + 1) % n].x * polygon[i].y;
    const float sign = area >= 0.0f ? 1.0f : -1.0f;
    for (size_t i = 0; i < n; ++i)
    {
        const auto& previous = polygon[(i + n - 1) % n];
        const auto& here = polygon[i];
        const auto& next = polygon[(i + 1) % n];
        auto normal = juce::Point<float>(next.y - previous.y, -(next.x - previous.x));
        const float length = normal.getDistanceFromOrigin();
        if (length > 1.0e-6f) normal /= length;
        const auto moved = here + normal * (distance * sign);
        if (i == 0) path.startNewSubPath(moved);
        else path.lineTo(moved);
    }
    path.closeSubPath();
    return path;
}
}

juce::Image cutPaper(const Inputs& in)
{
    const int width = juce::jmax(in.first.getWidth(), in.second.getWidth());
    const int height = juce::jmax(in.first.getHeight(), in.second.getHeight());
    auto result = blank(width, height);
    if (width <= 0 || height <= 0) return result;
    // Going to nothing, the outgoing picture's pieces fly away instead
    // (the same flight backwards); otherwise the incoming one's arrive.
    const bool leaving = in.toNothing && !in.fromNothing;
    const auto& still = leaving ? in.second : in.first;
    const auto& pieces = leaving ? in.first : in.second;
    const float p = leaving ? 1.0f - juce::jlimit(0.0f, 1.0f, in.progress) : juce::jlimit(0.0f, 1.0f, in.progress);
    const float amount = juce::jlimit(0.0f, 2.0f, in.amount);
    juce::Graphics g(result);
    if (still.isValid()) g.drawImageAt(still, 0, 0);
    if (!pieces.isValid()) return result;

    // The grid: more, smaller pieces for a stronger scatter.
    const int columns = juce::jlimit(3, 12, juce::roundToInt(4.0f + 3.0f * amount));
    const int rows = juce::jlimit(2, 12, juce::roundToInt((float)columns * (float)height / (float)width));
    const float cellW = (float)width / (float)columns, cellH = (float)height / (float)rows;
    // Grid points, the inner ones moved a little (seeded).
    std::vector<juce::Point<float>> grid((size_t)((columns + 1) * (rows + 1)));
    for (int j = 0; j <= rows; ++j)
        for (int i = 0; i <= columns; ++i)
        {
            const bool inner = i > 0 && i < columns && j > 0 && j < rows;
            const auto seed = (uint32_t)(j * 977 + i * 131 + 7);
            grid[(size_t)(j * (columns + 1) + i)] = { (float)i * cellW + (inner ? (unit(seed) - 0.5f) * 0.5f * cellW : 0.0f),
                                                      (float)j * cellH + (inner ? (unit(seed * 3U + 1U) - 0.5f) * 0.5f * cellH : 0.0f) };
        }
    const auto point = [&](int i, int j) { return grid[(size_t)(j * (columns + 1) + i)]; };
    // A frame edge stays straight; inner edges are torn (one seed per edge,
    // shared by the two pieces on either side).
    const auto edge = [&](int i0, int j0, int i1, int j1, uint32_t seed)
    {
        const bool border = (i0 == i1 && (i0 == 0 || i0 == columns)) || (j0 == j1 && (j0 == 0 || j0 == rows));
        auto points = border ? std::vector<juce::Point<float>>() : tornEdge(point(i0, j0), point(i1, j1), seed, 0.06f);
        return points;
    };
    const float angle = juce::degreesToRadians(in.direction);
    const float dx = std::cos(angle), dy = std::sin(angle);
    const float aspect = (float)width / (float)height;
    struct Piece { std::vector<juce::Point<float>> outline; juce::Point<float> centre; float delay = 0.0f; uint32_t seed = 0; };
    std::vector<Piece> all;
    for (int j = 0; j < rows; ++j)
        for (int i = 0; i < columns; ++i)
        {
            Piece piece;
            piece.seed = (uint32_t)(j * columns + i) * 2246822519U + 3U;
            const auto addEdge = [&](int i0, int j0, int i1, int j1, uint32_t edgeSeed, bool reversed)
            {
                auto torn = edge(i0, j0, i1, j1, edgeSeed);
                if (reversed) std::reverse(torn.begin(), torn.end());
                piece.outline.push_back(reversed ? point(i1, j1) : point(i0, j0));
                piece.outline.insert(piece.outline.end(), torn.begin(), torn.end());
            };
            // Top (left to right), right (down), bottom (right to left), left (up):
            // each torn edge is seeded by its own grid position.
            addEdge(i, j, i + 1, j, (uint32_t)(j * 4099 + i * 7) * 2U + 1U, false);
            addEdge(i + 1, j, i + 1, j + 1, (uint32_t)(j * 4099 + (i + 1) * 7) * 2U + 2U, false);
            addEdge(i, j + 1, i + 1, j + 1, (uint32_t)((j + 1) * 4099 + i * 7) * 2U + 1U, true);
            addEdge(i, j, i, j + 1, (uint32_t)(j * 4099 + i * 7) * 2U + 2U, true);
            juce::Point<float> sum;
            for (const auto& q : piece.outline) sum += q;
            piece.centre = sum / (float)piece.outline.size();
            // Pieces nearer the side they come from arrive first.
            const float u = piece.centre.x / (float)width - 0.5f, v = piece.centre.y / (float)height - 0.5f;
            const float along = juce::jlimit(0.0f, 1.0f, 0.5f + (u * aspect * dx + v * dy) / (std::abs(dx) * aspect + std::abs(dy)));
            piece.delay = 0.5f * (1.0f - along) + 0.12f * unit(piece.seed);
            all.push_back(std::move(piece));
        }
    std::sort(all.begin(), all.end(), [](const Piece& a, const Piece& b) { return a.delay < b.delay; });

    // The paper the picture is printed on: its silhouette, a little larger
    // (a subject's shape, or the whole frame), in white.
    const float rimWidth = juce::jmax(1.0f, 0.006f * (float)height);
    juce::Image backing(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
    {
        juce::Graphics bg(backing);
        const int reach = juce::roundToInt(rimWidth);
        for (const auto& offset : { juce::Point<int>(0, 0), { reach, 0 }, { -reach, 0 }, { 0, reach }, { 0, -reach },
                                    { reach, reach }, { -reach, -reach }, { reach, -reach }, { -reach, reach } })
            bg.drawImageAt(pieces, offset.x, offset.y, true);
    }
    {
        // Fills where the picture is, whatever its colour.
        juce::Image::BitmapData data(backing, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < height; ++y)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*>(data.getLinePointer(y));
            for (int x = 0; x < width; ++x)
            {
                const auto alpha = row[x].getAlpha();
                const auto paper = (juce::uint8)((alpha * 245) / 255);
                row[x].setARGB(alpha, paper, paper, (juce::uint8)((alpha * 238) / 255));
            }
        }
    }

    const float tumble = 0.35f + 0.45f * juce::jlimit(0.0f, 1.0f, amount);
    const auto outlineOf = [](const Piece& piece)
    {
        juce::Path shape;
        shape.startNewSubPath(piece.outline.front());
        for (size_t k = 1; k < piece.outline.size(); ++k) shape.lineTo(piece.outline[k]);
        shape.closeSubPath();
        return shape;
    };
    // The pieces that have landed, as one shape: drawn through it at once,
    // so the edges they share leave no seam (and all of them landed are the
    // whole picture, exactly).
    juce::Path landed;
    for (const auto& piece : all)
        if (p - piece.delay >= 0.4f) landed.addPath(outlineOf(piece));
    if (!landed.isEmpty())
    {
        const juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(landed);
        g.drawImageAt(pieces, 0, 0);
    }
    for (const auto& piece : all)
    {
        // Each piece's own flight, in stop-motion steps (eight on the way).
        const float local = juce::jlimit(0.0f, 1.0f, (p - piece.delay) / 0.4f);
        // Not yet on its way, or landed (drawn with the others above).
        if (local <= 0.0f || local >= 1.0f) continue;
        const float stepped = local >= 1.0f ? 1.0f : std::floor(local * 8.0f) / 8.0f;
        const float settle = 1.0f - std::pow(1.0f - stepped, 3.0f);
        const float away = 1.0f - settle;
        // From off the frame on the arrival side, a little to one side, tumbling.
        const float scatter = (unit(piece.seed * 5U + 1U) - 0.5f) * 0.4f;
        const float offsetX = -dx * (float)width * 1.15f * away + -dy * scatter * (float)width * away;
        const float offsetY = -dy * (float)height * 1.15f * away + dx * scatter * (float)height * away;
        const float spin = (unit(piece.seed * 9U + 2U) - 0.5f) * 2.0f * juce::MathConstants<float>::pi * tumble * away;
        const auto transform = juce::AffineTransform::rotation(spin, piece.centre.x, piece.centre.y).translated(offsetX, offsetY);
        const auto shape = outlineOf(piece);
        const auto rim = outset(piece.outline, rimWidth);
        // Paper edges and a shadow while it flies.
        constexpr float edges = 1.0f;
        {
            const juce::Graphics::ScopedSaveState save(g);
            g.addTransform(transform);
            {
                // The shadow: the paper's shape, dark, a little down and aside.
                const juce::Graphics::ScopedSaveState shadow(g);
                const auto drop = juce::AffineTransform::translation(rimWidth * 0.8f, rimWidth * 1.4f);
                g.reduceClipRegion(backing, drop);
                g.setColour(juce::Colours::black.withAlpha(0.28f * edges));
                g.fillPath(rim, drop);
            }
            g.reduceClipRegion(rim);
            g.setOpacity(edges);
            g.drawImageAt(backing, 0, 0);
        }
        const juce::Graphics::ScopedSaveState save(g);
        g.addTransform(transform);
        g.reduceClipRegion(shape);
        g.drawImageAt(pieces, 0, 0);
    }
    return result;
}

// --- All of them -------------------------------------------------------------------------------------------

juce::Image combine(TransitionKind kind, const Inputs& in)
{
    const int width = juce::jmax(in.first.getWidth(), in.second.getWidth());
    const int height = juce::jmax(in.first.getHeight(), in.second.getHeight());
    Inputs filled = in;
    if (!filled.first.isValid()) filled.first = blank(width, height);
    if (!filled.second.isValid()) filled.second = blank(width, height);
    const int threads = renderThreadCount(in.threads);
    const float p = juce::jlimit(0.0f, 1.0f, in.progress);
    if (in.subject && (kind == TransitionKind::watercolor || kind == TransitionKind::paper))
    {
        auto result = blank(width, height);
        juce::Graphics g(result);
        const double elapsed = p * in.length;
        if (kind == TransitionKind::watercolor)
        {
            // As a new lyric soaks in over the last one, which is gone at
            // once but for a fading stain.
            if (!in.fromNothing)
            {
                if (in.toNothing)
                    g.drawImageAt(SubjectStages::watercolor(filled.first, 1.0f - p, in.amount, in.direction + 180.0f, in.threads), 0, 0);
                else
                {
                    g.setOpacity(1.0f - smoothstep(0.0f, 0.35f, p));
                    g.drawImageAt(filled.first, 0, 0);
                    g.setOpacity(1.0f);
                }
            }
            if (!in.toNothing) g.drawImageAt(SubjectStages::watercolor(filled.second, p, in.amount, in.direction, in.threads), 0, 0);
            return result;
        }
        // Cut paper: the last card leaves underneath on the new one's
        // stop-motion clock, gone halfway through its arrival.
        if (!in.fromNothing)
            SubjectStages::cutPaperCard(g, filled.first, elapsed, in.toNothing ? in.length : in.length * 0.5, true, in.amount, in.direction);
        if (!in.toNothing) SubjectStages::cutPaperCard(g, filled.second, elapsed, in.length, false, in.amount, in.direction);
        return result;
    }
    if (SubjectEntrances::handles(kind))
    {
        // A subject entering: the next picture arrives this way (the last
        // one fades away under it). On a clip's end, to nothing, it leaves by
        // its entrance played in reverse (the same way it would have come).
        auto result = blank(width, height);
        juce::Graphics g(result);
        if (!in.fromNothing)
        {
            if (in.toNothing)
                g.drawImageAt(SubjectEntrances::render(kind, filled.first, 1.0f - p, in.amount, in.direction, in.time, in.threads), 0, 0);
            else
            {
                g.setOpacity(1.0f - smoothstep(0.0f, 0.45f, p));
                g.drawImageAt(filled.first, 0, 0);
                g.setOpacity(1.0f);
            }
        }
        if (!in.toNothing) g.drawImageAt(SubjectEntrances::render(kind, filled.second, p, in.amount, in.direction, in.time, in.threads), 0, 0);
        return result;
    }
    switch (kind)
    {
        case TransitionKind::swipe: return swipe(filled);
        case TransitionKind::watercolor: return watercolor(filled);
        case TransitionKind::paper: return cutPaper(filled);
        default: break;
    }
    auto result = blank(width, height);
    juce::Graphics g(result);
    switch (kind)
    {
        case TransitionKind::channel:
            Transitions::crtChannel(g, filled.first, filled.second, p, eased(p), juce::jlimit(0.0f, 1.0f, in.amount), in.time, threads, true);
            break;
        case TransitionKind::tear:
        {
            // (Lyric Video Maker never draws a tear at the very end of a
            // Blend: its last strips are still dragged there. Here the clip
            // shows on its own right after, so the tearing fades out in the
            // last eighth, and in over the first.)
            const float envelope = smoothstep(0.0f, 0.12f, eased(p)) * smoothstep(1.0f, 0.88f, eased(p));
            Transitions::tapeTear(g, filled.first, filled.second, eased(p), juce::jlimit(0.0f, 1.0f, in.amount) * envelope, threads, true);
            break;
        }
        case TransitionKind::dissolve:
        default:
            Transitions::dissolve(g, filled.first, filled.second, eased(p), true, threads);
            break;
    }
    return result;
}
}
