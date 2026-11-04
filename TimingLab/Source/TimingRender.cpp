#include "TimingRender.h"
#include "AudioVisual.h"
#include "ClipEffects.h"
#include "LookModifiers.h"
#include "LookRenderer.h"
#include "RenderKit.h"
#include "TimingLooks.h"
#include "TimingTransitions.h"
#include <array>
#include <cmath>

using namespace RenderKit;

namespace TimingRender
{
namespace
{
juce::Image blank(int width, int height) { return juce::Image(juce::Image::ARGB, juce::jmax(1, width), juce::jmax(1, height), true, juce::SoftwareImageType()); }

// The context a clip's look is moved by at a moment (beats, drops; a lyric
// chunk's own is LyricRenderContext::atTime).
LyricRenderContext clipContext(const TimingSnapshot& snapshot, const ClipView& clip, const FrameRequest& request)
{
    LyricRenderContext context;
    context.timed = true;
    context.cueIndex = clip.scriptIndex;
    context.elapsed = juce::jmax(0.0, request.time - clip.start);
    context.timelineTime = request.time;
    context.duration = clip.length();
    context.beat = request.beat;
    context.beatValid = request.beatValid;
    context.applyDrops(snapshot.drops, request.time);
    context.sceneApart = true;
    return context;
}

// Polygon `points` pushed out (or in, below 0) by `distance` along its corners' normals.
std::vector<juce::Point<float>> offsetPolygon(const std::vector<juce::Point<float>>& points, float distance)
{
    const size_t n = points.size();
    if (n < 3 || std::abs(distance) < 1.0e-4f) return points;
    float area = 0.0f;
    for (size_t i = 0; i < n; ++i) area += points[i].x * points[(i + 1) % n].y - points[(i + 1) % n].x * points[i].y;
    const float sign = area >= 0.0f ? 1.0f : -1.0f;
    std::vector<juce::Point<float>> moved(n);
    for (size_t i = 0; i < n; ++i)
    {
        const auto& previous = points[(i + n - 1) % n];
        const auto& next = points[(i + 1) % n];
        auto normal = juce::Point<float>(next.y - previous.y, -(next.x - previous.x));
        const float length = normal.getDistanceFromOrigin();
        if (length > 1.0e-6f) normal /= length;
        moved[i] = points[i] + normal * (distance * sign);
    }
    return moved;
}

// A box blur of a cover, run twice (close to a Gaussian), `radius` pixels.
void blurCover(std::vector<float>& cover, int width, int height, int radius)
{
    if (radius < 1 || width <= 0 || height <= 0) return;
    std::vector<float> scratch(cover.size());
    const auto pass = [&](const std::vector<float>& from, std::vector<float>& to, bool horizontal)
    {
        const int lines = horizontal ? height : width, length = horizontal ? width : height;
        for (int line = 0; line < lines; ++line)
        {
            const auto at = [&](int i) { return horizontal ? (size_t)line * (size_t)width + (size_t)i : (size_t)i * (size_t)width + (size_t)line; };
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i) sum += from[at(juce::jlimit(0, length - 1, i))];
            for (int i = 0; i < length; ++i)
            {
                to[at(i)] = sum / (float)(2 * radius + 1);
                sum += from[at(juce::jlimit(0, length - 1, i + radius + 1))] - from[at(juce::jlimit(0, length - 1, i - radius))];
            }
        }
    };
    for (int iteration = 0; iteration < 2; ++iteration)
    {
        pass(cover, scratch, true);
        pass(scratch, cover, false);
    }
}

}

// --- Placement and looks -------------------------------------------------------------------------------

juce::AffineTransform placement(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height)
{
    const float sw = (float)juce::jmax(1, sourceWidth), sh = (float)juce::jmax(1, sourceHeight);
    float sx = 1.0f, sy = 1.0f;
    switch (clip.fit)
    {
        case ClipFit::fit: sx = sy = juce::jmin((float)width / sw, (float)height / sh); break;
        case ClipFit::stretch: sx = (float)width / sw; sy = (float)height / sh; break;
        case ClipFit::fill:
        default: sx = sy = juce::jmax((float)width / sw, (float)height / sh); break;
    }
    return juce::AffineTransform::translation(-sw * 0.5f, -sh * 0.5f)
        .scaled(sx * clip.scale, sy * clip.scale)
        .rotated(juce::degreesToRadians(clip.angle))
        .translated((float)width * (0.5f + clip.x), (float)height * (0.5f + clip.y));
}

LookParams resolvedLook(const LookParams& clipLook, const LookParams& design, const LyricRenderContext& context,
                        float bass, float mid, float treble)
{
    auto look = TimingLooks::merged(clipLook, design);
    LookModifiers::applyMacros(look);
    applyBypass(look);
    LookModifiers::apply(look, context, { bass, mid, treble });
    applyBypass(look, true);
    clearBypass(look.effects);
    return look;
}

std::vector<float> maskCover(const Mask& mask, double sourceTime, const juce::AffineTransform& frameToOutput,
                             int frameWidth, int frameHeight, int width, int height)
{
    std::vector<float> cover((size_t)juce::jmax(1, width) * (size_t)juce::jmax(1, height), 0.0f);
    auto outline = mask.outlineAt(sourceTime);
    if (outline.size() >= 3)
    {
        for (auto& point : outline)
        {
            float x = point.x * (float)frameWidth, y = point.y * (float)frameHeight;
            frameToOutput.transformPoint(x, y);
            point = { x, y };
        }
        outline = offsetPolygon(outline, mask.expand * (float)height);
        const auto path = maskPath(outline, 1.0f, 1.0f, mask.smooth);
        juce::Image shape(juce::Image::SingleChannel, juce::jmax(1, width), juce::jmax(1, height), true, juce::SoftwareImageType());
        {
            juce::Graphics g(shape);
            g.setColour(juce::Colours::white);
            g.fillPath(path);
        }
        const juce::Image::BitmapData pixels(shape, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < width; ++x)
                cover[(size_t)y * (size_t)width + (size_t)x] = row[(size_t)x * (size_t)pixels.pixelStride] / 255.0f;
        }
        blurCover(cover, width, height, juce::roundToInt(mask.feather * (float)height));
    }
    if (mask.invert)
        for (auto& value : cover) value = 1.0f - value;
    return cover;
}

// --- The renderer ---------------------------------------------------------------------------------------

Renderer::Renderer() = default;
Renderer::~Renderer() = default;

void Renderer::closeReaders() { readers.clear(); }

VideoReader* Renderer::readerFor(const juce::String& clipId, const MediaView& media, double sourceTime)
{
    auto take = [&](std::list<OpenReader>::iterator it)
    {
        it->clip = clipId;
        it->time = sourceTime;
        it->frame = frameNumber;
        readers.splice(readers.begin(), readers, it);
        return readers.front().reader.get();
    };
    // One already reading this very moment of the file this frame (a clip
    // and its masked subject): the same picture, read once.
    for (auto it = readers.begin(); it != readers.end(); ++it)
        if (it->file == media.file && it->frame == frameNumber && std::abs(it->time - sourceTime) < 1.0e-6)
            return readers.splice(readers.begin(), readers, it), readers.front().reader.get();
    // The one it read with last, when no other clip has it this frame.
    for (auto it = readers.begin(); it != readers.end(); ++it)
        if (it->clip == clipId && it->file == media.file && it->frame != frameNumber) return take(it);
    // Else an idle one of its file: the one nearest in time (the least seeking).
    auto nearest = readers.end();
    for (auto it = readers.begin(); it != readers.end(); ++it)
        if (it->file == media.file && it->frame != frameNumber
            && (nearest == readers.end() || std::abs(it->time - sourceTime) < std::abs(nearest->time - sourceTime)))
            nearest = it;
    if (nearest != readers.end()) return take(nearest);
    // Else one of its own.
    juce::String error;
    auto reader = VideoReader::open(media.file, error);
    if (reader == nullptr) return nullptr;
    readers.push_front({ clipId, media.file, sourceTime, frameNumber, std::move(reader) });
    // The least recently used go (none this frame needs).
    while (readers.size() > maximumReaders && readers.back().frame != frameNumber) readers.pop_back();
    return readers.front().reader.get();
}

juce::Image Renderer::videoClip(const TimingSnapshot& snapshot, const ClipView& clip, const FrameRequest& request, bool masked)
{
    const int width = request.width, height = request.height;
    const auto* media = snapshot.mediaOf(clip);
    if (media == nullptr) return {};
    // (Where in the file: the media's length from the snapshot, as the reader's is the same file's.)
    const double wanted = clip.sourceTimeAt(request.time, media->info.duration);
    auto* reader = readerFor(clip.id, *media, wanted);
    if (reader == nullptr) return {};
    const auto& info = reader->getInfo();
    // Decoded no larger than it shows.
    const auto full = placement(clip, info.width, info.height, width, height);
    const float shown = std::sqrt(std::abs(full.getDeterminant()));
    reader->setMaximumSize(juce::roundToInt(info.width * juce::jmin(1.0f, shown) + 2.0f),
                           juce::roundToInt(info.height * juce::jmin(1.0f, shown) + 2.0f));
    const double sourceTime = clip.sourceTimeAt(request.time, info.duration);
    juce::Image frame;
    if (!reader->readFrame(sourceTime, frame) || !frame.isValid()) return {};

    auto picture = blank(width, height);
    const auto toOutput = placement(clip, frame.getWidth(), frame.getHeight(), width, height);
    {
        juce::Graphics g(picture);
        g.setImageResamplingQuality(request.quality >= 0.999f ? juce::Graphics::highResamplingQuality
                                                              : juce::Graphics::mediumResamplingQuality);
        g.drawImageTransformed(frame, toOutput, false);
    }
    if (masked)
    {
        // A subject: only what its outline holds.
        const auto cover = maskCover(clip.mask, sourceTime, toOutput, frame.getWidth(), frame.getHeight(), width, height);
        juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::readWrite);
        runRowsParallel([&](int y)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
            for (int x = 0; x < width; ++x)
            {
                const float keep = cover[(size_t)y * (size_t)width + (size_t)x];
                if (keep >= 0.999f) continue;
                const auto scaled = [keep](juce::uint8 value) { return (juce::uint8)juce::roundToInt((float)value * keep); };
                row[x].setARGB(scaled(row[x].getAlpha()), scaled(row[x].getRed()), scaled(row[x].getGreen()), scaled(row[x].getBlue()));
            }
        }, height, renderThreadCount(request.threads));
    }
    const auto context = clipContext(snapshot, clip, request);
    const auto look = resolvedLook(clip.look, snapshot.design, context, request.bass, request.mid, request.treble);
    ClipEffects::Frame effectsFrame;
    effectsFrame.time = request.time;
    effectsFrame.bass = request.bass;
    effectsFrame.mid = request.mid;
    effectsFrame.treble = request.treble;
    effectsFrame.audio = request.audio;
    effectsFrame.quality = request.quality;
    effectsFrame.threads = request.threads;
    return ClipEffects::apply(picture, look, effectsFrame);
}

juce::Image Renderer::textClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request)
{
    if (clip.text.trim().isEmpty()) return {};
    // The chunk as Lyric Video Maker draws a cue: its arrival, the line
    // before it, its repeats (a chunk shown before its start, in a
    // transition, holds its first moment).
    const double time = juce::jmax(request.time, clip.start);
    auto context = LyricRenderContext::atTime(layer.script, time, clip.scriptIndex);
    context.applyDrops(snapshot.drops, request.time);
    context.beat = request.beat;
    context.beatValid = request.beatValid;
    context.sceneApart = true;
    context.opaque = false;
    auto look = TimingLooks::merged(clip.look, snapshot.design);
    look.effects.bgTransparent = 1.0f; // The background is the project's, under every layer.
    if (request.audio != nullptr && AudioVisual::active(look.effects)) context.audio = request.audio;
    return LookRenderer::render(request.width, request.height, time, clip.text, look, request.bass, request.mid, request.treble,
                                request.quality, request.threads, false, context);
}

juce::Image Renderer::renderClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request)
{
    const Frame frame(*this);
    switch (layer.kind)
    {
        case LayerKind::text: return textClip(snapshot, layer, clip, request);
        case LayerKind::subject: return videoClip(snapshot, clip, request, true);
        case LayerKind::audio: return {}; // Sound: no picture.
        case LayerKind::video:
        default: return videoClip(snapshot, clip, request, false);
    }
}

juce::Image Renderer::renderLayer(const TimingSnapshot& snapshot, const LayerView& layer, const FrameRequest& request)
{
    const Frame frame(*this);
    // A transition on the layer now: its two clips (or one and nothing), combined.
    for (const auto& transition : snapshot.transitions)
        if (transition.layer == layer.id && transition.covers(request.time))
        {
            TimingTransitions::Inputs inputs;
            if (transition.fromClip >= 0) inputs.first = renderClip(snapshot, layer, layer.clips[(size_t)transition.fromClip], request);
            if (transition.toClip >= 0) inputs.second = renderClip(snapshot, layer, layer.clips[(size_t)transition.toClip], request);
            inputs.fromNothing = transition.fromClip < 0;
            inputs.toNothing = transition.toClip < 0;
            inputs.progress = transition.progressAt(request.time);
            inputs.amount = transition.amount;
            inputs.direction = transition.direction;
            inputs.time = request.time;
            inputs.length = transition.finish - transition.begin;
            inputs.subject = layer.kind == LayerKind::subject;
            inputs.threads = request.threads;
            if (!inputs.first.isValid()) inputs.first = blank(request.width, request.height);
            if (!inputs.second.isValid()) inputs.second = blank(request.width, request.height);
            return TimingTransitions::combine(transition.kind, inputs);
        }
    const int index = layer.clipAt(request.time);
    if (index < 0) return {};
    return renderClip(snapshot, layer, layer.clips[(size_t)index], request);
}

juce::Image Renderer::render(const TimingSnapshot& snapshot, const FrameRequest& request)
{
    const Frame frame(*this);
    auto layers = blank(request.width, request.height);
    {
        juce::Graphics g(layers);
        for (const auto& layer : snapshot.layers)
        {
            if (!layer.visible || layer.opacity <= 0.0f || layer.kind == LayerKind::audio) continue; // (Sound: no picture.)
            const auto picture = renderLayer(snapshot, layer, request);
            if (!picture.isValid()) continue;
            const juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(layer.opacity);
            g.drawImageAt(picture, 0, 0);
        }
    }
    // Project Design, moved by Movement too (a beat pulse or a drop on the camera).
    LyricRenderContext context;
    context.timed = true;
    context.timelineTime = request.time;
    context.beat = request.beat;
    context.beatValid = request.beatValid;
    context.applyDrops(snapshot.drops, request.time);
    auto design = snapshot.design;
    LookModifiers::apply(design, context, { request.bass, request.mid, request.treble });
    return projectPass(layers, design, request.opaque, request.threads);
}

// --- Project Design over the layers ------------------------------------------------------------------------

juce::Image projectPass(const juce::Image& layers, const LookParams& design, bool opaque, int threadLimit)
{
    const int width = layers.getWidth(), height = layers.getHeight();
    const auto& e = design.effects;
    const int threads = renderThreadCount(threadLimit);
    const bool transparent = !opaque && e.bgTransparent >= 0.5f;
    // The background colour, as the lyric's palette has it.
    const auto background = juce::Colour::fromHSV(e.backgroundHue / 360.0f, e.backgroundSaturation, e.backgroundValue, 1.0f);
    const float bgR = background.getFloatRed(), bgG = background.getFloatGreen(), bgB = background.getFloatBlue();
    // The backdrop gradient (Scene & frame > Backdrop), as the lyric's.
    float r1, g1, b1, r2, g2, b2;
    hwHsv2rgb(e.gradientHue / 360.0f, 0.72f, 0.16f, r1, g1, b1);
    hwHsv2rgb(std::fmod(e.gradientHue + 55.0f, 360.0f) / 360.0f, 0.65f, 0.55f, r2, g2, b2);
    const float gradientAngle = juce::degreesToRadians(e.gradientAngle);
    const float gx = std::cos(gradientAngle), gy = std::sin(gradientAngle);
    const float baseCover = (1.0f - juce::jlimit(0.0f, 1.0f, juce::jmax(bgR, bgG, bgB))) * e.gradientAmount;
    // Camera.
    const bool zoomed = std::abs(design.cameraZoom - 1.0f) > 0.001f;
    const bool turned = std::abs(design.cameraRotation) > 0.01f;
    const float camAngle = juce::degreesToRadians(design.cameraRotation);
    const float camCos = std::cos(camAngle), camSin = std::sin(camAngle);
    const float zoom = juce::jmax(0.05f, design.cameraZoom);
    // Light leak and scene tint, moved with the backdrop.
    float leakR = 0.0f, leakG = 0.0f, leakB = 0.0f;
    if (design.lightLeak > 0.001f) hwHsv2rgb(design.lightLeakHue / 360.0f, 0.8f, 1.0f, leakR, leakG, leakB);
    const float bgAngle = juce::degreesToRadians(design.bgRotation);
    const float bgCos = std::cos(bgAngle), bgSin = std::sin(bgAngle);
    const float bgInvScale = 1.0f / juce::jmax(0.05f, design.bgScale);
    const float aspect = (float)width / (float)juce::jmax(1, height);
    const float leakSpread = 1.0f + design.bgBlur * 0.8f;
    const float leakPeak = 1.0f / std::sqrt(leakSpread);
    const float tR = 1.0f + (0.68f - 1.0f) * design.colorTint, tG = 0.87f + (0.85f - 0.87f) * design.colorTint;
    const float tB = 0.68f + (1.0f - 0.68f) * design.colorTint;
    // Grade, as the lyric's (LookRenderer::finish).
    const float exposureGain = std::exp2(e.gradeExposure);
    const bool toneGrade = e.gradeTint != 0.0f || e.gradeVibrance != 0.0f || e.gradeShadows != 0.0f || e.gradeMidtones != 0.0f
                        || e.gradeHighlights != 0.0f || e.gradeFade > 0.0f || e.gradeShadowAmount > 0.0f || e.gradeHighlightAmount > 0.0f
                        || (design.lut != nullptr && e.gradeLutAmount > 0.0f);
    const bool grade = e.gradeExposure != 0.0f || e.gradeContrast != 1.0f || e.gradeSaturation != 1.0f || e.gradeWarmth != 0.0f || toneGrade;
    const float midtoneGamma = std::exp2(-e.gradeMidtones);
    const auto chroma = [](float hue)
    {
        const auto colour = juce::Colour::fromHSV(hue / 360.0f, 1.0f, 1.0f, 1.0f);
        const float r = colour.getFloatRed(), g = colour.getFloatGreen(), b = colour.getFloatBlue();
        const float luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
        return std::array<float, 3> { r - luma, g - luma, b - luma };
    };
    const auto shadowChroma = chroma(e.gradeShadowHue), highlightChroma = chroma(e.gradeHighlightHue);
    const int letterbox = juce::roundToInt(e.letterboxAmount * (float)height);

    juce::Image result(juce::Image::ARGB, width, height, !transparent ? false : true, juce::SoftwareImageType());
    const juce::Image::BitmapData in(layers, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    // A premultiplied sample of the layers (bilinear; nothing outside them).
    const auto sample = [&](float u, float v, float& r, float& g, float& b, float& a)
    {
        const float fx = u * (float)width - 0.5f, fy = v * (float)height - 0.5f;
        const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
        const float tx = fx - (float)x0, ty = fy - (float)y0;
        r = g = b = a = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            const int x = x0 + (k & 1), y = y0 + (k >> 1);
            if (x < 0 || y < 0 || x >= width || y >= height) continue;
            const float w = ((k & 1) ? tx : 1.0f - tx) * ((k >> 1) ? ty : 1.0f - ty);
            const auto& p = reinterpret_cast<const juce::PixelARGB*>(in.getLinePointer(y))[x];
            r += p.getRed() * w; g += p.getGreen() * w; b += p.getBlue() * w; a += p.getAlpha() * w;
        }
        r /= 255.0f; g /= 255.0f; b /= 255.0f; a /= 255.0f;
    };
    runRowsParallel([&](int py)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(py));
        const bool bar = py < letterbox || py >= height - letterbox;
        for (int px = 0; px < width; ++px)
        {
            const float u = ((float)px + 0.5f) / (float)width, v = ((float)py + 0.5f) / (float)height;
            float r, g, b, a;
            if (bar)
            {
                if (transparent) row[px].setARGB(0, 0, 0, 0);
                else row[px].setARGB(255, (juce::uint8)juce::roundToInt(bgR * 255.0f), (juce::uint8)juce::roundToInt(bgG * 255.0f),
                                     (juce::uint8)juce::roundToInt(bgB * 255.0f));
                continue;
            }
            if (zoomed || turned)
            {
                float cu = 0.5f + (u - 0.5f) / zoom, cv = 0.5f + (v - 0.5f) / zoom;
                if (turned)
                {
                    const float du = (cu - 0.5f) * aspect, dv = cv - 0.5f;
                    cu = 0.5f + (du * camCos - dv * camSin) / aspect;
                    cv = 0.5f + du * camSin + dv * camCos;
                }
                sample(cu, cv, r, g, b, a);
            }
            else
            {
                const auto& p = reinterpret_cast<const juce::PixelARGB*>(in.getLinePointer(py))[px];
                r = p.getRed() / 255.0f; g = p.getGreen() / 255.0f; b = p.getBlue() / 255.0f; a = p.getAlpha() / 255.0f;
            }
            if (!transparent)
            {
                // Over the background colour and its backdrop.
                const float blend = juce::jlimit(0.0f, 1.0f, (u - 0.5f) * gx + (v - 0.5f) * gy + 0.5f);
                const float baseR = bgR + (r1 + (r2 - r1) * blend) * baseCover;
                const float baseG = bgG + (g1 + (g2 - g1) * blend) * baseCover;
                const float baseB = bgB + (b1 + (b2 - b1) * blend) * baseCover;
                r += baseR * (1.0f - a); g += baseG * (1.0f - a); b += baseB * (1.0f - a);
                a = 1.0f;
            }
            if (design.colorTint > 0.001f)
            {
                const float luma = r * 0.299f + g * 0.587f + b * 0.114f;
                const float amount = design.colorTint * 0.3f;
                r = r * (1.0f - amount) + luma * tR * amount;
                g = g * (1.0f - amount) + luma * tG * amount;
                b = b * (1.0f - amount) + luma * tB * amount;
            }
            if (design.lightLeak > 0.001f)
            {
                // A glow from the top right corner and a smaller one from the bottom left.
                const float x = (u - 0.5f) * aspect, y = v - 0.5f;
                const float lu = 0.5f + (x * bgCos + y * bgSin) * bgInvScale / aspect;
                const float lv = 0.5f + (-x * bgSin + y * bgCos) * bgInvScale;
                const float d1 = std::sqrt((lu - 1.0f) * (lu - 1.0f) + lv * lv) / leakSpread;
                float mask = 1.0f - juce::jlimit(0.0f, 1.0f, d1 * 1.5f);
                mask *= mask;
                const float d2 = std::sqrt(lu * lu + (lv - 1.0f) * (lv - 1.0f)) / leakSpread;
                float mask2 = 1.0f - juce::jlimit(0.0f, 1.0f, d2 * 2.0f);
                mask2 *= mask2 * 0.5f;
                const float leak = (mask + mask2) * design.lightLeak * leakPeak * (transparent ? a : 1.0f);
                r += leakR * leak; g += leakG * leak; b += leakB * leak;
            }
            if (e.vignetteAmount > 0.001f)
            {
                const float x = u - 0.5f, y = v - 0.5f;
                const float edge = juce::jlimit(0.0f, 1.0f, (x * x + y * y) * 2.0f);
                const float shading = 1.0f - e.vignetteAmount * edge * edge;
                if (transparent) { r *= shading; g *= shading; b *= shading; }
                else
                {
                    r = bgR + (r - bgR) * shading;
                    g = bgG + (g - bgG) * shading;
                    b = bgB + (b - bgB) * shading;
                }
            }
            if (grade)
            {
                // (Graded unpremultiplied, so a see-through pixel keeps its colour.)
                const float unpremultiply = transparent && a > 1.0e-4f ? 1.0f / a : 1.0f;
                r *= unpremultiply; g *= unpremultiply; b *= unpremultiply;
                r *= exposureGain * (1.0f + e.gradeWarmth * 0.25f);
                g *= exposureGain;
                b *= exposureGain * (1.0f - e.gradeWarmth * 0.25f);
                float luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
                const auto contrast = [&](float channel)
                {
                    const float saturated = luma + (channel - luma) * e.gradeSaturation;
                    return (saturated - 0.18f) * e.gradeContrast + 0.18f;
                };
                r = contrast(r); g = contrast(g); b = contrast(b);
                if (toneGrade)
                {
                    r *= 1.0f + e.gradeTint * 0.1f;
                    g *= 1.0f - e.gradeTint * 0.2f;
                    b *= 1.0f + e.gradeTint * 0.1f;
                    const auto tone = [&](float value)
                    {
                        value = juce::jmax(0.0f, value);
                        const float dark = 1.0f - juce::jmin(1.0f, value);
                        value = juce::jmax(0.0f, value + e.gradeShadows * 0.25f * dark * dark);
                        value = std::pow(value, midtoneGamma);
                        value *= 1.0f + e.gradeHighlights * 0.35f * juce::jmin(1.0f, value);
                        return value;
                    };
                    r = tone(r); g = tone(g); b = tone(b);
                    if (e.gradeVibrance != 0.0f)
                    {
                        luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
                        const float saturation = juce::jmax(r, g, b) - juce::jmin(r, g, b);
                        const float boost = 1.0f + e.gradeVibrance * (1.0f - juce::jlimit(0.0f, 1.0f, saturation * 1.5f));
                        r = luma + (r - luma) * boost; g = luma + (g - luma) * boost; b = luma + (b - luma) * boost;
                    }
                    if (e.gradeShadowAmount > 0.0f || e.gradeHighlightAmount > 0.0f)
                    {
                        luma = juce::jlimit(0.0f, 1.0f, r * 0.2126f + g * 0.7152f + b * 0.0722f);
                        const float pivot = juce::jlimit(0.1f, 0.9f, 0.5f + e.gradeBalance * 0.35f);
                        const float shadowWeight = (1.0f - juce::jlimit(0.0f, 1.0f, luma / pivot)) * e.gradeShadowAmount * 0.45f;
                        const float highlightWeight = juce::jlimit(0.0f, 1.0f, (luma - pivot) / (1.0f - pivot)) * e.gradeHighlightAmount * 0.45f;
                        r += shadowChroma[0] * shadowWeight + highlightChroma[0] * highlightWeight;
                        g += shadowChroma[1] * shadowWeight + highlightChroma[1] * highlightWeight;
                        b += shadowChroma[2] * shadowWeight + highlightChroma[2] * highlightWeight;
                    }
                    if (e.gradeFade > 0.0f)
                    {
                        const float keep = 1.0f - e.gradeFade * 0.22f, lift = e.gradeFade * 0.12f;
                        r = r * keep + lift; g = g * keep + lift; b = b * keep + lift;
                    }
                    if (design.lut != nullptr && e.gradeLutAmount > 0.0f)
                    {
                        const auto mapped = design.lut->apply(juce::jlimit(0.0f, 1.0f, r), juce::jlimit(0.0f, 1.0f, g), juce::jlimit(0.0f, 1.0f, b));
                        const float amount = juce::jlimit(0.0f, 1.0f, e.gradeLutAmount);
                        r += (mapped[0] - r) * amount; g += (mapped[1] - g) * amount; b += (mapped[2] - b) * amount;
                    }
                }
                r /= unpremultiply; g /= unpremultiply; b /= unpremultiply;
            }
            a = juce::jlimit(0.0f, 1.0f, a);
            const auto channel = [a](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, a, value) * 255.0f); };
            row[px].setARGB((juce::uint8)juce::roundToInt(a * 255.0f), channel(r), channel(g), channel(b));
        }
    }, height, threads);
    return result;
}
}
