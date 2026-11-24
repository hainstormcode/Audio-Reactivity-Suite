#pragma once

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include "VideoReader.h"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

// Masking's rotoscoping (the masking brush), as video editors' rotoscoping
// brushes work: strokes painted roughly inside a subject on a frame (and,
// with Option, over what is not it) say what the subject is; the frame is cut
// along the subject's edge from that, and the cut is carried through every
// frame of the clip. It works on the video file's own frames: a clip's
// effects (and the preview while painting) never change what it finds.
//
// - A frame is cut by graph cut: each pixel's colour against models of the
//   subject's colours and the background's (Gaussian mixtures, refined over
//   a few passes as GrabCut does), the edge drawn where neighbouring pixels
//   differ, the strokes held as they are. Then the edge is cut again with
//   local colours (below): a stretch of the edge is decided by what is on
//   either side of it just there.
// - The cut moves to the next frame along the picture's motion (optical
//   flow, pyramidal Lucas-Kanade, measured around the subject, checked
//   against the subject's motion as a whole where the two disagree), and is
//   cut again there as Video SnapCut (Bai et al. 2009) does: overlapping
//   windows along the moved edge, each with colour models of its own learnt
//   from the previous frame, decide the edge where they told the subject
//   from its surroundings there, and the moved shape decides where they could
//   not (where the picture shows no edge, the cut may follow the moved one).
// - A rim just outside the subject in colours unlike the background beside
//   it (an ink outline, a dark edge) goes with the subject, so drawn
//   animation keeps its outlines frame after frame.
// - The first frame painted is the base: tracking runs from it to both ends
//   of the clip. Strokes on another frame correct the cut there (added to
//   the shape that arrived), and the frames on from it, away from the base.
//
// Frames are cut small (at most 640 pixels across), each a matte of 0..255,
// kept compressed in a cache file per stretch of tracking (named for what it
// depends on, so nothing is cut twice and a correction cuts only the frames
// after it). The render scales a matte up to the frame, its edge snapped to
// the picture's (a guided filter), then feathers, grows or shrinks it.
namespace Roto
{
// A stroke: points as shares (0..1) of the upright frame, its radius a share
// of the frame's height. `keep`: the subject (else: not the subject).
struct Stroke
{
    bool keep = true;
    float radius = 0.03f;
    std::vector<juce::Point<float>> points;
    bool operator==(const Stroke& other) const { return keep == other.keep && radius == other.radius && points == other.points; }
};

// The strokes painted on one frame (`time`: seconds into the media file).
struct Key
{
    double time = 0.0;
    std::vector<Stroke> strokes;
    // The frame's cut as it was shown when its strokes were painted (grid-
    // sized, 0..255), kept with the project: tracking uses it as it is for
    // this frame instead of cutting the frame again, so a painted frame
    // always comes back as it looked while it was painted. Null: cut from
    // the strokes (projects from before, or strokes changed since).
    std::shared_ptr<const std::vector<juce::uint8>> cut;
    int cutWidth = 0, cutHeight = 0;
    bool operator==(const Key& other) const
    {
        return time == other.time && strokes == other.strokes && cutWidth == other.cutWidth && cutHeight == other.cutHeight
            && ((cut == nullptr) == (other.cut == nullptr)) && (cut == nullptr || *cut == *other.cut);
    }
};
// What a kept cut was made from: its strokes, the spread and the grid's
// size. A cut whose signature is no longer its key's is not used.
juce::uint64 cutSignature(const std::vector<Stroke>& strokes, float spread, int width, int height);
// A cut as text for the project file (compressed), and back (null unless it is `width` x `height`).
juce::String cutToString(const std::vector<juce::uint8>& matte);
std::shared_ptr<const std::vector<juce::uint8>> cutFromString(const juce::String& text, int width, int height);

// A clip's strokes: the keys in time order, and the base (where tracking
// starts from: the key painted first).
struct Brush
{
    std::vector<Key> keys;
    double baseTime = -1.0;
    // How far the cut spreads from the strokes (0: hardly past them, 0.5 as
    // it starts, 1: as far as the colours carry it).
    float spread = 0.5f;
    bool empty() const;
    bool operator==(const Brush& other) const { return keys == other.keys && baseTime == other.baseTime && spread == other.spread; }
    // The key at a frame (within half a frame of `time`), or null.
    const Key* keyNear(double time, double fps) const;

    static juce::String strokeToString(const Stroke& stroke);
    static Stroke strokeFromString(const juce::String& text);
};

// The small frames the cut is made on.
struct Grid
{
    int width = 0, height = 0;
    double fps = 30.0;
};
Grid gridFor(const VideoInfo& info);
// The frame a moment of the file falls in (a key's time is the middle of its frame).
inline juce::int64 frameAt(double seconds, double fps) { return (juce::int64)std::floor(seconds * fps + 1.0e-4); }
// Frames are numbered by when the reader says they start (getFrameTime),
// and the tracker reads frame k at the middle of its slot (readTime): so the
// tracker, the render and the brush agree on which picture frame k is,
// whatever time the file's first frame starts at (a file whose frames start
// a little after the slots they fall in had its mattes a frame out: one
// frame's cut shown over the next).
inline juce::int64 frameStarting(double frameStart, double fps) { return (juce::int64)std::floor(frameStart * fps + 0.5); }
inline double readTime(juce::int64 frame, double fps) { return ((double)frame + 0.5) / fps; }

// A stretch of frames tracked one way from where it starts.
struct Span
{
    juce::uint64 hash = 0;      // What its frames depend on (names its cache file).
    juce::int64 start = 0;      // Its first frame.
    int direction = 1;          // 1: on from there; -1: back from there.
    juce::int64 length = 0;     // Frames in it.
    int key = -1;               // The key it starts at (into the plan's keys), or -1 (the base's backward stretch).
    bool fromBase = false;      // It starts at the base: the strokes alone cut its first frame.
    bool contains(juce::int64 frame) const
    {
        const auto offset = (frame - start) * direction;
        return offset >= 0 && offset < length;
    }
};

// How a clip's strokes are tracked: its frames, and the stretches in the
// order they are worked out (the base's on, the keys after it, then the
// base's back, the keys before it).
struct Plan
{
    juce::File media;
    Grid grid;
    juce::int64 firstFrame = 0, lastFrame = 0; // The clip's frames (and any key outside them).
    std::vector<Key> keys;                     // One a frame, in time order.
    std::vector<juce::int64> keyFrames;
    int base = -1;
    float spread = 0.5f;
    std::vector<Span> spans;
    juce::uint64 id = 0;                       // The whole plan.
    // Cut by the model (SAM 2: SubjectModel.h), when it is installed and can
    // run (Model::usable); else by colours and motion (the cuts below).
    bool model = false;
    double fileFps = 30.0;                     // The file's own frame rate (its frames, not the slots').

    // The stretch with a frame in it, or -1.
    int spanOf(juce::int64 frame) const;
    juce::int64 frameCount() const { return lastFrame - firstFrame + 1; }
};
// The plan for a clip of `media` shown from `inSeconds` to `outSeconds` into
// it (null without strokes to keep).
std::shared_ptr<const Plan> makePlan(const juce::File& media, const VideoInfo& info, const Brush& brush, double inSeconds,
                                     double outSeconds);

// A cut frame: grid-sized, 0 (not the subject) to 255.
using Matte = std::vector<juce::uint8>;

// A picture to cut: grid-sized, its colours (0..255, three a pixel) and its brightness.
struct Picture
{
    int width = 0, height = 0;
    std::vector<float> rgb, grey;
    double time = -1.0; // When the file's frame it is starts (-1: not from a file).
    static Picture fromImage(const juce::Image& image, int width, int height);
};

// --- The cut (exposed for the checks) ----------------------------------------------------------
// A frame cut from its strokes alone.
// (`passes`: of refining the colour models; fewer is quicker, for the live cut while painting.)
// `spread`: how far the cut spreads from the strokes (Brush::spread).
Matte cutFromStrokes(const Picture& picture, const std::vector<Stroke>& strokes, int passes = 3, float spread = 0.5f);
// The next frame's cut: the previous frame's moved along the motion between
// them and cut again; `strokes` (a key's, or none) correct it.
// `reference`: the subject's colours where its stretch of tracking began
// (subjectColours), so they hold it to what was painted (else what drifts
// in is learnt as the subject, and it grows into its surroundings).
Matte cutFromPrevious(const Picture& previous, const Matte& previousMatte, const Picture& next,
                      const std::vector<Stroke>* strokes = nullptr, const std::vector<float>* reference = nullptr,
                      float spread = 0.5f);
std::vector<float> subjectColours(const Picture& picture, const Matte& matte);
// The next frame is another shot (a hard cut): tracking stops there (the
// subject shows nothing on until strokes on that shot say what it is).
bool isHardCut(const Picture& previous, const Picture& next);
// The strokes as two masks on the grid: what is the subject, and what is not.
void rasterise(const std::vector<Stroke>& strokes, int width, int height, std::vector<juce::uint8>& keep,
               std::vector<juce::uint8>& remove);

// --- The model's cut (SAM 2: SubjectModel.h) ---------------------------------------------------------
// Masking with the model: a frame's strokes become clicks (along each stroke,
// the subject's, and the Option strokes' as not), the model outlines what
// they are on, and more clicks go where its outline misses what was painted
// (as a person clicking SAM would). From the frame painted first it follows
// the subject by what it remembers of it; strokes on later frames correct
// it there and are remembered too. Its outline (at a quarter of 512 squeezed
// across the frame) is settled on the picture's own edges on the grid (a
// graph cut: the model decides where it is sure, the picture where it is not).
// The spread chooses between its answers (lower: the part painted on, such
// as a shirt; higher: the whole subject) and moves its edge a little.
//
// A frame read for the model and the grid both: as large as this.
juce::Point<int> readSizeFor(const Grid& grid, bool model);
// A frame's features for the model (encoded once, cut again as strokes come).
struct ModelFrame;
std::shared_ptr<const ModelFrame> encodeForModel(const juce::Image& frame);
// A frame cut by the model from its strokes (null features: nothing).
// `arrived` (or null): the cut tracked to this frame, or a neighbour's, which
// the strokes correct (the tracking itself also remembers the frames before).
Matte modelCut(const ModelFrame& frame, const Picture& picture, const std::vector<Stroke>& strokes, const Matte* arrived, float spread);

// --- The tracker -------------------------------------------------------------------------------------
// Tracks clips' strokes in the background and keeps the frames cut. Shared:
// the window, the preview and the export each hold it
// (juce::SharedResourcePointer), and its threads stop with the last.
// Changes (new frames cut) are told on the message thread.
class Tracker : public juce::ChangeBroadcaster
{
public:
    Tracker();
    ~Tracker() override;

    // Tracks a clip's plan (`owner`: the clip; a new plan for it stops the
    // one before). Frames cut already are kept: nothing is cut twice.
    void track(const std::shared_ptr<const Plan>& plan, const juce::String& owner);
    // Stops tracking for a clip.
    void stop(const juce::String& owner);
    // A frame's matte, once it is cut (null before). Any thread.
    std::shared_ptr<const Matte> matte(const Plan& plan, juce::int64 frame);
    // How far a plan is cut (0..1), and whether a clip's tracking is running.
    float progress(const Plan& plan);
    bool isTracking(const juce::String& owner) const;
    // Whether a plan's own tracking is under way (running or queued, not
    // stopped, replaced or finished): its frames not cut yet may still come.
    bool isTracking(const Plan& plan) const;
    bool isBusy() const;
    // Changes with every frame cut.
    int getVersion() const { return version.load(); }
    // Waits for every tracking to finish (the checks).
    void waitUntilIdle(int timeoutMs = 120000);

    // The checks keep their cuts in a folder of their own.
    static void setCacheFolderForTesting(const juce::File& folder);
    static juce::File cacheFolder();

private:
    struct SpanData;
    struct Job;
    std::map<juce::uint64, std::shared_ptr<SpanData>> spans;
    mutable std::mutex spansLock;
    std::map<juce::String, std::shared_ptr<Job>> jobs;
    mutable std::mutex jobsLock;
    juce::ThreadPool pool { 2 };
    std::atomic<int> version { 0 };

    std::shared_ptr<SpanData> spanData(juce::uint64 hash, const Grid& grid);
    // What the model kept of a frame cut (its object pointer and score), or empty.
    std::vector<float> record(const Plan& plan, juce::int64 frame);
    void run(const std::shared_ptr<Job>& job, bool forward);
    void runModel(const std::shared_ptr<Job>& job, bool forward, VideoReader& reader);
    friend struct Job;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Tracker)
};
}
