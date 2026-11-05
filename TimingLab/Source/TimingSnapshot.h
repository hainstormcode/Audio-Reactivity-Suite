#pragma once

#include "LookControls.h"
#include "LookParams.h"
#include "LyricManager.h"
#include "RotoBrush.h"
#include "TimingMask.h"
#include "VideoReader.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

// Timing Lab's project as the preview and the export render it: made from
// the project (TimingProject::getSnapshot) on the message thread, then never
// changed, so render threads share it. Timing is resolved: each layer's
// timed clips in time order, each with its end; each transition with its
// stretch of time.

// audio: a track of sound from video files (a clip's "Use its audio"), mixed with the song.
// (subject: only in projects from before cut-outs, made video tracks when they load.)
enum class LayerKind { video, text, subject, audio };
enum class TransitionKind { dissolve, swipe, channel, tear, watercolor, paper,
                            // For subjects entering (SubjectEntrances.h).
                            chalk, silkscreen, rotoscope, smoke, pixelSort, neon, stainedGlass, chrono,
                            popUp, hologram, rorschach, terminal, filmBurn, polaroid, crossStitch };
enum class ClipFit { fill, fit, stretch };

namespace TimingNames
{
inline juce::String layerKind(LayerKind kind)
{
    return kind == LayerKind::text ? "text" : kind == LayerKind::subject ? "subject" : kind == LayerKind::audio ? "audio" : "video";
}
inline LayerKind layerKind(const juce::String& name)
{
    return name == "text" ? LayerKind::text : name == "subject" ? LayerKind::subject : name == "audio" ? LayerKind::audio : LayerKind::video;
}
inline constexpr TransitionKind allTransitions[] { TransitionKind::dissolve, TransitionKind::swipe, TransitionKind::channel,
                                                   TransitionKind::tear, TransitionKind::watercolor, TransitionKind::paper,
                                                   TransitionKind::chalk, TransitionKind::silkscreen, TransitionKind::rotoscope,
                                                   TransitionKind::smoke, TransitionKind::pixelSort, TransitionKind::neon,
                                                   TransitionKind::stainedGlass, TransitionKind::chrono, TransitionKind::popUp,
                                                   TransitionKind::hologram, TransitionKind::rorschach, TransitionKind::terminal,
                                                   TransitionKind::filmBurn, TransitionKind::polaroid, TransitionKind::crossStitch };
inline constexpr int transitionCount = (int)(sizeof(allTransitions) / sizeof(allTransitions[0]));
// The first of those made for subjects entering.
inline bool isEntrance(TransitionKind kind) { return (int)kind >= (int)TransitionKind::chalk; }
inline juce::String transitionKind(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::swipe: return "swipe";
        case TransitionKind::channel: return "channel";
        case TransitionKind::tear: return "tear";
        case TransitionKind::watercolor: return "watercolor";
        case TransitionKind::paper: return "paper";
        case TransitionKind::chalk: return "chalk";
        case TransitionKind::silkscreen: return "silkscreen";
        case TransitionKind::rotoscope: return "rotoscope";
        case TransitionKind::smoke: return "smoke";
        case TransitionKind::pixelSort: return "pixelsort";
        case TransitionKind::neon: return "neon";
        case TransitionKind::stainedGlass: return "stainedglass";
        case TransitionKind::chrono: return "chrono";
        case TransitionKind::popUp: return "popup";
        case TransitionKind::hologram: return "hologram";
        case TransitionKind::rorschach: return "rorschach";
        case TransitionKind::terminal: return "terminal";
        case TransitionKind::filmBurn: return "filmburn";
        case TransitionKind::polaroid: return "polaroid";
        case TransitionKind::crossStitch: return "crossstitch";
        default: return "dissolve";
    }
}
inline TransitionKind transitionKind(const juce::String& name)
{
    for (const auto kind : allTransitions)
        if (transitionKind(kind) == name) return kind;
    return TransitionKind::dissolve;
}
// What the window calls them.
inline juce::String transitionTitle(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::swipe: return "Weighted swipe";
        case TransitionKind::channel: return "CRT channel";
        case TransitionKind::tear: return "Tape tear";
        case TransitionKind::watercolor: return "Watercolor";
        case TransitionKind::paper: return "Cut paper";
        case TransitionKind::chalk: return "Chalk outline";
        case TransitionKind::silkscreen: return "Silkscreen pull";
        case TransitionKind::rotoscope: return "Rotoscope sketch";
        case TransitionKind::smoke: return "Smoke conjuring";
        case TransitionKind::pixelSort: return "Pixel-sort drip";
        case TransitionKind::neon: return "Neon ignition";
        case TransitionKind::stainedGlass: return "Stained glass dawn";
        case TransitionKind::chrono: return "Chronophotograph";
        case TransitionKind::popUp: return "Pop-up book";
        case TransitionKind::hologram: return "Hologram projection";
        case TransitionKind::rorschach: return "Rorschach blot";
        case TransitionKind::terminal: return "Terminal type-in";
        case TransitionKind::filmBurn: return "Film burn";
        case TransitionKind::polaroid: return "Polaroid develop";
        case TransitionKind::crossStitch: return "Cross-stitch";
        default: return "Dissolve";
    }
}
inline juce::String fit(ClipFit fit) { return fit == ClipFit::fit ? "fit" : fit == ClipFit::stretch ? "stretch" : "fill"; }
inline ClipFit fit(const juce::String& name) { return name == "fit" ? ClipFit::fit : name == "stretch" ? ClipFit::stretch : ClipFit::fill; }
}

struct MediaView
{
    juce::String id;
    juce::File file;
    VideoInfo info;
};

// Keyframes (Clip Effects): a setting's value at moments of a clip, in
// seconds from its start (so they move with it). Between two keys the value
// moves in a straight line, unless a key is smooth: then it eases out of
// and into that key (a curve, flat at the key).
struct Keyframe
{
    double time = 0.0;
    float value = 0.0f;
    bool operator==(const Keyframe& other) const { return time == other.time && value == other.value; }
};

struct KeyTrack
{
    juce::String param;                  // A look control's id, or a placement: scale, x, y, angle, alpha (opacity).
    const LookControl* control = nullptr; // The look control (null: a placement).
    std::vector<Keyframe> keys;          // In time order.

    float valueAt(double time) const
    {
        if (keys.empty()) return 0.0f;
        if (time <= keys.front().time) return keys.front().value;
        if (time >= keys.back().time) return keys.back().value;
        size_t i = 0;
        while (i + 2 < keys.size() && keys[i + 1].time <= time) ++i;
        const auto& a = keys[i];
        const auto& b = keys[i + 1];
        // In a straight line between them.
        const double t = (time - a.time) / std::max(1.0e-9, b.time - a.time);
        return (float)(a.value + (b.value - a.value) * t);
    }
};

namespace ClipKeys
{
// The placement settings that take keyframes (beside the look's controls).
inline const juce::StringArray& placements()
{
    static const juce::StringArray names { "scale", "x", "y", "angle", "alpha" };
    return names;
}
inline bool isPlacement(const juce::String& param) { return placements().contains(param); }
// Look controls that take keyframes: those with a slider (not toggles or choices).
inline bool keyable(const LookControl& control) { return !control.stepped(); }
}

struct ClipView
{
    juce::String id;
    int scriptIndex = 0;             // Its place in its layer's script.
    double start = 0.0, end = 0.0;   // On the timeline, in seconds.
    bool endSet = false;             // Its end was set by hand (not where the next clip starts).
    // Fades (any clip): seconds from its start it fades in over, and before
    // its end it fades out over (its picture's opacity, or its sound's volume).
    double fadeIn = 0.0, fadeOut = 0.0;
    // How far faded in at a moment of the timeline (0..1, 1: not faded).
    float fadeAt(double time) const
    {
        float share = 1.0f;
        if (fadeIn > 1.0e-4) share = juce::jmin(share, (float)juce::jlimit(0.0, 1.0, (time - start) / fadeIn));
        if (fadeOut > 1.0e-4) share = juce::jmin(share, (float)juce::jlimit(0.0, 1.0, (end - time) / fadeOut));
        return share;
    }

    // Video clips and audio clips (and subject clips: their source clip's).
    float gain = 1.0f;               // Audio clips: their volume (1 as the file is).
    bool linked = false;             // Audio clips: moving with the video clip their sound came from.
    int media = -1;                  // Into TimingSnapshot::media (-1: missing).
    double in = 0.0, out = -1.0;     // Seconds into the media (out < 0: its end).
    double speed = 1.0;
    bool loop = false;               // When the media runs out: loop it (else hold its last frame).
    ClipFit fit = ClipFit::fill;
    float scale = 1.0f, x = 0.0f, y = 0.0f, angle = 0.0f; // Placement: x, y as shares of the frame.
    float alpha = 1.0f;              // Placement: its opacity (0..1).

    // Lyric chunks.
    juce::String text, section, marks;

    // Cut-outs (Masking): only the subject shows, as Roto Brush tracked it
    // (`roto`: how, null before anything is painted), or as an outline drawn
    // point by point (projects from before Roto Brush); `mask`: its edge.
    bool cutout = false;
    Mask mask;
    std::shared_ptr<const Roto::Plan> roto;

    LookParams look;                 // Clip Effects (the project's design is merged at render).
    std::vector<KeyTrack> keys;      // Keyframed settings (their values here: at the clip's start).

    // The clip at a moment of the timeline: its keyframed settings at their values then.
    ClipView keyedAt(double time) const
    {
        ClipView at = *this;
        const double local = time - start;
        for (const auto& track : keys)
        {
            const float value = track.valueAt(local);
            if (track.control != nullptr) track.control->ref(at.look) = value;
            else if (track.param == "scale") at.scale = std::clamp(value, 0.05f, 20.0f);
            else if (track.param == "x") at.x = std::clamp(value, -4.0f, 4.0f);
            else if (track.param == "y") at.y = std::clamp(value, -4.0f, 4.0f);
            else if (track.param == "angle") at.angle = value;
            else if (track.param == "alpha") at.alpha = std::clamp(value, 0.0f, 1.0f);
        }
        return at;
    }

    double length() const { return end - start; }
    // Seconds into the media at a moment of the timeline. Before the clip
    // starts and after it ends (in a transition) it holds its first and last
    // frames: the media beyond its in and out is another shot (Subdivide
    // cuts at hard cuts). The frame that starts at its out point is the next
    // part's, so its last frame is the one just before.
    double sourceTimeAt(double time, double mediaDuration) const
    {
        const double last = out >= 0.0 ? juce::jmin(out, mediaDuration) : mediaDuration;
        const double end = juce::jmax(in, last - 5.0e-4);
        const double into = in + (time - start) * speed;
        if (loop && last > in + 1.0e-3 && into > end)
            return juce::jlimit(in, end, in + std::fmod(into - in, last - in));
        return juce::jlimit(in, end, into);
    }
};

struct LayerView
{
    juce::String id, name;
    LayerKind kind = LayerKind::video;
    bool visible = true;
    bool solo = false;               // Soloed: only soloed layers of its sort (pictures, or sound) play.
    float opacity = 1.0f;
    std::vector<ClipView> clips;     // Timed clips, in time order.
    // Lyric layers: every line in script order with its start (-1 untimed),
    // for the lyric renderer's context (repeats, the line before).
    std::vector<LyricEvent> script;

    // The clip on show at `time` (an index into clips), or -1.
    int clipAt(double time) const
    {
        for (int i = (int)clips.size() - 1; i >= 0; --i)
            if (time >= clips[(size_t)i].start && time < clips[(size_t)i].end) return i;
        return -1;
    }
    int clipIndex(const juce::String& id) const
    {
        for (size_t i = 0; i < clips.size(); ++i)
            if (clips[i].id == id) return (int)i;
        return -1;
    }
};

struct TransitionView
{
    juce::String id, layer;
    TransitionKind kind = TransitionKind::dissolve;
    int fromClip = -1, toClip = -1;  // Into the layer's clips (-1: from or to nothing).
    double begin = 0.0, finish = 0.0;
    float amount = 1.0f;             // Its strength (static, tearing, bleed, scatter).
    float direction = 0.0f;          // Degrees: where the next clip comes from (swipe, watercolor, cut paper).

    bool covers(double time) const { return time >= begin && time < finish; }
    // 0 at its beginning, 1 at its end.
    float progressAt(double time) const
    {
        return (float)juce::jlimit(0.0, 1.0, (time - begin) / juce::jmax(1.0e-6, finish - begin));
    }
};

struct TimingSnapshot
{
    int version = 0;
    std::vector<MediaView> media;
    std::vector<LayerView> layers;   // Bottom first.
    std::vector<TransitionView> transitions;
    LookParams design;               // Project Design (custom font and LUT in it).
    std::vector<DropMarker> drops;
    double duration = 0.0;           // The project's length: the song's, or to the last clip's end.
    // The song's lane: its volume, where it is cut off (< 0: its end), and soloed.
    float songGain = 1.0f;
    double songEnd = -1.0;
    bool songSolo = false;
    // A video or text layer soloed: only those (soloed) show.
    bool visualSolo() const
    {
        for (const auto& layer : layers)
            if (layer.solo && layer.kind != LayerKind::audio) return true;
        return false;
    }

    int layerIndex(const juce::String& id) const
    {
        for (size_t i = 0; i < layers.size(); ++i)
            if (layers[i].id == id) return (int)i;
        return -1;
    }
    const MediaView* mediaOf(const ClipView& clip) const
    {
        return clip.media >= 0 && clip.media < (int)media.size() ? &media[(size_t)clip.media] : nullptr;
    }
};
