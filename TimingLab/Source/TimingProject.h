#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include "TimingLooks.h"
#include "TimingSnapshot.h"
#include <memory>

// Timing Lab's project (TIMING_LAB.md): the media (its video files), the layers and their
// clips (video clips, lyric chunks, masked subjects), the transitions, the
// Project Design and the drops. It is a ValueTree, so every edit goes through
// one UndoManager (Undo and Redo), the window's parts listen to it, and it
// is saved as XML as it is. The preview and the export render a snapshot of
// it (getSnapshot), never the tree. Message thread only.
//
//   TimingProject version
//     Media
//       Item id path name duration width height fps rotation codec audio [relative still]
//                                          (still: a picture, held: VideoInfo::still)
//     Layers                              (bottom first)
//       Layer id kind name visible opacity [solo trackHeight cutoutOf]
//         Clip id start end [endSet]      (in script order)
//              video:   media in out speed loop fit [keyOn keyInvert keyColour keyTolerance keySoftness keySpill]
//                       (key: a colour made see-through, keyColour as AARRGGBB hex)
//              placed (video and text): x y scale stretchX stretchY angle alpha (opacity) flipX flipY
//                       cropLeft cropRight cropTop cropBottom (Placement::settings)
//              text:    text section marks
//              video (a cut-out, Masking): its Mask (the edge) and Roto (the strokes) too
//              audio:   media in out speed loop gain [partner linked]   (a video file's sound;
//                       partner: the video clip it came from, linked: they move together)
//              visualizer: nothing more (an Audio Playground look, drawn from the song; placed as text is)
//           Look  (control id = value, where different from the kind's default)
//           Mask  feather expand invert smooth   (a cut-out's edge)
//             Key time points                  (an outline drawn point by point, before the masking brush)
//           Keys                               (keyframes: each a setting's values over the clip)
//             Track param
//               Key time value                 (time: seconds from the clip's start)
//           Roto  base [spread]                (the strokes: base, the key tracking starts from; how far the cut spreads)
//             Key time
//               Stroke keep radius points
//     Transitions
//       Transition id layer from to kind duration amount direction
//     Design  (control id = value, where different from the defaults)
//     Arrangement
//       Drop time kind
//     Settings  frameFormat safeAreas fontPath lutPath ...
namespace TimingIds
{
#define TIMING_ID(name) inline const juce::Identifier name { #name };
TIMING_ID(TimingProject) TIMING_ID(Media) TIMING_ID(Item) TIMING_ID(Layers) TIMING_ID(Layer) TIMING_ID(Clip)
TIMING_ID(Look) TIMING_ID(Mask) TIMING_ID(Key) TIMING_ID(Transitions) TIMING_ID(Transition) TIMING_ID(Design)
TIMING_ID(Arrangement) TIMING_ID(Drop) TIMING_ID(Settings)
TIMING_ID(id) TIMING_ID(version) TIMING_ID(kind) TIMING_ID(name) TIMING_ID(path) TIMING_ID(duration) TIMING_ID(width)
TIMING_ID(still) TIMING_ID(height) TIMING_ID(fps) TIMING_ID(rotation) TIMING_ID(codec) TIMING_ID(audio) TIMING_ID(visible) TIMING_ID(opacity)
TIMING_ID(source) TIMING_ID(media) TIMING_ID(in) TIMING_ID(out) TIMING_ID(start) TIMING_ID(end) TIMING_ID(endSet)
TIMING_ID(speed) TIMING_ID(loop) TIMING_ID(fit) TIMING_ID(scale) TIMING_ID(x) TIMING_ID(y) TIMING_ID(angle) TIMING_ID(alpha) TIMING_ID(stretchX) TIMING_ID(stretchY) TIMING_ID(flipX) TIMING_ID(flipY) TIMING_ID(cropLeft) TIMING_ID(cropRight) TIMING_ID(cropTop) TIMING_ID(cropBottom) TIMING_ID(fadeIn) TIMING_ID(fadeOut)
TIMING_ID(text) TIMING_ID(section) TIMING_ID(marks) TIMING_ID(feather) TIMING_ID(expand) TIMING_ID(invert)
TIMING_ID(smooth) TIMING_ID(time) TIMING_ID(points) TIMING_ID(layer) TIMING_ID(from) TIMING_ID(to)
TIMING_ID(amount) TIMING_ID(direction) TIMING_ID(relative) TIMING_ID(gain)
TIMING_ID(partner) TIMING_ID(linked) TIMING_ID(Roto) TIMING_ID(Stroke) TIMING_ID(base) TIMING_ID(keep) TIMING_ID(radius)
TIMING_ID(keyOn) TIMING_ID(keyInvert) TIMING_ID(keyColour) TIMING_ID(keyTolerance) TIMING_ID(keySoftness) TIMING_ID(keySpill)
TIMING_ID(colours) TIMING_ID(timing) TIMING_ID(cut) TIMING_ID(cutFor) TIMING_ID(cutWidth) TIMING_ID(cutHeight) TIMING_ID(cutoutOf) TIMING_ID(spread) TIMING_ID(solo) TIMING_ID(locked) TIMING_ID(trackHeight) TIMING_ID(Keys) TIMING_ID(Track) TIMING_ID(param) TIMING_ID(value)
#undef TIMING_ID
}

class TimingProject : public juce::ChangeBroadcaster,
                      private juce::ValueTree::Listener,
                      private juce::AsyncUpdater
{
public:
    // A new project: a video layer with a lyric layer above it.
    TimingProject();
    ~TimingProject() override;

    juce::ValueTree getTree() const { return tree; }
    juce::UndoManager& getUndoManager() { return undo; }
    // Undo steps: the edits made in one pass of the message loop undo
    // together (a click, a menu choice, a typed line), as do those between
    // beginGesture and endGesture (a slider's drag, a clip's drag).
    void beginTransaction(const juce::String& name = {});
    void beginGesture(const juce::String& name = {});
    void endGesture();
    // Changes with every edit (and undo, redo, load).
    int getVersion() const { return editVersion; }

    // --- The media: one item a video file, used by clips ----------------------------------
    juce::ValueTree getMedia() const { return tree.getChildWithName(TimingIds::Media); }
    juce::ValueTree findMedia(const juce::String& id) const;
    juce::ValueTree findMediaFor(const juce::File& file) const;
    // The file's item (an existing one for the same file), with its facts.
    juce::String addMedia(const juce::File& file, const VideoInfo& info);
    // Removes an item and every clip that uses it.
    void removeMedia(const juce::String& id);
    // An item's file found again somewhere else (moved, renamed): its clips keep it.
    void relinkMedia(const juce::String& id, const juce::File& file, const VideoInfo& info);
    // The clips that use an item.
    int clipsUsing(const juce::String& mediaId) const;
    static VideoInfo mediaInfo(const juce::ValueTree& item);
    static juce::File mediaFile(const juce::ValueTree& item);

    // --- Layers (bottom first) -----------------------------------------------------------
    juce::ValueTree getLayers() const { return tree.getChildWithName(TimingIds::Layers); }
    juce::ValueTree findLayer(const juce::String& id) const;
    static LayerKind kindOf(const juce::ValueTree& layer);
    // A new layer at `index` (-1: on top). Its name is made unique.
    juce::String addLayer(LayerKind kind, const juce::String& name = {}, int index = -1);
    // Removes a layer with its clips and its transitions.
    void removeLayer(const juce::String& id);
    void moveLayer(const juce::String& id, int newIndex);
    void setLayerName(const juce::String& id, const juce::String& name);
    void setLayerVisible(const juce::String& id, bool visible);
    void setLayerOpacity(const juce::String& id, float opacity);
    // Soloed: only the soloed layers of its sort play (video and text: what
    // shows; audio, with the song's lane: what sounds).
    // Saved with the project; not undone (a working setting).
    void setLayerSolo(const juce::String& id, bool solo);
    // Locked (its lock on the timeline): the preview's move tool passes over
    // its clips, and the Position page does not move them.
    void setLayerLocked(const juce::String& id, bool locked);
    bool isLayerLocked(const juce::String& id) const;
    // Its height on the timeline (pixels; 0: its kind's usual). Not undone (a view setting).
    void setLayerHeight(const juce::String& id, int height);
    // The first layer of a kind (bottom up), or an invalid tree.
    juce::ValueTree firstLayerOf(LayerKind kind) const;

    // --- Clips (a layer's children, in script order) ---------------------------------------
    juce::ValueTree findClip(const juce::String& id) const;
    static juce::ValueTree layerOf(const juce::ValueTree& clip) { return clip.getParent(); }
    // A clip of a media item (its in and out, seconds into the media; out
    // < 0: to its end) at `index` in a video layer's script (-1: at its end).
    juce::String addVideoClip(const juce::String& layerId, const juce::String& mediaId, double in = 0.0, double out = -1.0,
                              int index = -1);
    // A clip of a video file's sound on an audio layer (in and out as a video clip's).
    juce::String addAudioClip(const juce::String& layerId, const juce::String& mediaId, double in = 0.0, double out = -1.0,
                              int index = -1);
    // "Use its audio": the sound of a video clip as a clip of its own on an
    // audio track, at the same moment, from the same point of the file, at
    // the same speed and as long as it shows (`shownEnd`, from the
    // snapshot). On the first audio track (one made below the others if
    // there is none). Returns the new clip's id (empty: not a video clip).
    juce::String useClipAudio(const juce::String& videoClipId, double shownEnd);
    // Linked clips move together (an audio clip and the video clip its
    // sound came from): the clips linked to this one (none when unlinked).
    juce::StringArray linkedClips(const juce::String& clipId) const;
    // The clips that came from or gave this one its sound, linked or not.
    juce::StringArray partnerClips(const juce::String& clipId) const;
    // Links or unlinks a clip with its partners (as it is now: linking
    // keeps where each is, so they move together from there).
    void setLinked(const juce::String& clipId, bool link);
    // A visualizer clip on a visualizer track from `clipStart` (seconds on
    // the timeline) to `clipEnd` (< 0: until the next clip starts, or the
    // project's end), with the look of the track's clip before it (none:
    // Audio Playground's look as it starts, TimingLooks::defaultVisualizerLook).
    juce::String addVisualizerClip(const juce::String& layerId, double clipStart, double clipEnd = -1.0);
    // A lyric chunk at `index` in a lyric layer's script, with the look of
    // the chunk before it (the layer's first: the default).
    juce::String addTextClip(const juce::String& layerId, const juce::String& text, int index = -1);
    // Removes a clip with the transitions touching it (and its video file's
    // item, when no other clip uses it).
    void removeClip(const juce::String& id);
    // Moves a clip to another place in its layer's script.
    void moveClip(const juce::String& id, int newIndex);
    // Moves clips onto another layer of their kind (video or text), each
    // into that layer's script in time order. A clip's own entrance and exit
    // transitions go with it, and so does one between two of the clips that
    // move together; any other transition touching them is removed (its
    // other clip stays on the old layer). False when one of them cannot go.
    bool moveClipsToLayer(const juce::StringArray& ids, const juce::String& layerId);
    bool moveClipToLayer(const juce::String& id, const juce::String& layerId);
    // Puts a clip on the timeline: start < 0 takes it off (untimed); end <
    // 0 ends it where the next clip starts.
    void setClipTiming(const juce::String& id, double start, double end = -1.0);
    void setClipProperty(const juce::String& id, const juce::Identifier& property, const juce::var& value);
    // The clip's look (its Clip Effects), read over its kind's default.
    LookParams clipLook(const juce::ValueTree& clip) const;
    void setClipLook(const juce::String& id, const LookParams& look);
    // One control of the clip's look (only clip controls: the rest are the
    // project's, and the Medium is transitions').
    void setClipControl(const juce::String& id, const LookControl& control, float value);
    void setClipFont(const juce::String& id, int fontChoice);
    // Cuts a video clip into pieces at `cuts` (seconds into the media,
    // between its in and out): the pieces take its place in the script, each
    // with its look. Returns the pieces' ids (the first is the clip itself).
    std::vector<juce::String> subdivideClip(const juce::String& id, std::vector<double> cuts);
    // The video, audio and visualizer clips among `ids` that are on at `time` (timeline
    // seconds), each split there into two clips (Edit > Split at Playhead):
    // the first ends there, the second starts there from where its file had
    // got to, with its keyframes and fades, linked as the first was. The
    // second pieces' ids, in order.
    juce::StringArray splitClips(const juce::StringArray& ids, const TimingSnapshot& snapshot, double time);
    // --- Copy and paste ------------------------------------------------------------------------
    // Clips as copied: each a copy of its tree (its look, its settings), its
    // layer and kind, its moment and how long it showed on the timeline
    // (duration < 0: untimed), and its video file's item. Nothing of the
    // video itself: a pasted clip is another reference to the same file, as
    // video editors keep them (it costs a few numbers, never another copy
    // of the media, and the renderer shares a reader of the file between
    // the clips that use it).
    struct ClipCopy
    {
        juce::ValueTree clip, mediaItem;
        juce::String layerId;
        LayerKind kind = LayerKind::video;
        double start = -1.0, duration = -1.0;
    };
    // The clips with these ids, earliest first. `snapshot`: how long each showed.
    std::vector<ClipCopy> copyClips(const juce::StringArray& clipIds, const TimingSnapshot& snapshot) const;
    // New clips from copies, the earliest at `at` (the others as far after
    // it as they were): on their own layer if this project has it, else on
    // the first of their kind (a video layer made if there is none). A video
    // clip keeps its length (its end set); each goes into its script in time
    // order (a lyric line shows until the next, unless its end was set),
    // and has an id of its own; its video file is the project's own
    // item of it (put back if it went, from another project too). No other
    // clip's stored timing changes (one under a pasted clip shows until it
    // starts, as video editors overwrite). Untimed copies go at the end of
    // their script, untimed. Returns the new clips' ids.
    // `intoLayer`: a layer chosen for them (a track clicked): the copies go
    // onto tracks from there down, in the order they were copied from
    // (pasteTargets).
    std::vector<juce::String> pasteClips(const std::vector<ClipCopy>& copies, double at, const juce::String& intoLayer = {});
    // Where pasted copies go, by the track each came from (its id: the
    // track it goes onto). No track chosen: each onto its own (if it is
    // still there and of its kind). A track chosen: the topmost track copied
    // from goes onto it, and each one below onto a track below that, as far
    // down from it as it was from the topmost (else the next one further
    // down of its kind): so clips copied from several tracks keep their
    // order. A track of a kind there is none of (further down) is made when
    // `make`, else left out.
    std::map<juce::String, juce::String> pasteTargets(const std::vector<ClipCopy>& copies, const juce::String& intoLayer, bool make);

    // --- Copy and paste settings (a clip's right-click) -----------------------------------------
    // A clip's settings onto another, so clips can be made alike, across
    // kinds as far as they share them: Clip Effects' settings both kinds have
    // (TimingLooks::appliesTo), the typeface (text to text), Position and
    // the flips (any picture), the fades (any clip), the key and the fit
    // (video to video), the volume (audio to audio); each with its keyframes
    // (a setting pasted without keys loses the target's). `source` is a copy
    // of the clip as it was copied (its tree), of `sourceKind`. What the
    // target is (its media, its words, its timing) stays. False: nothing
    // applies (the target is gone, or nothing is shared).
    bool pasteClipSettings(const juce::ValueTree& source, LayerKind sourceKind, const juce::String& targetId);

    // --- Quantize ------------------------------------------------------------------------------
    // Moves the clips' starts (and their ends, where set) to the nearest
    // line of a grid: `offset` + k * `step` seconds (a song's beats). Linked
    // clips follow; untimed clips stay so. Returns how
    // many clips moved.
    int quantizeClips(const juce::StringArray& clipIds, double offset, double step);

    // --- Ripple delete (Shift-Delete) ----------------------------------------------------------
    // Closes a gap on a layer from `at` (where a removed clip started): the
    // first timed clip there starting at or after `at` moves back to start at
    // `at`, and every clip after it on the layer by as much (their gaps kept;
    // linked clips on other layers follow). Returns how many clips moved.
    int closeGap(const juce::String& layerId, double at);

    // The default look of a layer kind's clips.
    static LookParams defaultLookFor(LayerKind kind);
    // A new lyric's look (the first of its layer; the rest take the one before's): the factory look Tuff.
    static const LookParams& firstLyricLook();

    // --- Keyframes (Clip Effects) -------------------------------------------------------------
    // A clip's keyframed settings (a look control's id, or scale, x, y, angle, alpha),
    // each a track of keys at seconds from the clip's start.
    static std::vector<KeyTrack> clipKeys(const juce::ValueTree& clip);
    static bool isKeyed(const juce::ValueTree& clip, const juce::String& param);
    // A key of a setting at `time` (seconds from the clip's start; one within
    // a hundredth of a second is replaced). Keys move in straight lines between them.
    // Not before the clip's start; the caller keeps it within its end (how
    // long a clip shows is the snapshot's to say: LyricVSTAudioProcessor::keyTimeIn).
    void setClipKey(const juce::String& id, const juce::String& param, double time, float value);
    void removeClipKey(const juce::String& id, const juce::String& param, double time);
    // A setting no longer keyframed: it keeps `value` (its value at the playhead).
    void stopKeying(const juce::String& id, const juce::String& param, float value);
    // Every setting's key at a moment of the clip removed (a setting left
    // with none keeps the value it had there).
    void removeKeysAt(const juce::String& id, double time);
    // Every setting's key at a moment of the clip moved to another (one
    // already there, of the same setting, is replaced).
    void moveKeysAt(const juce::String& id, double from, double to);
    // Every setting's key at a moment of the clip (the one nearest it, within
    // a hundredth of a second), for moveKeys: a keyframe dragged on the
    // timeline holds on to the keys it picked up, so it never takes another
    // it passes over for its own.
    std::vector<juce::ValueTree> keysAt(const juce::String& id, double time) const;
    // Those keys moved to another moment, each kept in its setting's time
    // order. `replacing`: a key already there (of the same setting, within a
    // hundredth of a second) is removed, as where a drag lets go; without,
    // the keys passed over on the way stay where they are.
    void moveKeys(const std::vector<juce::ValueTree>& keys, double to, bool replacing);
    // A clip's keys laid out again from `original` (its keys as a trim or a
    // stretch began), each at `time * scale - shift`, so they stay with the
    // picture: its start trimmed `shift` seconds later, or the clip
    // stretched to `scale` times its length. Keys that would come before its
    // start go, the value there becoming its first key (as Split does);
    // keys past its end are kept, as a trimmed end always kept them.
    void retimeClipKeys(const juce::String& id, const std::vector<KeyTrack>& original, double shift, double scale);
    // The clip's look at a moment of the timeline, its keyframed controls at their values then.
    LookParams keyedLook(const juce::ValueTree& clip, double timelineTime) const;
    // A placement setting's value at a moment of the timeline (keyed or not).
    // (Or a key setting's: any ClipKeys::isClipSetting.)
    float keyedPlacement(const juce::ValueTree& clip, const juce::String& param, double timelineTime) const;

    // --- Cut-outs (Masking) -------------------------------------------------------------------
    // A cut-out is a video clip of its own, showing only its subject
    // (transparent elsewhere): painted with the masking brush's strokes, tracked
    // through its frames (SubjectTracker.h). Made from a video clip: a copy of it
    // (its media, placement, look and timing, `shownEnd` from the snapshot),
    // on a video track right above the clip's (one made for it, unless the
    // track above holds the clip's cut-outs and is free then). Returns its id.
    juce::String cutOutClip(const juce::String& videoClipId, double shownEnd);
    static bool isCutout(const juce::ValueTree& clip);
    // Whether a clip is one of a script's (a media script's video clip, a
    // lyric script's line): untimed, it waits in its script to be timed again
    // or dragged back onto the timeline. Cut-outs, audio clips and
    // visualizer clips are in no script, so clearing timing leaves them as
    // they are (untimed, one could never be seen or timed again), and Delete
    // removes them.
    static bool inScript(const juce::ValueTree& clip);
    // Its edge (feather, expand, invert; and an outline drawn point by point
    // in projects from before the masking brush).
    static Mask clipMask(const juce::ValueTree& clip);
    // A video clip's key (Masking > Key): its colour made see-through.
    // (Its tolerance, softness and spill take keyframes: ClipKeys::keySettings.)
    static ChromaKeySettings clipChromaKey(const juce::ValueTree& clip);
    void setClipChromaKey(const juce::String& id, const ChromaKeySettings& key);
    void setClipMask(const juce::String& id, const Mask& mask);
    // Its strokes.
    static Roto::Brush clipBrush(const juce::ValueTree& clip);
    // A stroke on the frame at `keyTime` (seconds into the media; the frame's
    // middle): its key, made if there is none. The first key painted is the base.
    void addRotoStroke(const juce::String& id, double keyTime, const Roto::Stroke& stroke);
    // A painted frame's cut as it was shown, kept with its key (Roto::Key::cut)
    // for the strokes it has now. Not an undo step of its own: it goes with
    // its strokes (undone, they no longer match it and it is not used).
    void setRotoCut(const juce::String& id, double keyTime, const std::vector<juce::uint8>& matte, int width, int height);
    // The strokes of the key at `keyTime`, or all of them.
    void clearRotoKey(const juce::String& id, double keyTime);
    void clearRoto(const juce::String& id);
    // How far a cut-out's cut spreads from its strokes (0..1, 0.5 as it starts).
    void setRotoSpread(const juce::String& id, float spread);

    // --- Transitions ---------------------------------------------------------------------------
    juce::ValueTree getTransitions() const { return tree.getChildWithName(TimingIds::Transitions); }
    juce::ValueTree findTransition(const juce::String& id) const;
    // The transition at a meeting point (from and to: clip ids, "" for nothing).
    juce::ValueTree findTransitionAt(const juce::String& layerId, const juce::String& from, const juce::String& to) const;
    // Puts a transition at a meeting point (replacing one there).
    juce::String addTransition(const juce::String& layerId, const juce::String& from, const juce::String& to,
                               TransitionKind kind, double duration = 0.5);
    void removeTransition(const juce::String& id);
    // A transition that was removed put back (a copy of it as it was, and
    // where it was in the list), unless one with its id is there again.
    void restoreTransition(const juce::ValueTree& copy, int index);
    void setTransitionProperty(const juce::String& id, const juce::Identifier& property, const juce::var& value);

    // --- Project Design ------------------------------------------------------------------------
    LookParams getDesign() const;
    void setDesignControl(const LookControl& control, float value);
    void setDesign(const LookParams& design);

    // --- Drops and settings -------------------------------------------------------------------
    std::vector<DropMarker> getDrops() const;
    void setDrops(const std::vector<DropMarker>& drops);
    juce::var getSetting(const juce::Identifier& name, const juce::var& fallback = {}) const;
    void setSetting(const juce::Identifier& name, const juce::var& value, bool undoable = true);
    // A setting nothing on the timeline is drawn from (the export page's):
    // saved, and the project marked as changed, but not an undo step, and
    // the snapshot is not made again for it.
    void setUnseenSetting(const juce::Identifier& name, const juce::var& value);

    // --- For rendering ------------------------------------------------------------------------
    // The snapshot the preview and export render (rebuilt after an edit).
    // `songLength`: the song's length (0 without one), the project's length.
    // `font` and `lut`: the project's custom typeface and colour LUT, loaded
    // (the processor loads them from the paths in the settings).
    std::shared_ptr<const TimingSnapshot> getSnapshot(double songLength = 0.0,
                                                      std::shared_ptr<const CustomFontState> font = {},
                                                      std::shared_ptr<const ColourLut> lut = {}) const;

    // --- Files ---------------------------------------------------------------------------------
    static constexpr int formatVersion = 1;
    // With `projectFile`, each media item also says where its file is from
    // the project's folder ("relative"), so a folder moved with its videos
    // still finds them (relinkMissingMedia).
    std::unique_ptr<juce::XmlElement> toXml(const juce::File& projectFile = {}) const;
    // Prefer verified relative copies. Missing or ambiguous media outside
    // the saved locations is left for explicit relinking. Returns the count.
    int relinkMissingMedia(const juce::File& projectFile);
    // Replaces the project with one read from XML (clears undo).
    juce::Result fromXml(const juce::XmlElement& xml);
    // Back to a new project.
    void reset();

    static juce::String newId();

private:
    static void migrateSubjects(juce::ValueTree& loaded);
    juce::ValueTree tree;
    juce::UndoManager undo { 30000, 30 };
    int editVersion = 0;
    int gestureDepth = 0;
    mutable std::shared_ptr<const TimingSnapshot> snapshot;
    mutable int snapshotVersion = -1;
    mutable juce::ValueTree placementEdit; // Only this clip's placement changed since the last snapshot.
    mutable double snapshotSongLength = -1.0;
    mutable const void* snapshotFont = nullptr;
    mutable const void* snapshotLut = nullptr;
    mutable bool snapshotModel = false; // Whether the masking model was usable for its plans.

    juce::ValueTree findById(const juce::ValueTree& parent, const juce::Identifier& type, const juce::String& id) const;
    juce::String uniqueLayerName(const juce::String& wanted) const;
    // Where a clip starting then goes in a layer's script (time order).
    int timeOrderIndex(const juce::ValueTree& layer, double clipStart) const;
    void removeTransitionsTouching(const juce::String& clipId);
    void changed(juce::ValueTree placement = {});
    void handleAsyncUpdate() override;
    static juce::ValueTree makeEmpty();

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { changed(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { changed(); }
    void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { changed(); }
    void valueTreeRedirected(juce::ValueTree&) override { changed(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimingProject)
};
