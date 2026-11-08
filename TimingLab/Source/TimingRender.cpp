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
juce::Image blank(int width, int height) { return juce::Image(juce::Image::ARGB, juce::jmax(1, width), juce::jmax(1, height), true, RenderKit::LayerImageType()); }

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

juce::Point<float> fitScale(ClipFit fit, int sourceWidth, int sourceHeight, int width, int height)
{
    const float sw = (float)juce::jmax(1, sourceWidth), sh = (float)juce::jmax(1, sourceHeight);
    switch (fit)
    {
        case ClipFit::fit: { const float k = juce::jmin((float)width / sw, (float)height / sh); return { k, k }; }
        case ClipFit::stretch: return { (float)width / sw, (float)height / sh };
        case ClipFit::fill:
        default: { const float k = juce::jmax((float)width / sw, (float)height / sh); return { k, k }; }
    }
}

juce::AffineTransform placement(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height)
{
    const float sw = (float)juce::jmax(1, sourceWidth), sh = (float)juce::jmax(1, sourceHeight);
    const auto fitted = fitScale(clip.fit, sourceWidth, sourceHeight, width, height);
    const float sx = fitted.x, sy = fitted.y;
    return juce::AffineTransform::translation(-sw * 0.5f, -sh * 0.5f)
        .scaled(sx * clip.scale * clip.stretchX * (clip.flipX ? -1.0f : 1.0f), sy * clip.scale * clip.stretchY * (clip.flipY ? -1.0f : 1.0f))
        .rotated(juce::degreesToRadians(clip.angle))
        .translated((float)width * (0.5f + clip.x), (float)height * (0.5f + clip.y));
}

juce::Rectangle<float> cropOf(const ClipView& clip, int sourceWidth, int sourceHeight)
{
    const float sw = (float)juce::jmax(1, sourceWidth), sh = (float)juce::jmax(1, sourceHeight);
    const float left = clip.cropLeft, top = clip.cropTop;
    const float across = juce::jmax(0.02f, 1.0f - left - clip.cropRight), down = juce::jmax(0.02f, 1.0f - top - clip.cropBottom);
    return { sw * left, sh * top, sw * across, sh * down };
}

juce::Path placedOutline(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height)
{
    juce::Path outline;
    outline.addRectangle(cropOf(clip, sourceWidth, sourceHeight));
    outline.applyTransform(placement(clip, sourceWidth, sourceHeight, width, height));
    return outline;
}

juce::Image placedPicture(const ClipView& clip, const juce::Image& picture, float quality)
{
    if (!picture.isValid() || (!clip.isPlaced() && clip.alpha >= 1.0f)) return picture;
    const int width = picture.getWidth(), height = picture.getHeight();
    auto placed = juce::Image(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
    juce::Graphics g(placed);
    g.setImageResamplingQuality(quality >= 0.999f ? juce::Graphics::highResamplingQuality : juce::Graphics::mediumResamplingQuality);
    g.reduceClipRegion(placedOutline(clip, width, height, width, height));
    g.setOpacity(juce::jlimit(0.0f, 1.0f, clip.alpha));
    g.drawImageTransformed(picture, placement(clip, width, height, width, height), false);
    return placed;
}

// A picture at an opacity (0..1; 1: as it is).
juce::Image faded(const juce::Image& picture, float alpha)
{
    if (!picture.isValid() || alpha >= 1.0f) return picture;
    auto out = juce::Image(juce::Image::ARGB, picture.getWidth(), picture.getHeight(), true, RenderKit::LayerImageType());
    juce::Graphics g(out);
    g.setOpacity(juce::jlimit(0.0f, 1.0f, alpha));
    g.drawImageAt(picture, 0, 0);
    return out;
}

LookParams resolvedLook(const LookParams& clipLook, const LookParams& design, const LyricRenderContext& context,
                        float bass, float mid, float treble)
{
    auto look = TimingLooks::merged(clipLook, design);
    // (A video clip: no Macros page, which is a lyric chunk's.)
    look.effects.macroEnergy = look.effects.macroGrit = look.effects.macroChaos = 0.0f;
    look.effects.inputGain = 0.0f;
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
        juce::Image shape(juce::Image::SingleChannel, juce::jmax(1, width), juce::jmax(1, height), true, RenderKit::LayerImageType());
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

namespace
{
// The mean of each (2r+1)-square of `in` (`width` x `height`), its edges held.
std::vector<float> boxMean(const std::vector<float>& in, int width, int height, int r)
{
    std::vector<double> sums((size_t)(width + 1) * (size_t)(height + 1), 0.0);
    for (int y = 0; y < height; ++y)
    {
        double row = 0.0;
        for (int x = 0; x < width; ++x)
        {
            row += in[(size_t)y * (size_t)width + (size_t)x];
            sums[(size_t)(y + 1) * (size_t)(width + 1) + (size_t)(x + 1)] = sums[(size_t)y * (size_t)(width + 1) + (size_t)(x + 1)] + row;
        }
    }
    std::vector<float> out(in.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const int x1 = juce::jmax(0, x - r), x2 = juce::jmin(width, x + r + 1);
            const int y1 = juce::jmax(0, y - r), y2 = juce::jmin(height, y + r + 1);
            const auto at = [&](int xx, int yy) { return sums[(size_t)yy * (size_t)(width + 1) + (size_t)xx]; };
            out[(size_t)y * (size_t)width + (size_t)x] = (float)((at(x2, y2) - at(x1, y2) - at(x2, y1) + at(x1, y1)) / (double)((x2 - x1) * (y2 - y1)));
        }
    return out;
}

// He, Sun and Tang's guided filter: `cover` follows the edges of `guide`
// (both 0..1) within r pixels, where it is soft (only that part is worked).
void guidedFilter(std::vector<float>& cover, const std::vector<float>& guide, int width, int height, int r, float eps)
{
    int x1 = width, y1 = height, x2 = -1, y2 = -1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (const float v = cover[(size_t)y * (size_t)width + (size_t)x]; v > 0.01f && v < 0.99f)
            {
                x1 = juce::jmin(x1, x); x2 = juce::jmax(x2, x);
                y1 = juce::jmin(y1, y); y2 = juce::jmax(y2, y);
            }
    if (x2 < 0) return;
    const auto area = juce::Rectangle<int>(x1, y1, x2 - x1 + 1, y2 - y1 + 1).expanded(2 * r).getIntersection({ 0, 0, width, height });
    const int w = area.getWidth(), h = area.getHeight();
    const size_t n = (size_t)w * (size_t)h;
    std::vector<float> I(n), p(n), II(n), Ip(n);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const size_t full = (size_t)(y + area.getY()) * (size_t)width + (size_t)(x + area.getX());
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            I[i] = guide[full];
            p[i] = cover[full];
            II[i] = I[i] * I[i];
            Ip[i] = I[i] * p[i];
        }
    const auto meanI = boxMean(I, w, h, r), meanP = boxMean(p, w, h, r), meanII = boxMean(II, w, h, r), meanIp = boxMean(Ip, w, h, r);
    std::vector<float> a(n), b(n);
    for (size_t i = 0; i < n; ++i)
    {
        const float variance = meanII[i] - meanI[i] * meanI[i];
        a[i] = (meanIp[i] - meanI[i] * meanP[i]) / (variance + eps);
        b[i] = meanP[i] - a[i] * meanI[i];
    }
    const auto meanA = boxMean(a, w, h, r), meanB = boxMean(b, w, h, r);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            cover[(size_t)(y + area.getY()) * (size_t)width + (size_t)(x + area.getX())] = juce::jlimit(0.0f, 1.0f, meanA[i] * I[i] + meanB[i]);
        }
}
}

std::vector<float> matteCover(const Roto::Matte& matte, const Roto::Grid& grid, const juce::AffineTransform& frameToOutput,
                              int frameWidth, int frameHeight, const juce::Image& picture, const Mask& edge, int width, int height)
{
    std::vector<float> cover((size_t)juce::jmax(1, width) * (size_t)juce::jmax(1, height), 0.0f);
    if ((int)matte.size() != grid.width * grid.height) return cover;
    juce::Image small(juce::Image::SingleChannel, grid.width, grid.height, false, RenderKit::LayerImageType());
    {
        juce::Image::BitmapData pixels(small, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < grid.height; ++y)
        {
            auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < grid.width; ++x) row[(size_t)x * (size_t)pixels.pixelStride] = matte[(size_t)y * (size_t)grid.width + (size_t)x];
        }
    }
    const auto toOutput = juce::AffineTransform::scale((float)frameWidth / (float)grid.width, (float)frameHeight / (float)grid.height)
                              .followedBy(frameToOutput);
    juce::Image big(juce::Image::SingleChannel, juce::jmax(1, width), juce::jmax(1, height), true, RenderKit::LayerImageType());
    {
        juce::Graphics g(big);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setColour(juce::Colours::white);
        g.drawImageTransformed(small, toOutput, true);
    }
    {
        const juce::Image::BitmapData pixels(big, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < width; ++x) cover[(size_t)y * (size_t)width + (size_t)x] = row[(size_t)x * (size_t)pixels.pixelStride] / 255.0f;
        }
    }
    // The edge snapped to the picture's (the matte is cut small): a guided
    // filter over the picture's brightness, as far as a grid pixel reaches.
    const float scaleUp = std::sqrt(std::abs(toOutput.getDeterminant()));
    const int reach = juce::jlimit(1, 24, juce::roundToInt(scaleUp * 1.5f));
    if (reach >= 2 && picture.isValid() && picture.getWidth() == width && picture.getHeight() == height)
    {
        std::vector<float> guide(cover.size());
        const juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
            for (int x = 0; x < width; ++x)
                guide[(size_t)y * (size_t)width + (size_t)x] = (0.299f * row[x].getRed() + 0.587f * row[x].getGreen() + 0.114f * row[x].getBlue()) / 255.0f;
        }
        guidedFilter(cover, guide, width, height, reach, 2.0e-3f);
    }
    // Grown or shrunk (as far as `expand`), then feathered.
    if (std::abs(edge.expand) > 1.0e-4f)
    {
        const int radius = juce::roundToInt(std::abs(edge.expand) * (float)height);
        if (radius >= 1)
        {
            blurCover(cover, width, height, radius);
            const bool grow = edge.expand > 0.0f;
            for (auto& value : cover)
                value = grow ? juce::jlimit(0.0f, 1.0f, value / 0.25f) : juce::jlimit(0.0f, 1.0f, (value - 0.75f) / 0.25f);
        }
    }
    blurCover(cover, width, height, juce::roundToInt(edge.feather * (float)height));
    if (edge.invert)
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
    // A cut-out's frame, by when the frame read starts (as the tracker numbers them).
    const auto frameIndex = Roto::frameStarting(reader->getFrameTime(), clip.roto != nullptr ? clip.roto->grid.fps : Roto::gridFor(info).fps);
    if (clip.cutout) shownFrames[clip.id] = frameIndex;

    auto picture = blank(width, height);
    const auto toOutput = placement(clip, frame.getWidth(), frame.getHeight(), width, height);
    {
        juce::Graphics g(picture);
        g.setImageResamplingQuality(request.quality >= 0.999f ? juce::Graphics::highResamplingQuality
                                                              : juce::Graphics::mediumResamplingQuality);
        g.setOpacity(juce::jlimit(0.0f, 1.0f, clip.alpha)); // Its placement's opacity.
        // (Cropped: only its crop of the picture.)
        if (clip.cropLeft > 0.0f || clip.cropRight > 0.0f || clip.cropTop > 0.0f || clip.cropBottom > 0.0f)
            g.reduceClipRegion(placedOutline(clip, frame.getWidth(), frame.getHeight(), width, height));
        g.drawImageTransformed(frame, toOutput, false);
    }
    if (clip.alpha <= 0.0f) return picture;
    // Masking paints on this clip: its picture as placed, without its Clip
    // Effects (the subject is found in the video itself, so it is painted on that).
    if (clip.id == request.unmaskedClip) return picture;
    std::vector<float> cover;
    if (masked)
    {
        // A cut-out: only its subject, as the masking brush tracked it (nothing
        // before it is tracked there), or as its outline drawn point by point.
        // (Applied with its effects, not before them: ClipEffects::apply.)
        if (clip.roto != nullptr)
        {
            auto matte = tracker->matte(*clip.roto, frameIndex);
            // The export waits for a frame still being tracked (two minutes at most).
            for (int waited = 0; matte == nullptr && request.waitForTracking && tracker->isBusy() && waited < 6000; ++waited)
            {
                juce::Thread::sleep(20);
                matte = tracker->matte(*clip.roto, frameIndex);
            }
            if (matte != nullptr)
                cover = matteCover(*matte, clip.roto->grid, toOutput, frame.getWidth(), frame.getHeight(), picture, clip.mask, width, height);
            else
                cover.assign((size_t)width * (size_t)height, clip.mask.invert ? 1.0f : 0.0f);
        }
        else
            cover = maskCover(clip.mask, sourceTime, toOutput, frame.getWidth(), frame.getHeight(), width, height);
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
    return ClipEffects::apply(picture, look, effectsFrame, masked ? &cover : nullptr);
}

juce::Image Renderer::textClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request,
                               const TextInk* ink, bool* placedInside)
{
    if (placedInside != nullptr) *placedInside = false;
    if (clip.text.trim().isEmpty()) return {};
    // The chunk as Lyric Video Maker draws a cue: its arrival, the line
    // before it, its repeats (a chunk shown before its start, in a
    // transition, holds its first moment).
    const double time = juce::jmax(request.time, clip.start);
    auto context = LyricRenderContext::atTime(layer.script, time, clip.scriptIndex);
    context.applyDrops(snapshot.drops, request.time);
    context.beat = request.beat;
    context.beatValid = request.beatValid;
    context.frameRate = request.frameRate;
    context.sceneApart = true;
    context.opaque = false;
    auto look = TimingLooks::merged(clip.look, snapshot.design);
    look.effects.bgTransparent = 1.0f; // The background is the project's, under every layer.
    if (ink != nullptr)
    {
        // (Over the chunk's own Watercolor, if it has one: the transition's share of the rest.)
        auto& e = look.effects;
        const float own = e.bypInk > 0.5f ? 0.0f : juce::jlimit(0.0f, 1.0f, e.inkAmount);
        e.bypInk = 0.0f;
        e.inkAmount = own + (1.0f - own) * juce::jlimit(0.0f, 1.0f, ink->amount);
        e.inkAbsorb = ink->absorb;
        e.inkDirection = ink->direction;
        e.inkPaper = 0.0f; // (No paper grain: it would veil the clips below the whole frame over.)
        context.timed = true;
        context.elapsed = ink->elapsed;
        context.duration = 0.0; // (Its absorb time is the transition's.)
    }
    // Its Position, drawn inside the look (so glow, bloom and the frame-wide
    // texture come after it, on the placed frame), unless a material paints
    // the words (Watercolor, Cut-Paper: placed as a picture) or it is cropped.
    if (placedInside != nullptr && clip.isPlaced() && look.effects.inkAmount <= 0.0f && look.effects.cutAmount <= 0.0f
        && clip.cropLeft <= 0.0f && clip.cropRight <= 0.0f && clip.cropTop <= 0.0f && clip.cropBottom <= 0.0f)
    {
        context.wordsTransform = placement(clip, request.width, request.height, request.width, request.height);
        *placedInside = true;
    }
    // The chunk's Input gain: what its effects hear.
    const auto heard = withInputGain(look.effects.inputGain, request.bass, request.mid, request.treble,
                                     AudioVisual::active(look.effects) ? request.audio : nullptr);
    if (heard.audio != nullptr) context.audio = heard.audio;
    return LookRenderer::render(request.width, request.height, time, clip.text, look, heard.bass, heard.mid, heard.treble,
                                request.quality, request.threads, false, context);
}

HeardSound withInputGain(float decibels, float bass, float mid, float treble, std::shared_ptr<const AudioVisualFrame> audio)
{
    HeardSound heard { bass, mid, treble, std::move(audio) };
    if (!std::isfinite(decibels) || std::abs(decibels) < 1.0e-3f) return heard;
    decibels = juce::jlimit(-24.0f, 24.0f, decibels);
    const float gain = juce::Decibels::decibelsToGain(decibels);
    const auto level = [gain](float v) { return juce::jlimit(0.0f, 1.0f, v * gain); };
    heard.bass = level(bass);
    heard.mid = level(mid);
    heard.treble = level(treble);
    if (heard.audio != nullptr)
    {
        auto louder = std::make_shared<AudioVisualFrame>(*heard.audio);
        for (auto* samples : { &louder->left, &louder->right })
            for (auto& s : *samples) s = juce::jlimit(-1.0f, 1.0f, s * gain);
        for (auto& c : louder->columns)
            for (auto* v : { &c.peak, &c.low, &c.mid, &c.high, &c.peakL, &c.peakR, &c.rmsL, &c.rmsR })
                *v = juce::jlimit(0.0f, 1.0f, *v * gain);
        // (Silence stays silence: LUFS at the floor are not moved.)
        const auto lufs = [decibels](float v) { return v <= -69.9f ? v : juce::jlimit(-70.0f, 0.0f, v + decibels); };
        louder->momentary = lufs(louder->momentary);
        louder->shortTerm = lufs(louder->shortTerm);
        louder->integrated = lufs(louder->integrated);
        for (auto& v : louder->history) v = lufs(v);
        heard.audio = std::move(louder);
    }
    return heard;
}

juce::Image Renderer::textWatercolor(const TimingSnapshot& snapshot, const LayerView& layer, const TransitionView& transition,
                                     const FrameRequest& request)
{
    // Lyric Video Maker's Watercolor: the next line soaks into the paper from
    // the transition's start (the line before held as a fading stain, as
    // there), the ink spreading the whole way, and soaks back into plain
    // letters at the end. A line leaving to nothing turns to ink and drains
    // away; one leaving for another fades under the next one's paint.
    const auto ease = [](float a, float b, float x)
    {
        const float t = juce::jlimit(0.0f, 1.0f, (x - a) / (b - a));
        return t * t * (3.0f - 2.0f * t);
    };
    const float p = transition.progressAt(request.time);
    const double length = juce::jmax(0.05, transition.finish - transition.begin);
    auto result = blank(request.width, request.height);
    juce::Graphics g(result);
    const auto keyed = [&](int index)
    {
        const auto& clip = layer.clips[(size_t)index];
        return clip.keys.empty() ? clip : clip.keyedAt(request.time);
    };
    if (transition.fromClip >= 0)
    {
        TextInk ink;
        ink.direction = transition.direction;
        ink.amount = ease(0.0f, 0.3f, p);
        float opacity = 1.0f;
        if (transition.toClip < 0)
        {
            ink.absorb = (float)(length * 0.6);
            ink.elapsed = ink.absorb * (1.0f - ease(0.3f, 1.0f, p)); // Draining: the arrival run backwards.
        }
        else
        {
            ink.absorb = (float)(length * 0.5);
            ink.elapsed = 10.0 * length; // Long soaked.
            opacity = 1.0f - ease(0.0f, 0.5f, p);
        }
        if (opacity > 0.0f)
        {
            const auto fromClip = keyed(transition.fromClip);
            const auto image = placedPicture(fromClip, textClip(snapshot, layer, fromClip, request, &ink), request.quality);
            if (image.isValid())
            {
                g.setOpacity(opacity);
                g.drawImageAt(image, 0, 0);
            }
        }
    }
    if (transition.toClip >= 0)
    {
        TextInk ink;
        ink.direction = transition.direction;
        ink.amount = 1.0f - ease(0.72f, 1.0f, p);
        ink.absorb = (float)(length * 0.6);
        ink.elapsed = juce::jmax(0.0, request.time - transition.begin);
        const auto toClip = keyed(transition.toClip);
        const auto image = placedPicture(toClip, textClip(snapshot, layer, toClip, request, &ink), request.quality);
        if (image.isValid())
        {
            g.setOpacity(1.0f);
            g.drawImageAt(image, 0, 0);
        }
    }
    return result;
}

juce::Image Renderer::renderClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& unkeyed, const FrameRequest& request)
{
    const Frame frame(*this);
    // Its keyframed settings at their values now.
    const ClipView keyed = unkeyed.keys.empty() ? ClipView() : unkeyed.keyedAt(request.time);
    const ClipView& clip = unkeyed.keys.empty() ? unkeyed : keyed;
    juce::Image picture;
    switch (layer.kind)
    {
        case LayerKind::text:
        {
            bool placed = false;
            picture = textClip(snapshot, layer, clip, request, nullptr, &placed);
            picture = placed ? faded(picture, clip.alpha) : placedPicture(clip, picture, request.quality);
            break;
        }
        case LayerKind::audio: return {}; // Sound: no picture.
        case LayerKind::video:
        default: picture = videoClip(snapshot, clip, request, clip.cutout && clip.id != request.unmaskedClip); break;
    }
    // Its fades (in from its start, out to its end).
    if (const float fade = clip.fadeAt(request.time); fade < 1.0f && picture.isValid())
    {
        picture = picture.createCopy(); // (A picture kept elsewhere stays as it is.)
        picture.multiplyAllAlphas(juce::jmax(0.0f, fade));
    }
    return picture;
}

juce::Image Renderer::renderLayer(const TimingSnapshot& snapshot, const LayerView& layer, const FrameRequest& request)
{
    const Frame frame(*this);
    // A transition on the layer now: its two clips (or one and nothing), combined.
    for (const auto& transition : snapshot.transitions)
        if (transition.layer == layer.id && transition.covers(request.time))
        {
            if (layer.kind == LayerKind::text && transition.kind == TransitionKind::watercolor)
                return textWatercolor(snapshot, layer, transition, request);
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
            // Cut-outs: the subject's own Watercolor stage (on its shape).
            inputs.subject = (transition.fromClip < 0 || layer.clips[(size_t)transition.fromClip].cutout)
                          && (transition.toClip < 0 || layer.clips[(size_t)transition.toClip].cutout)
                          && (transition.fromClip >= 0 || transition.toClip >= 0);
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
        const bool visualSolo = snapshot.visualSolo();
        for (const auto& layer : snapshot.layers)
        {
            if (!layer.visible || layer.opacity <= 0.0f || layer.kind == LayerKind::audio) continue; // (Sound: no picture.)
            if (visualSolo && !layer.solo) continue; // Others soloed.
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

    juce::Image result(juce::Image::ARGB, width, height, !transparent ? false : true, RenderKit::LayerImageType());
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
