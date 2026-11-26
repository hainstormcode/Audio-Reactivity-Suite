#pragma once

#include "TimingWindow.h"
#include "BeatGrid.h"

// The timeline: every layer of the project, top layer first (the top one
// is drawn over the others), each a lane of its timed clips, with the song
// under them and the time ruler over them. Clips are selected (Clip Effects
// edits them), moved and trimmed here; video files dropped
// onto a video layer goes in at that moment, a transition dragged from the
// Transitions tab goes onto the cut between two clips that touch, or onto a
// clip's first or last moment (in from nothing, out to nothing). The ruler
// moves the playhead and holds the drops (one-shot hits: flash, zoom punch,
// glitch, glow burst). Layers are added, renamed, hidden, reordered (drag a
// layer's name) and removed from their names.
class LayerTimeline final : public juce::Component,
                            public juce::DragAndDropTarget,
                            public juce::FileDragAndDropTarget,
                            public juce::SettableTooltipClient,
                            private juce::ChangeListener,
                            private juce::ScrollBar::Listener
{
public:
    explicit LayerTimeline(TimingContext& context);
    ~LayerTimeline() override;

    // While timing, the timeline's border breathes in the record colour.
    void setTimingArmed(bool armed);
    // The playhead (from the window's timer): followed while playing.
    void setPlayhead(double seconds, bool isPlaying);
    void zoomToFit();
    void zoomBy(double factor);
    // Where a moment of a layer is drawn (the checks drop things there).
    juce::Point<int> pointFor(const juce::String& layerId, double seconds) const;
    // Where an audio clip's volume line is, at a moment of it (the checks drag it).
    juce::Point<int> volumeLinePoint(const juce::String& clipId, double seconds) const;

    // The song lane: choose a song (clicked without one), remove it.
    std::function<void()> onChooseSong, onRemoveSong;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    bool keyPressed(const juce::KeyPress& key) override;

    bool isInterestedInDragSource(const SourceDetails& details) override;
    void itemDragEnter(const SourceDetails& details) override;
    void itemDragMove(const SourceDetails& details) override;
    void itemDragExit(const SourceDetails& details) override;
    void itemDropped(const SourceDetails& details) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    static constexpr int minimumLaneHeight = 26, maximumLaneHeight = 240;
    static constexpr int headerHeight = 38, rulerHeight = 26, nameWidth = 168, songHeight = 44, scrollbarSize = 9;

private:
    struct Lane
    {
        juce::String layerId, name;
        LayerKind kind = LayerKind::video;
        bool visible = true, solo = false, locked = false;
        float opacity = 1.0f;
        int top = 0, height = 0; // In the lanes' own space (before scrolling).
    };
    // A place a transition can go: the cut between two clips that touch, or a clip's first or last moment.
    struct Meeting
    {
        juce::String layerId, from, to;
        double time = 0.0;
        bool valid = false;
    };
    enum class Drag { none, scrub, move, trimStart, trimEnd, layer, drop, pan, transitionEdge, volume, marquee, laneHeight, songVolume, songEnd, keyframe, fade };

    TimingContext& context;
    juce::TextButton zoomOutButton, fitButton { "Fit" }, zoomInButton;
    juce::ScrollBar horizontal { false }, vertical { true };
    std::unique_ptr<juce::TextEditor> renameEditor;
    juce::String renamingLayer;

    std::shared_ptr<const TimingSnapshot> snapshot;
    juce::SharedResourcePointer<Roto::Tracker> tracker; // Cut-outs' tracking (its progress on them).
    std::vector<Lane> lanes;
    int lanesHeight = 0, scrollY = 0;
    double viewStart = 0.0, pixelsPerSecond = 30.0;
    double playhead = 0.0;
    bool playing = false, timingArmed = false, fitted = false;
    double armedSince = 0.0;
    // The song as last drawn: a waveform still loading, a new song, a new tempo.
    int lastAudioVersion = -1;
    double lastAudioLength = -1.0, lastTempo = -1.0, lastBeatOffset = 0.0;
    bool lastBeatSnap = true;

    // A drag in progress.
    Drag drag = Drag::none;
    juce::String dragClip, dragLayer;
    double grabOffset = 0.0;
    // `follower`: linked to a clip being moved (it moves in time with it, never onto another track).
    struct Moving
    {
        juce::String clipId;
        double start = 0.0, end = 0.0;
        bool endSet = false, follower = false;
        bool media = false;              // A video or audio clip (it has a file under it).
        double in = 0.0, speed = 1.0;    // Where in its file it starts, and how fast.
        double out = -1.0;               // Where in its file it ends (-1: the file's end).
        bool loops = false;
        std::vector<KeyTrack> keys;      // Its keyframes as the drag began (a trim or a stretch keeps them with the picture).
    };
    static Moving movingFrom(const ClipView& view, bool media, bool follower);
    // Command held on an edge: the clip is stretched (its speed changes, its
    // stretch of the file the same), as Ableton warps a clip.
    bool warping = false;
    juce::String warpLabel;            // Its speed as it is stretched, by the edge.
    std::vector<Moving> moving;
    // Lyric chunks' ends pinned as shown when a drag begins (beginMove).
    struct Pin { juce::String clipId; double start = 0.0, end = 0.0; };
    std::vector<Pin> lyricPins;
    // Clips buried under the ones dragged (beginMove): they move with them, out of sight.
    std::vector<Pin> buried;
    // A clip's end dragged later (a trim or a stretch) runs over the clips
    // after it on its track, as video editors overwrite: the one it runs
    // into has its start trimmed as far (its picture staying where it was
    // in time), and one it covers whole goes when the drag ends. Its start
    // dragged earlier runs over the clips before it likewise: the one it
    // runs into ends there. Each as it was when the drag began, so dragging
    // back gives them back.
    struct Overrun
    {
        Moving was;                // As it showed.
        double storedEnd = -1.0;   // Its end as set (endSet), to give back.
        juce::String byClip;       // The clip running over it.
        bool before = false;       // Before that clip (its start runs over it), else after it (its end does).
        bool covered = false;      // Covered whole: it goes at the drag's end.
    };
    std::vector<Overrun> overrun;
    void runOverFollowing();
    void overwriteOverrun();
    int dragDrop = -1, layerTarget = -1;
    // Clips dragged off their track (onto another of their kind) leave the
    // transitions they shared with clips that stay behind: those are kept
    // here (copies, with where each was in the list), and put back if the
    // drag ends on the track it began on (in the same undo step).
    juce::String dragFromLayer;
    std::vector<std::pair<int, juce::ValueTree>> leftTransitions;
    bool transitionsKept = false;
    // A keyframe dragged: the keys it took up (every setting's, at its moment).
    std::vector<juce::ValueTree> draggedKeys;
    bool gestureOpen = false, dragMoved = false;
    bool wasPasteLayer = false; // The track's name clicked was the paste target already (a click clears it).
    double snappedTo = -1.0;
    juce::Point<int> panFrom;
    double panStart = 0.0;
    // Under the pointer.
    juce::String hoverClip, hoverTransition, hoverVolume;
    // An audio clip's volume line being dragged: which, its volume then, where the drag began.
    juce::String volumeClip;
    float volumeAtStart = 1.0f;
    int volumeFromY = 0;
    // An audio clip's volume line: where it is drawn (its wave area), and the clip whose line is under a point.
    static juce::Rectangle<float> waveArea(juce::Rectangle<float> clipBounds) { return clipBounds.reduced(2.0f, 3.0f).withTrimmedTop(13.0f); }
    static float volumeLineY(juce::Rectangle<float> wave, float gain)
    {
        return wave.getBottom() - juce::jlimit(0.0f, 1.0f, gain / maximumGain) * wave.getHeight();
    }
    static constexpr float maximumGain = 2.0f;
    const ClipView* volumeLineAt(juce::Point<int> point) const;
    // A clip's keyframes, as diamonds near its top (one for each moment
    // keyed, of any setting): purple, yellow while selected (a click selects
    // one; Backspace or Delete removes it). The one under a point: its clip
    // and moment (seconds from the clip's start).
    struct KeyMark { juce::String clipId; double time = 0.0; juce::Point<float> at; };
    KeyMark selectedKey; // (No clip: none.)
    // Fades, as DaVinci Resolve's: a handle in each of a clip's top corners
    // (shown while it is hovered, or faded), dragged into the clip; the fade
    // shades the clip's corner. -1: the fade in, 1: the fade out.
    juce::Rectangle<float> fadeHandle(const juce::Rectangle<float>& bounds, const ClipView& clip, int side) const;
    bool fadeHandleAt(juce::Point<int> point, juce::String& clipId, int& side) const;
    bool songSelected = false, marqueeFromSong = false;
    juce::String fadeClip;
    int fadeSide = 0;
    double fadeClipStart = 0.0, fadeClipEnd = 0.0, fadeFrom = 0.0, fadeDownTime = 0.0;
    double keyDragFrom = 0.0, keyDragDownTime = 0.0, keyClipStart = 0.0, keyClipLength = 0.0; // A keyframe dragged.
    bool isSelectedKey(const KeyMark& mark) const
    {
        return mark.clipId == selectedKey.clipId && std::abs(mark.time - selectedKey.time) < 0.01;
    }
    void removeSelectedKey();
    std::vector<KeyMark> keyMarks(const Lane& lane, const ClipView& clip) const;
    bool keyMarkAt(juce::Point<int> point, KeyMark& found) const;
public:
    // Where a clip's keyframe is drawn (the checks click it).
    juce::Point<int> keyMarkPoint(const juce::String& clipId, double time) const;
    // Where a clip's fade handle is (-1: the fade in's, 1: the fade out's).
    juce::Point<int> fadeHandlePoint(const juce::String& clipId, int side) const;
    // The song selected (clicked: its name, or its waveform). Right-click
    // its name: replace, remove, find the tempo; its waveform: those and
    // bar 1 at the playhead.
    bool isSongSelected() const { return songSelected; }
    void selectSong(bool selected);
    // The song's menu (`onWave`: from its waveform, with bar 1).
    void showSongMenu(bool onWave);
    // Its items, run as chosen (the checks): 1 replace, 2 remove, 3 tempo, 4 bar 1 at the playhead.
    void songMenuChosen(int choice);
    // The keyframe selected (its clip, or empty; and its moment from the clip's start).
    juce::String getSelectedKeyClip() const { return selectedKey.clipId; }
    double getSelectedKeyTime() const { return selectedKey.time; }
private:
    int hoverEdge = 0; // -1 the clip's start, 1 its end.
    int hoverTransitionEdge = 0; // -1 a transition's beginning, 1 its end.
    // A transition's edge being dragged: which, and the moment it is measured from.
    juce::String dragTransition;
    int transitionEdge = 0;
    double transitionAnchor = 0.0;
    double transitionLimit = 8.0; // The longest it can be: it stops at its clips' bounds.
    bool transitionAtCut = false;
    // A track's height being dragged (its name's top or bottom edge).
    juce::String resizeLayer;
    int resizeFrom = 0, resizeSign = 1, resizeScrollFrom = 0, resizeBottomFrom = 0;
    // The lane whose edge (in the names) is near a height: its index, and
    // the sign a drag down moves its height by (bottom edge +1, top -1).
    int laneEdgeAt(int y, int& sign) const;
    // The song's lane: its volume line and its end (where it is cut off).
    float songGainNow() const;
    double songLengthNow() const;
    juce::Rectangle<float> songWave() const;
    bool songLineAt(juce::Point<int> point) const;
    bool songEndAt(juce::Point<int> point) const;
    juce::Rectangle<int> soloBox(juce::Rectangle<int> row) const { return { row.getRight() - 56, row.getY(), 24, row.getHeight() }; }
    // Pictures' tracks: the lock, left of the solo button.
    juce::Rectangle<int> lockBox(juce::Rectangle<int> row) const { return { row.getRight() - 78, row.getY(), 22, row.getHeight() }; }
    juce::Rectangle<int> songNameArea() const { const auto a = songArea(); return { 0, a.getY(), nameWidth, a.getHeight() }; }
    float songVolumeFrom = 1.0f;
    juce::String warpClick; // A Command-click on an edge that did not drag: added to the selection (or taken out).
public:
    // Where the song's volume line is (the checks drag it), and its end.
    juce::Point<int> songLinePoint(double seconds) const;
    juce::Point<int> songEndPoint() const;
    // A point on the song's waveform (away from its volume line), and on its name.
    juce::Point<int> songWavePoint(double seconds) const;
    juce::Point<int> songNamePoint() const { return songNameArea().getCentre().withX(40); }
    // A track's name's bottom edge (the checks drag it) and its solo button.
    juce::Point<int> laneBottomPoint(const juce::String& layerId) const;
    juce::Point<int> laneTopPoint(const juce::String& layerId) const;
    juce::Point<int> soloPoint(const juce::String& layerId) const;
    juce::Point<int> lockPoint(const juce::String& layerId) const;
    // A point on the ruler at a moment (the checks move the playhead there).
    juce::Point<int> rulerPoint(double seconds) const { return { juce::roundToInt(timeToX(seconds)), rulerArea().getCentreY() }; }
private:
    // A selection rectangle being dragged over the lanes: its corners, as
    // times and heights in the lanes' own space (so it holds while scrolling),
    // and what was selected before it (Shift or Command: it adds to that).
    double marqueeFromTime = 0.0, marqueeToTime = 0.0;
    int marqueeFromY = 0, marqueeToY = 0;
    juce::StringArray marqueeBase;
    juce::Rectangle<float> marqueeBounds() const;
    void updateMarquee();
    // Something dragged in from elsewhere: where it would go.
    Meeting transitionTarget;
    juce::String dropLayer;
    double dropTime = -1.0;

    // Geometry.
    juce::Rectangle<int> bodyArea() const;
    juce::Rectangle<int> rulerArea() const;
    juce::Rectangle<int> lanesArea() const;  // The clips' part of the layer lanes (visible).
    juce::Rectangle<int> namesArea() const;  // The layers' names.
    juce::Rectangle<int> songArea() const;   // The song's lane (clips' part).
    float timeToX(double seconds) const;
    double xToTime(float x) const;
    double totalLength() const;
    int laneAt(int y) const;
    juce::Rectangle<int> laneBounds(const Lane& lane) const; // Visible, in component space (clips' part).
    const LayerView* layerView(const juce::String& layerId) const;
    juce::Rectangle<float> clipBounds(const Lane& lane, const ClipView& clip) const;
    // The clip under a point (with the edge it is near: -1 start, 1 end).
    const ClipView* clipAt(juce::Point<int> point, int* edge = nullptr, const Lane** laneOut = nullptr) const;
    const TransitionView* transitionAt(juce::Point<int> point) const;
    // A transition's edge under a point that can be dragged to lengthen or
    // shorten it (-1 its beginning, 1 its end; a transition from or to
    // nothing keeps its clip's end where it is).
    const TransitionView* transitionEdgeAt(juce::Point<int> point, int& edge) const;
    int dropMarkerAt(juce::Point<int> point) const;
    // Within this many pixels of a cut between touching clips, a transition goes between them; further in, onto that clip's edge.
    static constexpr float cutReach = 10.0f;
    Meeting meetingNear(juce::Point<int> point) const;
    // Near the playhead, a clip's edge or a drop (within a few pixels), it
    // goes there; else, with the magnet on (Project's "beatSnap") and a
    // tempo, to the nearest beat (or bar, zoomed far out). `allowed` false
    // (Alt held): where it is.
    double snap(double time, const juce::StringArray& ignoring, bool allowed);
    // What a drag snaps to besides the start and the playhead (the clips'
    // edges and the drops), taken once as it begins: what it moves, and any
    // edge that follows it (the end of the clip before a dragged one, which
    // shows until the next starts; a lyric's end at the project's end), would
    // otherwise pull it back to where it was a moment before. `dragged`: the
    // clips moved; `draggedDrop`: the drop moved; `projectEndMoves`: the song's
    // end (the project's) is what moves.
    void takeSnapTargets(const juce::StringArray& dragged, int draggedDrop = -1, bool projectEndMoves = false);
    std::vector<double> snapTargets;
    bool snapTargetsTaken = false;
    // The playhead, clicked or dragged on the ruler: near a clip's start or
    // end (within a few pixels) it goes there, while its magnet is on (the
    // project's "playheadSnap", on by default). Never to the beats. `allowed`
    // false (Alt held): where it is.
    double snapPlayhead(double time, bool allowed);
    // The song's beats (with a tempo): bar 1's downbeat and a beat's length.
    bool beats(double& offset, double& beatLength) const;
    bool beatSnapOn() const;
    BeatGrid beatGrid() const;
    // The beats' spacing drawn and snapped to at this zoom: a beat, or whole
    // bars when beats would crowd (0: none).
    double gridStep(double beatLength, double minimumPixels) const;
    void paintBeatGrid(juce::Graphics& g, juce::Rectangle<int> area, float alpha);

    void refresh();
    void layOutLanes();
    void updateScrollBars();
    void scrollToKeepPlayheadVisible();
    void setViewStart(double seconds);

    void paintRuler(juce::Graphics& g);
    void paintLane(juce::Graphics& g, const Lane& lane);
    void paintClip(juce::Graphics& g, const Lane& lane, const LayerView& layer, const ClipView& clip);
    void paintTransitions(juce::Graphics& g, const Lane& lane);
    void paintNames(juce::Graphics& g);
    void paintSong(juce::Graphics& g);
    // Volume tags, drawn after the playhead so it never cuts through them
    // (each with the clip region it was painted in).
    struct OverPlayhead
    {
        juce::Rectangle<int> clip;
        std::function<void(juce::Graphics&)> draw;
    };
    std::vector<OverPlayhead> overPlayhead;
    void drawOverPlayhead(juce::Graphics& g, std::function<void(juce::Graphics&)> draw);
    // Zooms by `factor` keeping the time under `anchorX` where it is.
    void zoomAround(double factor, float anchorX);

    void beginMove(const ClipView& clip, const Lane& lane, double mouseTime);
    void beginMarquee(const juce::MouseEvent& e, double time);
    // `y`: where the pointer is (over another track of their kind, the clips go onto it).
    void dragMove(double mouseTime, int y, bool snapping);
    void dragTrim(double mouseTime, bool snapping);
    void dragWarp(double mouseTime, bool snapping);
    void endGesture();

    void showClipMenu(const juce::String& clipId);
    void showTransitionMenu(const juce::String& transitionId);
    void showLayerMenu(const juce::String& layerId);
    void showRulerMenu(double time, int marker);
    void startRename(const juce::String& layerId);
    void finishRename(bool keep);
    // Removes the selected clips (a script's leave the timeline); `ripple`
    // (Shift-Delete): the clips after each on its track move back into its place.
    void removeSelected(bool ripple = false);
    // After a move or a start trimmed: clips the dragged ones now start on are overwritten.
    void overwriteCovered();
public:
    // "Use its audio" on the selected video clips: their sound onto an audio track.
    void useSelectedClipsAudio();
private:
    void clearSelectedTiming();
    void addLayer(LayerKind kind, int index = -1);
    // A visualizer clip on a visualizer track from `time` (selected).
    void addVisualizerClip(const juce::String& layerId, double time);
    // Right-click below the layers' names: a new video, text or audio layer.
    void showAddLayerMenu();

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LayerTimeline)
};
