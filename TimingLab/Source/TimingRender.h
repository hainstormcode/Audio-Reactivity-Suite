#pragma once

#include <juce_graphics/juce_graphics.h>
#include "LyricRenderContext.h"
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
//    Maker's renderer, its background keyed out; a cut-out (a video clip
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
    bool waitForTracking = false;  // A cut-out's frame not tracked yet: wait for it (the export).
};

// Renders frames of a project's snapshot. It keeps its own video readers,
// so each user of it (the preview, the export) has a renderer of its own,
// used by one thread. Readers are pooled by file, as video editors pool
// their decoders: however many clips use a file (copies pasted along the
// timeline), a reader of it is shared by the clips that take turns, and a
// second one opens only for two clips of it in one frame (a transition
// between them). A clip keeps the reader it last read with (it reads on
// from where it was), else takes the idle one of its file nearest in time.
// A lyric chunk's Input gain (Macros): the sound its effects hear, that
// many decibels louder or quieter. The band levels are scaled (and held to
// 0-1, as levels are); the visualizers' sound is a scaled copy (its LUFS
// moved by the gain). 0 dB: the same sound, not copied.
struct HeardSound
{
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
    std::shared_ptr<const AudioVisualFrame> audio;
};
HeardSound withInputGain(float decibels, float bass, float mid, float treble, std::shared_ptr<const AudioVisualFrame> audio);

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
// A tracked matte's cover: scaled up from its grid onto the frame placed by
// `frameToOutput`, its edge snapped to `picture` (the placed frame), then
// grown or shrunk, feathered and inverted as `edge` says.
std::vector<float> matteCover(const Roto::Matte& matte, const Roto::Grid& grid, const juce::AffineTransform& frameToOutput,
                              int frameWidth, int frameHeight, const juce::Image& picture, const Mask& edge, int width, int height);
}
