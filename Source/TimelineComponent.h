#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"

class TimelineComponent : public juce::Component,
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
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    void setPlayheadPosition(double timeInSeconds);
    void setTotalDuration(double duration);
    void refreshEvents();
    void selectEvent(int index);

    double getTimeAtX(int x) const;
    int getXAtTime(double time) const;
    int getSelectedEventIndex() const { return selectedEventIndex; }

    std::function<void(int eventIndex, double newStartTime)> onEventTimingChanged;
    std::function<void(int eventIndex)> onEventSelected;

private:
    LyricManager& lyricManager;

    juce::ScrollBar horizontalScrollBar;

    double playheadTime = 0.0;
    double totalDuration = 300.0;
    double pixelsPerSecond = 10.0;
    double viewOffset = 0.0;
    bool userIsZooming = false;
    int selectedEventIndex = -1;

    enum class DragMode { None, MoveEvent, ResizeStart, ResizeEnd };
    DragMode dragMode = DragMode::None;
    int dragEventIndex = -1;
    double dragStartTime = 0.0;
    double dragOriginalValue = 0.0;

    static constexpr int trackHeight = 30;
    static constexpr int headerHeight = 25;
    static constexpr int minEventWidth = 20;
    static constexpr double minEventDuration = 0.05;

    juce::Rectangle<int> getEventBounds(int index) const;
    int getEventAtPosition(juce::Point<int> pos) const;
    DragMode getDragModeAtPosition(juce::Point<int> pos, int eventIndex) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineComponent)
};
