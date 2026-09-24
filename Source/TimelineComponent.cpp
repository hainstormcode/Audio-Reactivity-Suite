#include "TimelineComponent.h"
#include "LyricLookAndFeel.h"

#include <array>
#include <cmath>

namespace
{
constexpr double minimumTimelineDuration = 30.0;
constexpr double minimumZoom = 1.0;
constexpr double maximumZoom = 400.0;
constexpr double autoFollowDelayMs = 1200.0;
}

TimelineComponent::TimelineComponent(LyricManager& mgr)
    : lyricManager(mgr), horizontalScrollBar(false)
{
    horizontalScrollBar.addListener(this);
    horizontalScrollBar.setColour(juce::ScrollBar::thumbColourId,
                                  LyricTheme::muted.withAlpha(0.72f));
    horizontalScrollBar.setColour(juce::ScrollBar::trackColourId,
                                  LyricTheme::raised.withAlpha(0.72f));
    addAndMakeVisible(horizontalScrollBar);
    setTitle("Lyric timing timeline");
    setDescription("Drag lyric clips to adjust timing. Drag their edges to resize them.");
    setTooltip("Drag a cue to move it; drag an edge to adjust its duration. Double-click clears its timing. Command-scroll zooms.");
    setWantsKeyboardFocus(true);

    lastStateVersion = lyricManager.stateVersion.load();
    updateTimelineExtent();
    startTimerHz(15);
}

TimelineComponent::~TimelineComponent()
{
    if (dragMode != DragMode::None)
    {
        if (dragChangedTiming) lyricManager.syncToState();
        lyricManager.endEdit();
    }
    stopTimer();
    horizontalScrollBar.removeListener(this);
}

void TimelineComponent::paint(juce::Graphics& g)
{
    auto rulerArea = getRulerArea();
    const auto trackArea = getTrackArea();
    const auto laneArea = getLaneArea();

    g.fillAll(LyricTheme::canvas);

    g.setColour(LyricTheme::raised.withAlpha(0.74f));
    g.fillRect(rulerArea);
    g.setColour(LyricTheme::border.withAlpha(0.72f));
    g.drawHorizontalLine(rulerArea.getBottom() - 1, 0.0f, (float)getWidth());

    if (trackArea.isEmpty())
        return;

    g.setColour(LyricTheme::panel.withAlpha(0.72f));
    g.fillRoundedRectangle(laneArea.toFloat(), 7.0f);
    g.setColour(LyricTheme::border.withAlpha(0.62f));
    g.drawRoundedRectangle(laneArea.toFloat().reduced(0.5f), 7.0f, 1.0f);

    const double visibleStart = viewOffset;
    const double visibleEnd = viewOffset + getVisibleDuration();
    const double majorStep = getMajorGridStep();
    const double minorStep = majorStep / 4.0;
    const double firstTick = std::floor(visibleStart / minorStep) * minorStep;

    for (double time = firstTick; time <= visibleEnd + minorStep * 0.25; time += minorStep)
    {
        const int tickIndex = juce::roundToInt(time / minorStep);
        const bool isMajor = (tickIndex % 4) == 0;
        const float x = (float)trackArea.getX()
                      + (float)((time - visibleStart) * pixelsPerSecond);

        if (x < (float)trackArea.getX() - 1.0f || x > (float)trackArea.getRight() + 1.0f)
            continue;

        g.setColour(LyricTheme::border.withAlpha(isMajor ? 0.55f : 0.22f));
        g.drawVerticalLine(juce::roundToInt(x),
                           (float)rulerArea.getBottom() - (isMajor ? 9.0f : 5.0f),
                           (float)trackArea.getBottom());

        if (isMajor)
        {
            const bool showTenths = majorStep < 1.0;
            const auto label = formatTime(juce::jmax(0.0, time), showTenths);
            const int labelWidth = showTenths ? 54 : 46;
            int labelX = juce::roundToInt(x) + 5;
            if (labelX + labelWidth > rulerArea.getRight() - 68)
                labelX = juce::roundToInt(x) - labelWidth - 5;

            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(10.5f));
            g.drawText(label, labelX, rulerArea.getY() + 4, labelWidth,
                       rulerArea.getHeight() - 9,
                       juce::Justification::centredLeft, false);
        }
    }

    const auto& events = lyricManager.getEvents();
    const int activeEvent = lyricManager.getActiveLyricIndex(playheadTime);

    auto drawEvent = [&](int index)
    {
        if (index < 0 || index >= (int)events.size())
            return;

        const auto eventBounds = getEventBounds(index);
        if (eventBounds.isEmpty() || !eventBounds.intersects(trackArea))
            return;

        const bool isSelected = index == selectedEventIndex;
        const bool isHovered = index == hoveredEventIndex;
        const bool isActive = index == activeEvent;

        auto fill = LyricTheme::raised;
        auto outline = LyricTheme::border;
        auto eventText = LyricTheme::text;

        if (isHovered)
        {
            fill = fill.brighter(0.07f);
            outline = LyricTheme::accentBlue.withAlpha(0.82f);
        }
        if (isSelected)
        {
            fill = LyricTheme::raised.overlaidWith(
                LyricTheme::accentBlue.withAlpha(0.28f));
            outline = LyricTheme::accentBlue;
        }
        if (isActive)
        {
            fill = LyricTheme::accent;
            outline = LyricTheme::accent.brighter(0.12f);
            eventText = LyricTheme::canvas;
        }

        auto eventRect = eventBounds.toFloat();
        if (isSelected)
        {
            g.setColour(LyricTheme::accentBlue.withAlpha(0.13f));
            g.fillRoundedRectangle(eventRect.expanded(3.0f, 3.0f), 7.0f);
        }

        g.setColour(fill);
        g.fillRoundedRectangle(eventRect, 5.0f);
        g.setColour(outline);
        g.drawRoundedRectangle(eventRect.reduced(0.5f), 5.0f,
                               isSelected ? 1.6f : 1.0f);

        const bool showHandles = isSelected || isHovered;
        if (showHandles && eventBounds.getWidth() >= 18)
        {
            g.setColour(eventText.withAlpha(0.62f));
            const float handleTop = eventRect.getCentreY() - 7.0f;
            g.fillRoundedRectangle(eventRect.getX() + 4.0f, handleTop,
                                   2.0f, 14.0f, 1.0f);
            g.fillRoundedRectangle(eventRect.getRight() - 6.0f, handleTop,
                                   2.0f, 14.0f, 1.0f);
        }

        if (eventBounds.getWidth() >= 34)
        {
            auto textArea = eventBounds.reduced(showHandles ? 9 : 7, 0);
            g.setColour(eventText);
            g.setFont(juce::Font(juce::FontOptions(isSelected ? 11.5f : 11.0f,
                                                   isSelected ? juce::Font::bold : juce::Font::plain)));
            g.drawText(events[index].text, textArea,
                       juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour(eventText.withAlpha(0.9f));
            g.fillEllipse(eventRect.withSizeKeepingCentre(4.0f, 4.0f));
        }
    };

    // Selected events are painted last, so they remain legible when short events overlap.
    for (int i = 0; i < (int)events.size(); ++i)
        if (i != selectedEventIndex)
            drawEvent(i);
    drawEvent(selectedEventIndex);

    const int playheadX = trackArea.getX()
                        + juce::roundToInt((playheadTime - viewOffset) * pixelsPerSecond);
    if (playheadX >= trackArea.getX() && playheadX <= trackArea.getRight())
    {
        g.setColour(LyricTheme::danger.withAlpha(0.16f));
        g.fillRect(playheadX - 2, trackArea.getY(), 5, trackArea.getHeight());
        g.setColour(LyricTheme::danger);
        g.drawVerticalLine(playheadX, (float)rulerArea.getBottom(),
                           (float)trackArea.getBottom());

        juce::Path marker;
        marker.addTriangle((float)playheadX - 5.0f, (float)rulerArea.getBottom(),
                           (float)playheadX + 5.0f, (float)rulerArea.getBottom(),
                           (float)playheadX, (float)rulerArea.getBottom() + 7.0f);
        g.fillPath(marker);
    }

    const auto playheadLabel = formatTime(playheadTime, true);
    auto timeBadge = rulerArea.removeFromRight(64).reduced(4, 5);
    g.setColour(LyricTheme::canvas.withAlpha(0.88f));
    g.fillRoundedRectangle(timeBadge.toFloat(), 5.0f);
    g.setColour(LyricTheme::text);
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText(playheadLabel, timeBadge, juce::Justification::centred, false);

    int timedCount = 0;
    for (const auto& event : events)
        if (event.startTime >= 0.0)
            ++timedCount;

    if (timedCount == 0)
    {
        // A script with no timings otherwise looks like a broken, empty track.
        g.setColour(LyricTheme::panel);
        g.fillRoundedRectangle(laneArea.toFloat().reduced(1.0f), 6.0f);
        g.setColour(LyricTheme::text.withAlpha(0.88f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(events.empty() ? "Add lyrics in Script to begin your timeline"
                                  : "Start timing  /  Play your DAW  /  Tap Down Arrow for each line",
                   laneArea.reduced(16, 3),
                   juce::Justification::centred, true);
    }
    else if (trackArea.getHeight() >= 84)
    {
        const int helperY = trackArea.getBottom() - 20;
        g.setColour(LyricTheme::muted.withAlpha(0.9f));
        g.setFont(juce::FontOptions(9.5f));
        g.drawText("Drag to move / edges resize / double-click clears",
                   trackArea.getX() + 8, helperY,
                   juce::jmax(0, trackArea.getWidth() - 130), 16,
                   juce::Justification::centredLeft, true);
        g.drawText(juce::String(timedCount) + " / " + juce::String((int)events.size()) + " timed",
                   trackArea.getRight() - 116, helperY, 108, 16,
                   juce::Justification::centredRight, false);
    }
}

void TimelineComponent::resized()
{
    horizontalScrollBar.setBounds(getLocalBounds().removeFromBottom(scrollBarHeight)
                                                  .reduced(6, 2));
    if (fitViewActive)
        fitToEvents();
    else
        updateScrollBar();
}

void TimelineComponent::timerCallback()
{
    bool needsRepaint = false;
    const int currentStateVersion = lyricManager.stateVersion.load();
    if (currentStateVersion != lastStateVersion)
    {
        lastStateVersion = currentStateVersion;
        updateTimelineExtent();
        needsRepaint = true;
    }

    const bool autoFollowAllowed = dragMode == DragMode::None
                               && juce::Time::getMillisecondCounterHiRes() >= autoFollowResumeMs;
    if (playheadMovedSinceLastTick && autoFollowAllowed)
    {
        const double visibleDuration = getVisibleDuration();
        const double safeStart = viewOffset + visibleDuration * 0.10;
        const double safeEnd = viewOffset + visibleDuration * 0.88;

        if (playheadTime < safeStart || playheadTime > safeEnd)
        {
            viewOffset = juce::jlimit(0.0, getMaxViewOffset(),
                                      playheadTime - visibleDuration * 0.18);
            updateScrollBar();
        }
    }

    if (playheadMovedSinceLastTick)
        needsRepaint = true;
    playheadMovedSinceLastTick = false;

    if (needsRepaint)
        repaint();
}

void TimelineComponent::mouseDown(const juce::MouseEvent& e)
{
    if (!getTrackArea().contains(e.getPosition()))
        return;

    grabKeyboardFocus();
    suspendAutoFollow();
    updateHover(e.getPosition());

    const int eventIndex = getEventAtPosition(e.getPosition());
    if (eventIndex >= 0)
    {
        selectedEventIndex = eventIndex;
        if (onEventSelected)
            onEventSelected(eventIndex);

        dragMode = getDragModeAtPosition(e.getPosition(), eventIndex);
        dragEventIndex = eventIndex;
        dragStartTime = getTimeAtX(e.getPosition().getX());
        dragOriginalStart = lyricManager.getEvents()[eventIndex].startTime;
        dragOriginalDuration = lyricManager.getEvents()[eventIndex].duration;
        dragChangedTiming = false;
        lyricManager.beginEdit();
        updateMouseCursor();
        repaint();
        return;
    }

    dragMode = DragMode::None;
    dragEventIndex = -1;
    setPlayheadPosition(getTimeAtX(e.getPosition().getX()));
    repaint();
}

void TimelineComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (dragMode == DragMode::None || dragEventIndex < 0)
        return;

    auto& events = lyricManager.getEditableEvents();
    if (dragEventIndex >= (int)events.size())
        return;

    suspendAutoFollow();
    const double currentTime = getTimeAtX(e.getPosition().getX());
    const double delta = currentTime - dragStartTime;

    if (dragMode == DragMode::MoveEvent)
    {
        const double newTime = juce::jmax(0.0, dragOriginalStart + delta);
        if (onEventTimingChanged)
            onEventTimingChanged(dragEventIndex, newTime);
    }
    else if (dragMode == DragMode::ResizeEnd)
    {
        events[dragEventIndex].duration = juce::jmax(minEventDuration,
                                                     dragOriginalDuration + delta);
    }
    else if (dragMode == DragMode::ResizeStart)
    {
        const double originalEnd = dragOriginalStart
                                 + juce::jmax(minEventDuration, dragOriginalDuration);
        const double newTime = juce::jlimit(0.0, originalEnd - minEventDuration,
                                            dragOriginalStart + delta);
        if (onEventTimingChanged)
            onEventTimingChanged(dragEventIndex, newTime);
        events[dragEventIndex].duration = originalEnd - newTime;
    }

    dragChangedTiming = true;
    updateTimelineExtent();
    repaint();
}

void TimelineComponent::mouseUp(const juce::MouseEvent& e)
{
    if (dragChangedTiming
        && (dragMode == DragMode::ResizeStart || dragMode == DragMode::ResizeEnd))
    {
        lyricManager.syncToState();
        lastStateVersion = lyricManager.stateVersion.load();
    }

    if (dragMode != DragMode::None)
        lyricManager.endEdit();
    dragMode = DragMode::None;
    dragEventIndex = -1;
    dragChangedTiming = false;
    updateHover(e.getPosition());
    updateMouseCursor();
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!getTrackArea().contains(e.getPosition()))
        return;

    const int eventIndex = getEventAtPosition(e.getPosition());
    if (eventIndex >= 0)
    {
        lyricManager.clearTiming(eventIndex);
        selectedEventIndex = eventIndex;
        hoveredEventIndex = -1;
        hoveredDragMode = DragMode::None;
        updateMouseCursor();
        updateTimelineExtent();
        repaint();
    }
    else
    {
        fitToEvents();
    }
}

void TimelineComponent::mouseMove(const juce::MouseEvent& e)
{
    updateHover(e.getPosition());
}

void TimelineComponent::mouseExit(const juce::MouseEvent&)
{
    if (hoveredEventIndex != -1)
    {
        hoveredEventIndex = -1;
        hoveredDragMode = DragMode::None;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void TimelineComponent::mouseWheelMove(const juce::MouseEvent& e,
                                       const juce::MouseWheelDetails& wheel)
{
    suspendAutoFollow();

    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double delta = (double)wheel.deltaY;
        if (std::abs(delta) > 0.0001)
        {
            const double anchor = getTimeAtX(e.getPosition().getX());
            zoomBy(std::pow(1.12, delta * 3.0), anchor);
        }
        return;
    }

    const double horizontalDelta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) * 0.25
                                 ? (double)wheel.deltaX
                                 : (double)wheel.deltaY;
    if (std::abs(horizontalDelta) <= 0.0001)
        return;

    fitViewActive = false;
    viewOffset -= horizontalDelta * getVisibleDuration() * 0.16;
    viewOffset = juce::jlimit(0.0, getMaxViewOffset(), viewOffset);
    updateScrollBar();
    repaint();
}

void TimelineComponent::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    if (bar != &horizontalScrollBar)
        return;

    suspendAutoFollow();
    fitViewActive = false;
    viewOffset = juce::jlimit(0.0, getMaxViewOffset(), newRangeStart);
    repaint();
}

void TimelineComponent::setPlayheadPosition(double timeInSeconds)
{
    const double clampedTime = juce::jmax(0.0, timeInSeconds);
    if (std::abs(clampedTime - playheadTime) > 0.0001)
    {
        playheadTime = clampedTime;
        playheadMovedSinceLastTick = true;

        if (playheadTime + 5.0 > totalDuration)
        {
            totalDuration = playheadTime + 10.0;
            updateScrollBar();
        }
    }
}

void TimelineComponent::setTotalDuration(double duration)
{
    requestedDuration = juce::jmax(0.0, duration);
    updateTimelineExtent();
    repaint();
}

void TimelineComponent::refreshEvents()
{
    const int eventCount = (int)lyricManager.getEvents().size();
    if (selectedEventIndex >= eventCount)
        selectedEventIndex = eventCount - 1;
    if (hoveredEventIndex >= eventCount)
        hoveredEventIndex = -1;

    lastStateVersion = lyricManager.stateVersion.load();
    updateTimelineExtent();
    repaint();
}

void TimelineComponent::selectEvent(int index)
{
    const auto& events = lyricManager.getEvents();
    if (index < 0 || index >= (int)events.size())
    {
        selectedEventIndex = -1;
        repaint();
        return;
    }

    selectedEventIndex = index;
    if (events[index].startTime >= 0.0)
    {
        const double visibleDuration = getVisibleDuration();
        if (events[index].startTime < viewOffset
            || events[index].startTime > viewOffset + visibleDuration)
        {
            viewOffset = juce::jlimit(0.0, getMaxViewOffset(),
                                      events[index].startTime - visibleDuration * 0.28);
            updateScrollBar();
        }
    }
    repaint();
}

void TimelineComponent::fitToEvents()
{
    const auto trackArea = getTrackArea();
    if (trackArea.getWidth() <= 0)
        return;

    const double contentEnd = juce::jmax(10.0, getProjectEndTime() + 2.0);
    fitViewActive = true;
    pixelsPerSecond = juce::jlimit(minimumZoom, maximumZoom,
                                   (double)trackArea.getWidth() / contentEnd);
    viewOffset = 0.0;
    suspendAutoFollow();
    updateTimelineExtent();
    repaint();
}

void TimelineComponent::zoomBy(double factor, double anchorTime)
{
    if (!std::isfinite(factor) || factor <= 0.0)
        return;

    const auto trackArea = getTrackArea();
    if (trackArea.getWidth() <= 0)
        return;

    if (anchorTime < 0.0)
        anchorTime = viewOffset + getVisibleDuration() * 0.5;

    fitViewActive = false;
    const double anchorPixel = (anchorTime - viewOffset) * pixelsPerSecond;
    pixelsPerSecond = juce::jlimit(minimumZoom, maximumZoom,
                                   pixelsPerSecond * factor);
    viewOffset = anchorTime - anchorPixel / pixelsPerSecond;
    viewOffset = juce::jlimit(0.0, getMaxViewOffset(), viewOffset);
    suspendAutoFollow();
    updateScrollBar();
    repaint();
}

double TimelineComponent::getTimeAtX(int x) const
{
    const auto trackArea = getTrackArea();
    return viewOffset + (double)(x - trackArea.getX()) / pixelsPerSecond;
}

int TimelineComponent::getXAtTime(double time) const
{
    return juce::roundToInt(time * pixelsPerSecond);
}

juce::Rectangle<int> TimelineComponent::getRulerArea() const
{
    return getLocalBounds().removeFromTop(juce::jmin(rulerHeight, getHeight()));
}

juce::Rectangle<int> TimelineComponent::getTrackArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop(juce::jmin(rulerHeight, area.getHeight()));
    area.removeFromBottom(juce::jmin(scrollBarHeight, area.getHeight()));
    return area;
}

juce::Rectangle<int> TimelineComponent::getLaneArea() const
{
    const auto trackArea = getTrackArea();
    if (trackArea.isEmpty())
        return {};

    const bool hasGuidanceSpace = trackArea.getHeight() >= 84;
    const int spaceForGuidance = hasGuidanceSpace ? 34 : 12;
    const int desiredHeight = juce::jlimit(24, 54,
                                           juce::jmax(24, trackArea.getHeight() - spaceForGuidance));
    const int laneHeight = juce::jmin(desiredHeight, trackArea.getHeight());
    const int idealY = trackArea.getCentreY() - laneHeight / 2
                     - (hasGuidanceSpace ? 3 : 0);
    const int laneY = juce::jlimit(trackArea.getY(), trackArea.getBottom() - laneHeight,
                                     idealY);
    return { trackArea.getX() + 4, laneY,
             juce::jmax(0, trackArea.getWidth() - 8), laneHeight };
}

juce::Rectangle<int> TimelineComponent::getEventBounds(int index) const
{
    const auto& events = lyricManager.getEvents();
    if (index < 0 || index >= (int)events.size() || events[index].startTime < 0.0)
        return {};

    const auto laneArea = getLaneArea();
    if (laneArea.isEmpty())
        return {};

    const auto& event = events[index];
    const int startX = getTrackArea().getX()
                     + juce::roundToInt((event.startTime - viewOffset) * pixelsPerSecond);
    const double visualDuration = event.duration > 0.0 ? event.duration : 1.0;
    const int width = juce::jmax(minEventWidth,
                                 juce::roundToInt(visualDuration * pixelsPerSecond));
    return { startX, laneArea.getY() + 5, width,
             juce::jmax(1, laneArea.getHeight() - 10) };
}

int TimelineComponent::getEventAtPosition(juce::Point<int> position) const
{
    const auto& events = lyricManager.getEvents();
    if (selectedEventIndex >= 0 && selectedEventIndex < (int)events.size()
        && getEventBounds(selectedEventIndex).contains(position))
    {
        return selectedEventIndex;
    }

    for (int i = (int)events.size() - 1; i >= 0; --i)
        if (getEventBounds(i).contains(position))
            return i;
    return -1;
}

TimelineComponent::DragMode TimelineComponent::getDragModeAtPosition(
    juce::Point<int> position, int eventIndex) const
{
    const auto bounds = getEventBounds(eventIndex);
    if (bounds.isEmpty())
        return DragMode::None;

    const int relativeX = position.getX() - bounds.getX();
    if (relativeX <= 7)
        return DragMode::ResizeStart;
    if (relativeX >= bounds.getWidth() - 8)
        return DragMode::ResizeEnd;
    return DragMode::MoveEvent;
}

void TimelineComponent::updateHover(juce::Point<int> position)
{
    const int newHoveredEvent = getEventAtPosition(position);
    const auto newHoverMode = newHoveredEvent >= 0
                            ? getDragModeAtPosition(position, newHoveredEvent)
                            : DragMode::None;

    if (newHoveredEvent != hoveredEventIndex || newHoverMode != hoveredDragMode)
    {
        hoveredEventIndex = newHoveredEvent;
        hoveredDragMode = newHoverMode;
        if (newHoveredEvent >= 0)
        {
            const auto& cue = lyricManager.getEvents()[(size_t)newHoveredEvent];
            const auto action = newHoverMode == DragMode::MoveEvent ? "Drag to move this cue"
                : newHoverMode == DragMode::ResizeStart ? "Drag to change when this cue starts"
                                                       : "Drag to change when this cue ends";
            setTooltip(cue.text + "\n" + formatTime(cue.startTime, true) + " - "
                       + formatTime(cue.startTime + cue.duration, true) + "\n" + action);
        }
        else
            setTooltip("Drag a cue to move it; drag an edge to adjust its duration. Double-click clears its timing. Command-scroll zooms.");
        updateMouseCursor();
        repaint();
    }
}

void TimelineComponent::updateMouseCursor()
{
    const auto mode = dragMode != DragMode::None ? dragMode : hoveredDragMode;
    if (mode == DragMode::ResizeStart || mode == DragMode::ResizeEnd)
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    else if (dragMode == DragMode::MoveEvent)
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    else if (mode == DragMode::MoveEvent)
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void TimelineComponent::updateTimelineExtent()
{
    const double projectEnd = getProjectEndTime();
    const double tailPadding = juce::jmax(5.0, getVisibleDuration() * 0.08);
    totalDuration = juce::jmax(minimumTimelineDuration,
                               juce::jmax(requestedDuration,
                                          juce::jmax(projectEnd + tailPadding,
                                                     playheadTime + 5.0)));
    viewOffset = juce::jlimit(0.0, getMaxViewOffset(), viewOffset);
    updateScrollBar();
}

void TimelineComponent::updateScrollBar()
{
    const double visibleDuration = getVisibleDuration();
    if (visibleDuration <= 0.0)
    {
        horizontalScrollBar.setRangeLimits(0.0, totalDuration);
        return;
    }

    const double rangeEnd = juce::jmax(totalDuration, visibleDuration);
    viewOffset = juce::jlimit(0.0, juce::jmax(0.0, rangeEnd - visibleDuration),
                              viewOffset);
    horizontalScrollBar.setRangeLimits(0.0, rangeEnd);
    horizontalScrollBar.setCurrentRange(viewOffset, visibleDuration,
                                        juce::dontSendNotification);
}

void TimelineComponent::suspendAutoFollow()
{
    autoFollowResumeMs = juce::Time::getMillisecondCounterHiRes() + autoFollowDelayMs;
}

double TimelineComponent::getProjectEndTime() const
{
    double endTime = 0.0;
    for (const auto& event : lyricManager.getEvents())
    {
        if (event.startTime < 0.0)
            continue;
        endTime = juce::jmax(endTime, event.startTime
                                      + (event.duration > 0.0 ? event.duration : 1.0));
    }
    return endTime;
}

double TimelineComponent::getVisibleDuration() const
{
    return pixelsPerSecond > 0.0
         ? (double)getTrackArea().getWidth() / pixelsPerSecond
         : 0.0;
}

double TimelineComponent::getMaxViewOffset() const
{
    return juce::jmax(0.0, totalDuration - getVisibleDuration());
}

double TimelineComponent::getMajorGridStep() const
{
    static constexpr std::array<double, 16> steps {
        0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0,
        30.0, 60.0, 120.0, 300.0, 600.0, 900.0, 1800.0, 3600.0
    };
    const double desiredSeconds = 82.0 / juce::jmax(minimumZoom, pixelsPerSecond);
    for (const auto step : steps)
        if (step >= desiredSeconds)
            return step;
    return steps.back();
}

juce::String TimelineComponent::formatTime(double seconds, bool includeTenths) const
{
    seconds = juce::jmax(0.0, seconds);
    const int totalWholeSeconds = (int)std::floor(seconds);
    const int hours = totalWholeSeconds / 3600;
    const int minutes = (totalWholeSeconds / 60) % 60;
    const int wholeSeconds = totalWholeSeconds % 60;

    juce::String result;
    if (hours > 0)
        result = juce::String(hours) + ":" + juce::String(minutes).paddedLeft('0', 2)
               + ":" + juce::String(wholeSeconds).paddedLeft('0', 2);
    else
        result = juce::String(minutes) + ":" + juce::String(wholeSeconds).paddedLeft('0', 2);

    if (includeTenths && hours == 0)
        result += "." + juce::String((int)std::floor(std::fmod(seconds, 1.0) * 10.0));
    return result;
}
