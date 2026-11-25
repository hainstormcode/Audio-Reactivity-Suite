#pragma once

#include <juce_graphics/juce_graphics.h>
#include "LyricRenderContext.h"
#include "RenderKit.h"
#include "TimingSnapshot.h"
#include "VideoReader.h"
#include <list>
#include <map>
#include <memory>

struct AudioVisualFrame;

// Timing Lab's frames (TIMING_LAB.md, "How a frame is made"):
// 1. each layer from the bottom up, its clip on show (two, combined, during
//    a transition) laid over what is below: a video clip's picture placed in
//    the frame through its Clip Effects; a lyric chunk through Lyric Video
//    Maker's renderer, its background keyed out; a visualizer clip through
//    Audio Playground's (the same renderer, no words: its visualizers drawn
//    from the song), its background keyed out; a cut-out (a video clip
//    from Masking), only its subject, through its tracked matte;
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
    double frameRate = 30.0;       // The video's: Font spam shows a font per frame of it.
    int threads = 0;
    bool opaque = false;           // No alpha, whatever Project Design says (an export to MP4).
    juce::String unmaskedClip;     // A cut-out shown whole (Masking paints on it).
    bool cacheFrames = false;      // Video frames kept in, and taken from, the preview's FrameCache.
    bool waitForTracking = false;  // A cut-out's frame not tracked yet: wait for it (the export).
    // Set when the export is cancelled: a frame waiting for tracking stops waiting.
    const std::atomic<bool>* cancelled = nullptr;
    // Counts the cut-out frames drawn without their subject (never tracked,
    // or still not tracked when the wait ran out), when given.
    std::atomic<int>* untrackedFrames = nullptr;
};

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
    // The frame of its file each cut-out showed last (Masking paints on the frame on show).
    const std::map<juce::String, juce::int64>& getShownFrames() const { return shownFrames; }

private:
    struct OpenReader
    {
        juce::String clip;      // The clip it read for last.
        juce::File file;
        double time = 0.0;      // Where in the file it read last.
        juce::int64 frame = -1; // The frame it read in last.
        std::unique_ptr<VideoReader> reader;
    };
    std::list<OpenReader> readers; // Most recently used first.
    std::map<juce::String, juce::int64> shownFrames;
    juce::SharedResourcePointer<Roto::Tracker> tracker; // Cut-outs' tracked mattes.
    static constexpr size_t maximumReaders = 10;
    // The frame being rendered (a render, renderLayer or renderClip from outside).
    juce::int64 frameNumber = 0;
    int depth = 0;
    struct Frame
    {
        explicit Frame(Renderer& r) : renderer(r)
        {
            if (renderer.depth++ == 0)
            {
                ++renderer.frameNumber;
                renderer.shownFrames.clear(); // (Only what this frame shows.)
            }
        }
        ~Frame() { --renderer.depth; }
        Renderer& renderer;
    };
    VideoReader* readerFor(const juce::String& clipId, const MediaView& media, double sourceTime);

public:
    // The readers open (the checks).
    int getOpenReaders() const { return (int)readers.size(); }

private:

    juce::Image videoClip(const TimingSnapshot& snapshot, const ClipView& clip, const FrameRequest& request, bool masked);
    // A Watercolor transition on a lyric chunk: Lyric Video Maker's own
    // Watercolor stage, its paint arriving from `arrival` seconds on the
    // timeline (or, `draining`, leaving: soaking back out by `arrival`).
    struct TextInk
    {
        float amount = 1.0f;     // Watercolor blend.
        double elapsed = 0.0;    // Seconds into the arrival.
        float absorb = 1.0f;     // Its absorb time.
        float direction = 0.0f;  // Its arrival angle.
    };
    // A lyric chunk's picture. With `placedInside`, it may come already in
    // its Position (the words drawn placed, the glow and texture made after:
    // LyricRenderContext::wordsTransform), and says so; else it is the
    // unplaced frame, for placedPicture.
    juce::Image textClip(const TimingSnapshot& snapshot, const LayerView& layer, const ClipView& clip, const FrameRequest& request,
                         const TextInk* ink = nullptr, bool* placedInside = nullptr);
    // A visualizer clip's picture: the frame as Audio Playground draws its
    // look (unplaced, for placedPicture).
    juce::Image visualizerClip(const TimingSnapshot& snapshot, const ClipView& clip, const FrameRequest& request);
    juce::Image textWatercolor(const TimingSnapshot& snapshot, const LayerView& layer, const TransitionView& transition,
                               const FrameRequest& request);
};

// Where a clip's picture (`sourceWidth` x `sourceHeight`, upright) sits in a
// frame of `width` x `height`: its fit, scale, position and turn.
// How much a fit scales a picture to the frame (across, and down).
juce::Point<float> fitScale(ClipFit fit, int sourceWidth, int sourceHeight, int width, int height);
juce::AffineTransform placement(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height);
// The part of a clip's picture its crop keeps (in the picture's pixels), and
// that part's outline where it sits in the frame.
juce::Rectangle<float> cropOf(const ClipView& clip, int sourceWidth, int sourceHeight);
juce::Path placedOutline(const ClipView& clip, int sourceWidth, int sourceHeight, int width, int height);
// A frame-sized picture (a lyric chunk's line) moved, scaled, turned,
// flipped, cropped and faded as its clip's placement says.
juce::Image placedPicture(const ClipView& clip, const juce::Image& picture, float quality);

// A video frame through a clip's own colour grade (its look's grade
// controls; no LUT), premultiplied ARGB; as it was when the grade does nothing.
juce::Image gradedFrame(const juce::Image& frame, const CreativeEffects& effects, int threads = 0);

// Project Design over the layers (premultiplied, the frame's size).
juce::Image projectPass(const juce::Image& layers, const LookParams& design, bool opaque, int threads);

// A clip's look resolved for a moment: the project's design merged, the
// quick macros and bypasses applied, and Movement (audio response, beat
// pulses, drops, repetition) moving it.
LookParams resolvedLook(const LookParams& clipLook, const LookParams& design, const LyricRenderContext& context,
                        float bass, float mid, float treble);

// A mask's cover at a moment (0..1 a pixel, `width` x `height`), its outline
// placed by `frameToOutput` (from the upright picture's pixels, which are
// `frameWidth` x `frameHeight`). `threads`: the most render threads it may
// use (0: all).
RenderKit::LayerChannel maskCover(const Mask& mask, double sourceTime, const juce::AffineTransform& frameToOutput,
                                  int frameWidth, int frameHeight, int width, int height, int threads = 0);
// A tracked matte's cover: scaled up from its grid onto the frame placed by
// `frameToOutput`, its edge snapped to `picture` (the placed frame), then
// grown or shrunk, feathered and inverted as `edge` says. Its passes go row
// by row (and column strip by column strip) on the render threads, at most
// `threads` (0: all), and give the same cover however many there are; its
// layers come from LayerMemory, so a frame of the same size as the last
// takes no fresh memory.
RenderKit::LayerChannel matteCover(const Roto::Matte& matte, const Roto::Grid& grid, const juce::AffineTransform& frameToOutput,
                                   int frameWidth, int frameHeight, const juce::Image& picture, const Mask& edge, int width, int height,
                                   int threads = 0);
}
