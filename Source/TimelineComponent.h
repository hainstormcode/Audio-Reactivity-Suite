#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"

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

    std::function<void(int eventIndex, double newStartTime)> onEventTimingChanged;
    std::function<void(int eventIndex)> onEventSelected;
    std::function<void(int eventIndex)> onEventMenu; // Right-click a cue.

    // Arrangement lanes. Snapshot names give the Blend lane its rows.
    void setSnapshots(const juce::StringArray& names);
    // The DAW's Blend as heard during playback (drawn when the plugin does
    // not follow its own lane).
    void traceBlend(double time, float value);
    void setOnsets(std::vector<double> times);
    // Hovering a transition diamond previews it (-1: none); clicking opens its menu.
    std::function<void(int transitionIndex)> onTransitionHover;
    std::function<void(int transitionIndex)> onTransitionClick;
    std::function<void()> onSnapshotPerSection;
    std::function<void(const juce::String&)> onNotice;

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
    bool dragChangedTiming = false;
    int dragKeyIndex = -1, dragDropIndex = -1;

    juce::StringArray snapshotNames;
    std::vector<std::pair<double, float>> blendTrace; // (time, blend), sorted.
    std::vector<double> onsets;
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
