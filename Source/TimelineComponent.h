#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "AppHost.h"
#include "BeatGrid.h"

class TimelineComponent : public juce::Component,
                          public juce::SettableTooltipClient,
                          public juce::Timer,
                          public juce::ScrollBar::Listener
{
public:
    TimelineComponent(LyricManager& mgr);
    ~TimelineComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    void setPlayheadPosition(double timeInSeconds);
    void setTotalDuration(double duration);
    void refreshEvents();
    void selectEvent(int index);
    void fitToEvents();
    void zoomBy(double factor, double anchorTime = -1.0);

    double getTimeAtX(int x) const;
    int getXAtTime(double time) const;
    int getSelectedEventIndex() const { return selectedEventIndex; }
    // Selecting as Timing Lab does: a rectangle dragged over empty space
    // selects the cues and Blend points it touches (Shift or Command: added
    // to those selected); Command or Shift on a cue adds it, or a range (the
    // script decides: onEventClicked); a selected cue or point dragged moves
    // every one selected with it; Delete removes the selected points.
    // The script's selected lines, shown selected here (the editor keeps them in step).
    void setSelectedEvents(const std::vector<int>& indices);
    const std::vector<int>& getSelectedEvents() const { return selectedEvents; }
    const std::vector<int>& getSelectedKeys() const { return selectedKeys; }
    std::function<void(int eventIndex, const juce::ModifierKeys& mods)> onEventClicked; // Command or Shift on a cue.
    std::function<void(const std::vector<int>& eventIndices)> onEventsSelected;       // A rectangle's cues.

    std::function<void(int eventIndex, double newStartTime)> onEventTimingChanged;
    std::function<void(int eventIndex)> onEventSelected;
    std::function<void(int eventIndex)> onEventMenu; // Right-click a cue.
    // The beats drawn behind the cues (bars stronger): the song's in the
    // app, the DAW project's in a plug-in; none while it gives no tempo.
    std::function<BeatGrid()> beatGrid;

    // Arrangement lanes. Snapshot names give the Blend lane its rows.
    void setSnapshots(const juce::StringArray& names);
    // Hovering a transition diamond previews it (-1: none); clicking opens its menu.
    std::function<void(int transitionIndex)> onTransitionHover;
    std::function<void(int transitionIndex)> onTransitionClick;
    std::function<void()> onSnapshotPerSection;
    std::function<void(const juce::String&)> onNotice;

    // The app: an audio track under the lanes shows the song's waveform
    // (drop a file on it, or click it to choose one), and clicking the ruler
    // or the audio track moves the playhead.
    void setAppHost(AppHost* host);
    void setAudioDropHighlight(bool highlighted);
    // Audio Playground has no cues: the Blend lane takes the whole track.
    void setShowsCues(bool shows);

private:
    LyricManager& lyricManager;

    juce::ScrollBar horizontalScrollBar;

    double playheadTime = 0.0;
    double totalDuration = 30.0;
    double requestedDuration = 0.0;
    double pixelsPerSecond = 10.0;
    double viewOffset = 0.0;
    double autoFollowResumeMs = 0.0;
    bool playheadMovedSinceLastTick = false;
    bool fitViewActive = false;
    int lastStateVersion = -1;
    int selectedEventIndex = -1;
    int hoveredEventIndex = -1;

    enum class DragMode { None, MoveEvent, ResizeStart, ResizeEnd, MoveKey, MoveDrop };
    DragMode dragMode = DragMode::None;
    DragMode hoveredDragMode = DragMode::None;
    int dragEventIndex = -1;
    double dragStartTime = 0.0;
    double dragOriginalStart = 0.0;
    double dragOriginalDuration = 0.0;
    // Where the dragged cue's start may go (findDragLimits).
    double dragMinStart = 0.0, dragMaxStart = 0.0;
    void findDragLimits(int index);
    // hasSections, worked out once per script version.
    mutable int sectionsVersion = -1;
    mutable size_t sectionsEvents = 0;
    mutable bool sectionsShown = false;
    bool dragChangedTiming = false;
    int dragKeyIndex = -1, dragDropIndex = -1;

    // Selection (setSelectedEvents, the rectangle).
    std::vector<int> selectedEvents, selectedKeys;
    bool isEventSelected(int index) const;
    bool isKeySelected(int index) const;
    // A press on empty space: a rectangle once it is dragged; let go
    // without one, what a click there did (a Blend point added, or the
    // playhead moved).
    bool marqueePending = false, marqueeActive = false, marqueeAddsKey = false, marqueeSnaps = true;
    juce::Point<int> marqueeFrom, marqueeTo;
    std::vector<int> marqueeBaseEvents, marqueeBaseKeys;
    juce::Rectangle<int> marqueeBounds() const;
    void updateMarquee();
    // Several cues or points dragged together: each as the drag began, and
    // how far the cues may go (none past a line that is not moving).
    std::vector<std::pair<int, double>> groupCues; // Index, start.
    double groupMinDelta = 0.0, groupMaxDelta = 0.0;
    std::vector<BlendKey> groupKeys;
    juce::Point<int> groupFrom;

    AppHost* appHost = nullptr;
    bool showsCues = true;
    bool audioDropHighlight = false;
    bool scrubbing = false;
    int lastAudioVersion = -1;
    BeatGrid lastGrid; // As last drawn.
    BeatGrid currentGrid() const { return beatGrid && showsCues ? beatGrid() : BeatGrid {}; }
    double lastAudioLength = -1.0;
    juce::Rectangle<int> getAudioLaneArea() const;
    void paintAudioLane(juce::Graphics& g) const;
    void showAudioMenu(juce::Point<int> position);
    void seekTo(int x);

    juce::StringArray snapshotNames;
    int hoveredTransition = -1;
    struct TransitionMark { int x; int index; };

    static constexpr int rulerHeight = 28;
    static constexpr int scrollBarHeight = 14;
    static constexpr int minEventWidth = 22;
    static constexpr double minEventDuration = 0.05;

    juce::Rectangle<int> getRulerArea() const;
    juce::Rectangle<int> getTrackArea() const;
    juce::Rectangle<int> getLaneArea() const;
    juce::Rectangle<int> getSectionBand() const;
    juce::Rectangle<int> getBlendLaneArea() const;
    bool hasSections() const;
    bool showsBlendLane() const;
    float blendAtY(int y, bool snap) const;
    int yAtBlend(float blend) const;
    int keyAt(juce::Point<int> position) const;
    int dropAt(juce::Point<int> position) const;
    std::vector<TransitionMark> transitionMarks() const;
    int transitionAt(juce::Point<int> position) const;
    void paintSections(juce::Graphics& g) const;
    void paintBlendLane(juce::Graphics& g) const;
    void paintDrops(juce::Graphics& g) const;
    void showLaneMenu(juce::Point<int> position);
    void showRulerMenu(juce::Point<int> position);
    static juce::String dropName(int kind);
    juce::Rectangle<int> getEventBounds(int index) const;
    int getEventAtPosition(juce::Point<int> pos) const;
    DragMode getDragModeAtPosition(juce::Point<int> pos, int eventIndex) const;
    void updateHover(juce::Point<int> position);
    void updateMouseCursor();
    void updateTimelineExtent();
    void updateScrollBar();
    void suspendAutoFollow();
    double getProjectEndTime() const;
    double getVisibleDuration() const;
    double getMaxViewOffset() const;
    double getMajorGridStep() const;
    juce::String formatTime(double seconds, bool includeTenths = false) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineComponent)
};
