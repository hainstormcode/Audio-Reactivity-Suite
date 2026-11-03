#pragma once

#include <juce_graphics/juce_graphics.h>
#include "LyricRenderContext.h"
#include "TimingSnapshot.h"
#include "VideoReader.h"
#include <list>
#include <memory>

struct AudioVisualFrame;

// Timing Lab's frames (TIMING_LAB.md, "How a frame is made"):
// 1. each layer from the bottom up, its clip on show (two, combined, during
//    a transition) laid over what is below: a video clip's picture placed in
//    the frame through its Clip Effects; a lyric chunk through Lyric Video
//    Maker's renderer, its background keyed out; a subject clip, its source's
//    picture through its mask and then its own Clip Effects;
// 2. then Project Design over the whole picture: the background colour and
//    backdrop under it, the camera, light leak, scene tint, vignette,
//    letterbox and grade over it.
// Movement (audio response, beat pulses, drops, repetition) moves each clip's
// look as it renders, and the camera.
namespace TimingRender
{
struct FrameRequest
{
    double time = 0.0;             // Timeline seconds.
    int width = 1280, height = 720;
    float quality = 1.0f;          // Preview quality (the raster is already this much smaller); 1: export.
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
    std::shared_ptr<const AudioVisualFrame> audio; // For visualizers.
    double beat = 0.0;             // Musical time in quarter notes, when known.
    bool beatValid = false;
    int threads = 0;
    bool opaque = false;           // No alpha, whatever Project Design says (an export to MP4).
};

// Renders frames of a project's snapshot. It keeps its own video readers
// (one for each clip it shows, reading on as time goes on), so each user of
// it (the preview, the export) has a renderer of its own, used by one thread.
class Renderer
{
public:
    Renderer();
    ~Renderer();

    juce::Image render(const TimingSnapshot& snapshot, const FrameRequest& request);

    // One layer's picture at a moment, without Project Design over it
    // (premultiplied ARGB; transparent where nothing shows).
    juce::Image renderLayer(const TimingSnapshot& snapshot, const LayerView& layer, const FrameRequest& request);

    // A clip's picture at a moment (as renderLayer shows it, no transition).
    juce::Image renderClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request);

    // Lets go of the video files (a project was closed, a file changed).
    void closeReaders();

private:
    struct OpenReader
    {
        juce::String key;
        juce::File file;
        std::unique_ptr<VideoReader> reader;
    };
    std::list<OpenReader> readers; // Most recently used first.
    static constexpr size_t maximumReaders = 10;
    VideoReader* readerFor(const juce::String& key, const MediaView& media);

    juce::Image videoClip(const TimingSnapshot& snapshot, const ClipView& clip, const FrameRequest& request, bool masked);
    juce::Image textClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request);
};

// Where a clip's picture (`sourceWidth` x `sourceHeight`, upright) sits in a
// frame of `width` x `height`: its fit, scale, position and turn.
juce::AffineTransform placement(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height);

// Project Design over the layers (premultiplied, the frame's size).
juce::Image projectPass(const juce::Image& layers, const LookParams& design, bool opaque, int threads);

// A clip's look resolved for a moment: the project's design merged, the
// quick macros and bypasses applied, and Movement (audio response, beat
// pulses, drops, repetition) moving it.
LookParams resolvedLook(const LookParams& clipLook, const LookParams& design, const LyricRenderContext& context,
                        float bass, float mid, float treble);

// A mask's cover at a moment (0..1 a pixel, `width` x `height`), its outline
// placed by `frameToOutput` (from the upright picture's pixels, which are
// `frameWidth` x `frameHeight`).
std::vector<float> maskCover(const Mask& mask, double sourceTime, const juce::AffineTransform& frameToOutput,
                             int frameWidth, int frameHeight, int width, int height);
}
