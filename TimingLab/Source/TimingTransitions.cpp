#include "TimingTransitions.h"
#include "SubjectEntrances.h"
#include "SubjectStages.h"
#include "RenderKit.h"
#include "Transitions.h"
#include <algorithm>
#include <cmath>
#include <optional>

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

// --- All of them -------------------------------------------------------------------------------------------

namespace
{
juce::Image combineFreely(TransitionKind kind, const Inputs& in)
{
    const int width = juce::jmax(in.first.getWidth(), in.second.getWidth());
    const int height = juce::jmax(in.first.getHeight(), in.second.getHeight());
    Inputs filled = in;
    if (!filled.first.isValid()) filled.first = blank(width, height);
    if (!filled.second.isValid()) filled.second = blank(width, height);
    const int threads = renderThreadCount(in.threads);
    const float p = juce::jlimit(0.0f, 1.0f, in.progress);
    if (in.subject && kind == TransitionKind::watercolor)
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
        case TransitionKind::watercolor: return watercolor(filled);
        default: break;
    }
    if (TimingNames::isStyled(kind))
        return Transitions::styled((Transitions::Styled)((int)kind - (int)TransitionKind::luma), filled.first, filled.second, eased(p),
                                   juce::jlimit(0.0f, 1.0f, in.amount), in.direction, threads);
    auto result = blank(width, height);
    juce::Graphics g(result);
    switch (kind)
    {
        case TransitionKind::channel:
            Transitions::crtChannel(g, filled.first, filled.second, p, eased(p), juce::jlimit(0.0f, 1.0f, in.amount), in.time, threads, true);
            // (Its static only over the clips it changes between: none past their edges.)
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

// `picture` kept to where either of two pictures has something: no pixel
// more covered than the more covered of theirs there.
void keepWithin(juce::Image& picture, const juce::Image& first, const juce::Image& second, int threads)
{
    if (!picture.isValid()) return;
    const int width = picture.getWidth(), height = picture.getHeight();
    juce::Image::BitmapData out(picture, juce::Image::BitmapData::readWrite);
    const bool haveFirst = first.isValid(), haveSecond = second.isValid();
    std::optional<juce::Image::BitmapData> a, b;
    if (haveFirst) a.emplace(first, juce::Image::BitmapData::readOnly);
    if (haveSecond) b.emplace(second, juce::Image::BitmapData::readOnly);
    const auto coverAt = [](const juce::Image& image, const juce::Image::BitmapData& data, int x, int y)
    {
        if (x >= image.getWidth() || y >= image.getHeight()) return 0;
        if (image.getFormat() == juce::Image::ARGB) return (int)reinterpret_cast<const juce::PixelARGB*>(data.getPixelPointer(x, y))->getAlpha();
        return (int)data.getPixelColour(x, y).getAlpha();
    };
    runRowsParallel([&](int y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(y));
        for (int x = 0; x < width; ++x)
        {
            const int limit = juce::jmax(haveFirst ? coverAt(first, *a, x, y) : 0, haveSecond ? coverAt(second, *b, x, y) : 0);
            const int alpha = row[x].getAlpha();
            if (alpha <= limit) continue;
            if (limit == 0)
            {
                row[x].setARGB(0, 0, 0, 0);
                continue;
            }
            const float k = (float)limit / (float)alpha;
            row[x].setARGB((juce::uint8)limit, (juce::uint8)juce::roundToInt(row[x].getRed() * k), (juce::uint8)juce::roundToInt(row[x].getGreen() * k),
                           (juce::uint8)juce::roundToInt(row[x].getBlue() * k));
        }
    }, height, renderThreadCount(threads));
}
}

juce::Image combine(TransitionKind kind, const Inputs& in)
{
    auto result = combineFreely(kind, in);
    // Cut-outs: nothing past their masks (Watercolor's bleed, a sketch's
    // boiling edge), so what shows of the subject is what Masking shows;
    // but what a transition is made to add around it (a Polaroid's card,
    // trailing exposures, smoke, a glow) still shows.
    if (in.subject && !SubjectEntrances::drawsPastMask(kind)) keepWithin(result, in.first, in.second, in.threads);
    return result;
}
}
