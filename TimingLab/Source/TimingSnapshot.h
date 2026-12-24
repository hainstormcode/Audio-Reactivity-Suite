#pragma once

#include <array>
#include "AudioVisual.h"
#include "ChromaKey.h"
#include "LayerKind.h"
#include "LookControls.h"
#include "LookParams.h"
#include "LyricManager.h"
#include "SubjectTracker.h"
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

enum class TransitionKind { dissolve, channel, tear, watercolor,
                            // For subjects entering (SubjectEntrances.h).
                            chalk, silkscreen, rotoscope, smoke, pixelSort, neon, stainedGlass, chrono,
                            hologram, rorschach, terminal, filmBurn, polaroid, crossStitch,
                            ransom, blueprint, ferrofluid, shatter, vhs, marbling, lightning, frost, chrome, thermal };
enum class ClipFit { fill, fit, stretch };

namespace TimingNames
{
inline juce::String layerKind(LayerKind kind)
{
    return kind == LayerKind::text ? "text" : kind == LayerKind::subject ? "subject" : kind == LayerKind::audio ? "audio"
         : kind == LayerKind::visualizer ? "visualizer" : "video";
}
inline LayerKind layerKind(const juce::String& name)
{
    return name == "text" ? LayerKind::text : name == "subject" ? LayerKind::subject : name == "audio" ? LayerKind::audio
         : name == "visualizer" ? LayerKind::visualizer : LayerKind::video;
}
// Clips of their own, not of a file: lyric chunks and visualizer clips. Each
// shows until the next of its layer starts (the last, to the project's end),
// unless its end was set.
inline bool runsOn(LayerKind kind) { return kind == LayerKind::text || kind == LayerKind::visualizer; }
// Clips of a file (video and audio): each lasts as long as its stretch of the file.
inline bool usesMedia(LayerKind kind) { return kind == LayerKind::video || kind == LayerKind::audio; }
inline constexpr TransitionKind allTransitions[] { TransitionKind::dissolve, TransitionKind::channel,
                                                   TransitionKind::tear, TransitionKind::watercolor,
                                                   TransitionKind::chalk, TransitionKind::silkscreen, TransitionKind::rotoscope,
                                                   TransitionKind::smoke, TransitionKind::pixelSort, TransitionKind::neon,
                                                   TransitionKind::stainedGlass, TransitionKind::chrono,
                                                   TransitionKind::hologram, TransitionKind::rorschach, TransitionKind::terminal,
                                                   TransitionKind::filmBurn, TransitionKind::polaroid, TransitionKind::crossStitch,
                                                   TransitionKind::ransom, TransitionKind::blueprint, TransitionKind::ferrofluid,
                                                   TransitionKind::shatter, TransitionKind::vhs, TransitionKind::marbling,
                                                   TransitionKind::lightning, TransitionKind::frost, TransitionKind::chrome,
                                                   TransitionKind::thermal };
inline constexpr int transitionCount = (int)(sizeof(allTransitions) / sizeof(allTransitions[0]));
// The first of those made for subjects entering.
inline bool isEntrance(TransitionKind kind) { return (int)kind >= (int)TransitionKind::chalk && (int)kind <= (int)TransitionKind::thermal; }
inline juce::String transitionKind(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::channel: return "channel";
        case TransitionKind::tear: return "tear";
        case TransitionKind::watercolor: return "watercolor";
        case TransitionKind::chalk: return "chalk";
        case TransitionKind::silkscreen: return "silkscreen";
        case TransitionKind::rotoscope: return "rotoscope";
        case TransitionKind::smoke: return "smoke";
        case TransitionKind::pixelSort: return "pixelsort";
        case TransitionKind::neon: return "neon";
        case TransitionKind::stainedGlass: return "stainedglass";
        case TransitionKind::chrono: return "chrono";
        case TransitionKind::hologram: return "hologram";
        case TransitionKind::rorschach: return "rorschach";
        case TransitionKind::terminal: return "terminal";
        case TransitionKind::filmBurn: return "filmburn";
        case TransitionKind::polaroid: return "polaroid";
        case TransitionKind::crossStitch: return "crossstitch";
        case TransitionKind::ransom: return "ransom";
        case TransitionKind::blueprint: return "blueprint";
        case TransitionKind::ferrofluid: return "ferrofluid";
        case TransitionKind::shatter: return "shatter";
        case TransitionKind::vhs: return "vhs";
        case TransitionKind::marbling: return "marbling";
        case TransitionKind::lightning: return "lightning";
        case TransitionKind::frost: return "frost";
        case TransitionKind::chrome: return "chrome";
        case TransitionKind::thermal: return "thermal";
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
        case TransitionKind::channel: return "CRT channel";
        case TransitionKind::tear: return "Tape tear";
        case TransitionKind::watercolor: return "Watercolor";
        case TransitionKind::chalk: return "Chalk outline";
        case TransitionKind::silkscreen: return "Silkscreen pull";
        case TransitionKind::rotoscope: return "Rotoscope sketch";
        case TransitionKind::smoke: return "Smoke conjuring";
        case TransitionKind::pixelSort: return "Pixel-sort drip";
        case TransitionKind::neon: return "Neon ignition";
        case TransitionKind::stainedGlass: return "Stained glass dawn";
        case TransitionKind::chrono: return "Chronophotograph";
        case TransitionKind::hologram: return "Hologram projection";
        case TransitionKind::rorschach: return "Rorschach blot";
        case TransitionKind::terminal: return "Terminal type-in";
        case TransitionKind::filmBurn: return "Film burn";
        case TransitionKind::polaroid: return "Polaroid develop";
        case TransitionKind::crossStitch: return "Cross-stitch";
        case TransitionKind::ransom: return "Ransom-note collage";
        case TransitionKind::blueprint: return "Blueprint drafting";
        case TransitionKind::ferrofluid: return "Ferrofluid swarm";
        case TransitionKind::shatter: return "Shatter reassembly";
        case TransitionKind::vhs: return "VHS tape eat";
        case TransitionKind::marbling: return "Paper marbling";
        case TransitionKind::lightning: return "Lightning strike";
        case TransitionKind::frost: return "Frost bloom";
        case TransitionKind::chrome: return "Liquid chrome";
        case TransitionKind::thermal: return "Thermal bloom";
        default: return "Dissolve";
    }
}
// A transition's colours (the Transitions page shows those its kind has):
// each slot transparent means the kind's own colour.
using TransitionPalette = std::array<juce::Colour, 4>;
struct TransitionColour
{
    const char* name;
    juce::uint32 argb; // Its own colour; 0: taken from the picture (Neon's tube).
};
inline std::vector<TransitionColour> transitionColours(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::chalk: return { { "Chalk", 0xfff2f2eb } };
        case TransitionKind::silkscreen: return { { "First ink", 0xffffdb0d }, { "Second ink", 0xffed1a85 }, { "Third ink", 0xff0d9edb }, { "Paper", 0xfff5f0e0 } };
        case TransitionKind::rotoscope: return { { "Pencil", 0xff292930 }, { "Paper", 0xfff7f5ed } };
        case TransitionKind::smoke: return { { "Smoke", 0 } };
        case TransitionKind::neon: return { { "Tube", 0 } };
        case TransitionKind::stainedGlass: return { { "Lead", 0xff14120f } };
        case TransitionKind::chrono: return { { "Tone", 0xffffcc94 } };
        case TransitionKind::hologram: return { { "Beam", 0xff66e6ff } };
        case TransitionKind::rorschach: return { { "Ink", 0xff170f24 } };
        case TransitionKind::terminal: return { { "Phosphor", 0xff59ff73 } };
        case TransitionKind::filmBurn: return { { "Burning edge", 0xffffF2b3 } };
        case TransitionKind::polaroid: return { { "Card", 0xfff5f2eb } };
        case TransitionKind::crossStitch: return { { "Cloth", 0xfffff7e0 } };
        case TransitionKind::ransom: return { { "Tape", 0xffe9e4c8 }, { "Paper", 0xfff6f1e4 } };
        case TransitionKind::blueprint: return { { "Paper", 0xff17478f }, { "Lines", 0xffeaf3ff } };
        case TransitionKind::ferrofluid: return { { "Fluid", 0xff0c0c12 } };
        case TransitionKind::shatter: return { { "Cracks", 0xffbfe9ff } };
        case TransitionKind::vhs: return { { "Static", 0xffeef2ff } };
        case TransitionKind::marbling: return { { "Inks", 0 }, { "Paper", 0xfff1e8d2 } };
        case TransitionKind::lightning: return { { "Arc", 0xffc4e4ff }, { "Burn", 0xffff8a2a } };
        case TransitionKind::frost: return { { "Ice", 0xffdff3ff } };
        case TransitionKind::chrome: return { { "Chrome", 0xffd9dee8 } };
        case TransitionKind::thermal: return { { "Hottest", 0xfffffbe0 }, { "Coldest", 0xff0b0326 } };
        default: return {};
    }
}
// A slot's colour: the one chosen, else its kind's own (transparent: from the picture).
inline juce::Colour transitionColour(const TransitionPalette& palette, TransitionKind kind, int slot)
{
    if (slot >= 0 && slot < (int)palette.size() && palette[(size_t)slot].getAlpha() > 0) return palette[(size_t)slot];
    const auto own = transitionColours(kind);
    return slot >= 0 && slot < (int)own.size() ? juce::Colour(own[(size_t)slot].argb) : juce::Colour();
}
// How a transition moves through its length (applied to its progress).
enum class TransitionTiming { designed, easeIn, easeOut, easeInOut, snap };
inline constexpr const char* transitionTimingNames[] { "As designed", "Slow start", "Slow end", "Slow start and end", "Fast start" };
inline float timedProgress(TransitionTiming timing, float p)
{
    p = juce::jlimit(0.0f, 1.0f, p);
    switch (timing)
    {
        case TransitionTiming::easeIn: return p * p;
        case TransitionTiming::easeOut: return 1.0f - (1.0f - p) * (1.0f - p);
        case TransitionTiming::easeInOut: return p * p * (3.0f - 2.0f * p);
        case TransitionTiming::snap: return 1.0f - std::pow(1.0f - p, 3.0f);
        default: return p;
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

// A clip's placement (the Position page, the preview's move tool): where its
// picture sits in the frame. Each is a clip property of that name, and takes
// keyframes. The flips are properties too (flipX, flipY), not keyed.
namespace Placement
{
struct Setting
{
    const char* id;
    float neutral, minimum, maximum;
};
inline const std::vector<Setting>& settings()
{
    static const std::vector<Setting> all {
        { "x", 0.0f, -4.0f, 4.0f },          // Shares of the frame's width from its centre.
        { "y", 0.0f, -4.0f, 4.0f },          // Shares of its height.
        { "scale", 1.0f, 0.05f, 20.0f },     // After its fit.
        { "stretchX", 1.0f, 0.05f, 20.0f },  // Its width, over the scale (a side handle stretches it).
        { "stretchY", 1.0f, 0.05f, 20.0f },  // Its height.
        { "angle", 0.0f, -3600.0f, 3600.0f },// Degrees, clockwise.
        { "alpha", 1.0f, 0.0f, 1.0f },       // Opacity.
        { "cropLeft", 0.0f, 0.0f, 0.95f },   // Shares of the picture cut off each side.
        { "cropRight", 0.0f, 0.0f, 0.95f },
        { "cropTop", 0.0f, 0.0f, 0.95f },
        { "cropBottom", 0.0f, 0.0f, 0.95f },
    };
    return all;
}
inline const Setting* find(const juce::String& id)
{
    for (const auto& setting : settings())
        if (id == setting.id) return &setting;
    return nullptr;
}
inline float neutral(const juce::String& id) { const auto* s = find(id); return s != nullptr ? s->neutral : 0.0f; }
inline float limit(const juce::String& id, float value)
{
    const auto* s = find(id);
    if (s == nullptr) return value;
    // (Not a number, from a damaged project: its neutral value.)
    return std::isfinite(value) ? std::clamp(value, s->minimum, s->maximum) : s->neutral;
}
}

namespace ClipKeys
{
// The placement settings that take keyframes (beside the look's controls).
inline const juce::StringArray& placements()
{
    static const juce::StringArray names = []
    {
        juce::StringArray ids;
        for (const auto& setting : Placement::settings()) ids.add(setting.id);
        return ids;
    }();
    return names;
}
inline bool isPlacement(const juce::String& param) { return placements().contains(param); }
// The key's settings that take keyframes (Masking > Key), by their clip
// properties' names: its colour and whether it is on do not.
inline const juce::StringArray& keySettings()
{
    static const juce::StringArray names { "keyTolerance", "keySoftness", "keySpill" };
    return names;
}
inline bool isKeySetting(const juce::String& param) { return keySettings().contains(param); }
// A clip's own setting that takes keyframes (not a look control's): a placement or a key setting.
inline bool isClipSetting(const juce::String& param) { return isPlacement(param) || isKeySetting(param); }
// Its value when the clip does not say.
inline float neutral(const juce::String& param)
{
    const ChromaKeySettings plain;
    if (param == "keyTolerance") return plain.tolerance;
    if (param == "keySoftness") return plain.softness;
    if (param == "keySpill") return plain.spill;
    return Placement::neutral(param);
}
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
    ChromaKeySettings key;           // Video clips: a colour of the picture made see-through (Masking > Key).
    // Placement (Placement::settings: x, y as shares of the frame), for
    // pictures of any kind (a lyric chunk's is its whole rendered line).
    float scale = 1.0f, x = 0.0f, y = 0.0f, angle = 0.0f;
    float stretchX = 1.0f, stretchY = 1.0f; // Its width and height over the scale.
    bool flipX = false, flipY = false;
    float cropLeft = 0.0f, cropRight = 0.0f, cropTop = 0.0f, cropBottom = 0.0f; // Shares cut off each side.
    float alpha = 1.0f;              // Its opacity (0..1).
    // A placement setting by its id (Placement::settings), kept in its range.
    void setPlacement(const juce::String& id, float value)
    {
        value = Placement::limit(id, value);
        if (id == "x") x = value;
        else if (id == "y") y = value;
        else if (id == "scale") scale = value;
        else if (id == "stretchX") stretchX = value;
        else if (id == "stretchY") stretchY = value;
        else if (id == "angle") angle = value;
        else if (id == "alpha") alpha = value;
        else if (id == "cropLeft") cropLeft = value;
        else if (id == "cropRight") cropRight = value;
        else if (id == "cropTop") cropTop = value;
        else if (id == "cropBottom") cropBottom = value;
    }
    // A setting that takes keyframes by its name (ClipKeys::isClipSetting): a placement or a key setting.
    void setSetting(const juce::String& id, float value)
    {
        const auto share = [value](float fallback) { return std::isfinite(value) ? juce::jlimit(0.0f, 1.0f, value) : fallback; };
        if (id == "keyTolerance") key.tolerance = share(key.tolerance);
        else if (id == "keySoftness") key.softness = share(key.softness);
        else if (id == "keySpill") key.spill = share(key.spill);
        else setPlacement(id, value);
    }
    float getPlacement(const juce::String& id) const
    {
        if (id == "x") return x;
        if (id == "y") return y;
        if (id == "scale") return scale;
        if (id == "stretchX") return stretchX;
        if (id == "stretchY") return stretchY;
        if (id == "angle") return angle;
        if (id == "alpha") return alpha;
        if (id == "cropLeft") return cropLeft;
        if (id == "cropRight") return cropRight;
        if (id == "cropTop") return cropTop;
        if (id == "cropBottom") return cropBottom;
        return 0.0f;
    }
    // Moved, scaled, turned, flipped or cropped (else its picture is drawn as it is).
    bool isPlaced() const
    {
        return x != 0.0f || y != 0.0f || scale != 1.0f || stretchX != 1.0f || stretchY != 1.0f || angle != 0.0f || flipX || flipY
            || cropLeft > 0.0f || cropRight > 0.0f || cropTop > 0.0f || cropBottom > 0.0f;
    }

    // Lyric chunks.
    juce::String text, section, marks;

    // Cut-outs (Masking): only the subject shows, as the masking brush tracked it
    // (`roto`: how, null before anything is painted), or as an outline drawn
    // point by point (projects from before the masking brush); `mask`: its edge.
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
            else at.setSetting(track.param, value);
        }
        return at;
    }

    double length() const { return end - start; }
    // Seconds into the media at a moment of the timeline. Before the clip
    // starts (a transition into it) it holds its first frame. After it ends
    // (a transition out of it, up to half the transition's length) its media
    // plays on, as far as its out point (or the media's end), and holds the
    // frame there: the media beyond its in and out is another shot
    // (Subdivide cuts at hard cuts). The frame that starts at its out point
    // is the next part's, so its last frame is the one just before. (So a
    // cut-out is tracked as far as a transition out of it shows it:
    // TimingProject::getSnapshot.)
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
    bool locked = false;             // Locked: the move tool and the Position page leave its clips where they are.
    float opacity = 1.0f;
    std::vector<ClipView> clips;     // Timed clips, in time order.
    // Lyric layers: every line in script order with its start (-1 untimed),
    // for the lyric renderer's context (repeats, the line before).
    std::vector<LyricEvent> script;

    bool enabledInMix(bool anySolo) const { return visible && opacity > 0.0f && (!anySolo || solo); }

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
    float direction = 0.0f;          // Degrees: where the next clip comes from (watercolor and some subject entrances).
    TimingNames::TransitionPalette colours {}; // Its colours (transparent: its kind's own).
    TimingNames::TransitionTiming timing = TimingNames::TransitionTiming::designed;

    bool covers(double time) const { return time >= begin && time < finish; }
    // 0 at its beginning, 1 at its end.
    float progressAt(double time) const
    {
        return (float)juce::jlimit(0.0, 1.0, (time - begin) / juce::jmax(1.0e-6, finish - begin));
    }
};

// The longest a transition can be on a layer: never longer than the clips
// it joins (between two: the shorter, so half of it fits in each), and no
// more than 8 seconds. fromClip and toClip index the layer's clips (-1: from
// or to nothing). The snapshot, the timeline's edge drag and the Length
// setting all keep to this.
inline double longestTransition(const LayerView& layer, int fromClip, int toClip)
{
    const auto lengthOf = [&layer](int clip)
    {
        return clip >= 0 && clip < (int)layer.clips.size() ? layer.clips[(size_t)clip].length() : 8.0;
    };
    return juce::jmax(0.0, juce::jmin(8.0, lengthOf(fromClip), lengthOf(toClip)));
}

struct TimingSnapshot
{
    int version = 0;
    double fastestFrameRate = 0.0; // All imported media, including untimed clips.
    int mixRevision = -1; // A placement-only copy keeps its source mix.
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
    // Shared by playback, export and the export checklist.
    bool audioSolo() const
    {
        if (songSolo) return true;
        for (const auto& layer : layers)
            if (layer.kind == LayerKind::audio && layer.solo) return true;
        return false;
    }
    float effectiveSongGain(bool anySolo) const { return anySolo && !songSolo ? 0.0f : songGain; }

    // A picture layer (video, text, visualizer) soloed: only those (soloed) show.
    bool visualSolo() const
    {
        for (const auto& layer : layers)
            if (layer.solo && layer.kind != LayerKind::audio) return true;
        return false;
    }
    // Whether a visualizer track has a clip showing visualizers (else the
    // song is not analysed for them: nothing else draws them).
    bool showsVisualizers() const
    {
        for (const auto& layer : layers)
            if (layer.kind == LayerKind::visualizer)
                for (const auto& clip : layer.clips)
                    if (AudioVisual::active(clip.look.effects)) return true;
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
