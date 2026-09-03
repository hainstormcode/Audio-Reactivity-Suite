#include "TimelineComponent.h"
#include "LyricLookAndFeel.h"

TimelineComponent::TimelineComponent(LyricManager& mgr)
    : lyricManager(mgr), horizontalScrollBar(false)
{
    horizontalScrollBar.setRangeLimits(0.0, totalDuration);
    horizontalScrollBar.setCurrentRange(0.0, juce::jmin(30.0, totalDuration));
    horizontalScrollBar.addListener(this);
    addAndMakeVisible(horizontalScrollBar);

    startTimerHz(30);
}

TimelineComponent::~TimelineComponent()
{
    horizontalScrollBar.removeListener(this);
}

void TimelineComponent::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    auto trackArea = bounds.withTrimmedTop(headerHeight)
                           .withTrimmedBottom(20); // space for scrollbar

    // Background
    g.fillAll(juce::Colour(0xff0d131d));

    // Header background
    g.setColour(LyricTheme::raised.withAlpha(0.72f));
    g.fillRect(bounds.withHeight(headerHeight));

    // Draw time grid lines
    g.setColour(LyricTheme::border.withAlpha(0.55f));
    double visibleStart = viewOffset;
    double visibleEnd = viewOffset + (double)trackArea.getWidth() / pixelsPerSecond;

    // Determine grid spacing
    double gridStep = 1.0;
    if (pixelsPerSecond < 5.0) gridStep = 10.0;
    else if (pixelsPerSecond < 20.0) gridStep = 5.0;
    else if (pixelsPerSecond < 50.0) gridStep = 2.0;

    double firstGrid = std::floor(visibleStart / gridStep) * gridStep;
    for (double t = firstGrid; t <= visibleEnd; t += gridStep)
    {
        int x = trackArea.getX() + getXAtTime(t) - getXAtTime(visibleStart);
        if (x >= trackArea.getX() && x <= trackArea.getRight())
        {
            g.drawLine((float)x, (float)trackArea.getY(),
                       (float)x, (float)trackArea.getBottom(), 1.0f);

            // Time label
            int mins = (int)(t / 60.0);
            double secs = t - mins * 60.0;
            juce::String label = juce::String(mins) + ":" +
                                 juce::String(secs, 1);
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(label, x - 20, trackArea.getY() - 14, 40, 14,
                       juce::Justification::centred, false);
            g.setColour(LyricTheme::border.withAlpha(0.55f));
        }
    }

    // Draw events
    const auto& events = lyricManager.getEvents();
    for (int i = 0; i < (int)events.size(); ++i)
    {
        auto eventBounds = getEventBounds(i);
        if (!eventBounds.intersects(trackArea)) continue;

        const auto& ev = events[i];

        // Event block
        bool isHighlighted = (playheadTime >= ev.startTime &&
                              (ev.duration <= 0 || playheadTime < ev.startTime + ev.duration));

        juce::Colour bgColour = isHighlighted
            ? LyricTheme::accentBlue.withAlpha(0.85f)
            : LyricTheme::raised;
        juce::Colour borderColour = (i == selectedEventIndex)
            ? LyricTheme::accent
            : isHighlighted ? LyricTheme::accentBlue.brighter(0.18f)
                            : LyricTheme::border;

        g.setColour(bgColour);
        g.fillRoundedRectangle(eventBounds.toFloat(), 3.0f);

        g.setColour(borderColour);
        g.drawRoundedRectangle(eventBounds.toFloat(), 3.0f, 1.0f);

        // Resize handles
        g.setColour(LyricTheme::muted.withAlpha(0.8f));
        g.fillRect(eventBounds.getX(), eventBounds.getY() + 4, 3, eventBounds.getHeight() - 8);
        g.fillRect(eventBounds.getRight() - 3, eventBounds.getY() + 4, 3, eventBounds.getHeight() - 8);

        // Text
        if (eventBounds.getWidth() > 30)
        {
            g.setColour(LyricTheme::text);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText(ev.text, eventBounds.reduced(8, 0),
                       juce::Justification::centredLeft, true);
        }

        // Index number
        g.setColour(LyricTheme::text.withAlpha(0.62f));
        g.setFont(juce::FontOptions(9.0f));
        g.drawText(juce::String(i + 1), eventBounds.reduced(2),
                   juce::Justification::topRight, true);
    }

    // Draw playhead
    int phX = trackArea.getX() + getXAtTime(playheadTime) - getXAtTime(viewOffset);
    if (phX >= trackArea.getX() && phX <= trackArea.getRight())
    {
        g.setColour(LyricTheme::danger);
        g.drawLine((float)phX, (float)trackArea.getY(),
                   (float)phX, (float)trackArea.getBottom(), 2.0f);

        // Playhead triangle
        juce::Path triangle;
        triangle.addTriangle((float)(phX - 5), (float)trackArea.getY(),
                             (float)(phX + 5), (float)trackArea.getY(),
                             (float)phX, (float)(trackArea.getY() + 8));
        g.fillPath(triangle);
    }

    // Empty state
    if (events.empty())
    {
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(14.0f));
        g.drawText("Add lyrics, play the DAW, then tap ↓ to place each line",
                   trackArea, juce::Justification::centred, true);
    }
}

void TimelineComponent::resized()
{
    auto bounds = getLocalBounds();
    auto bottomBar = bounds.removeFromBottom(20);
    horizontalScrollBar.setBounds(bottomBar);
}

void TimelineComponent::timerCallback()
{
    // Auto-scroll to follow playhead during playback, but not when user is zooming
    if (!userIsZooming)
    {
        auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);
        double visibleEnd = viewOffset + (double)trackArea.getWidth() / pixelsPerSecond;

        if (playheadTime > visibleEnd - 1.0)
        {
            viewOffset = juce::jmax(0.0, playheadTime - (double)trackArea.getWidth() / pixelsPerSecond + 2.0);
            horizontalScrollBar.setCurrentRange(viewOffset, horizontalScrollBar.getCurrentRangeSize());
        }
    }

    repaint();
}

void TimelineComponent::mouseDown(const juce::MouseEvent& e)
{
    auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);
    if (!trackArea.contains(e.getPosition())) return;

    int eventIdx = getEventAtPosition(e.getPosition());
    if (eventIdx >= 0)
    {
        selectedEventIndex = eventIdx;
        if (onEventSelected)
            onEventSelected(eventIdx);
        repaint();

        dragMode = getDragModeAtPosition(e.getPosition(), eventIdx);
        dragEventIndex = eventIdx;
        dragStartTime = getTimeAtX(e.getPosition().getX());
        const auto& events = lyricManager.getEvents();
        if (dragMode == DragMode::MoveEvent)
            dragOriginalValue = events[eventIdx].startTime;
        else if (dragMode == DragMode::ResizeStart)
            dragOriginalValue = events[eventIdx].startTime;
        else if (dragMode == DragMode::ResizeEnd)
            dragOriginalValue = events[eventIdx].duration;
    }
    else
    {
        // Click on empty space: move playhead
        double clickTime = getTimeAtX(e.getPosition().getX());
        setPlayheadPosition(clickTime);
    }
}

void TimelineComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (dragMode == DragMode::None || dragEventIndex < 0) return;

    auto& events = lyricManager.getEditableEvents();
    if (dragEventIndex >= (int)events.size()) return;

    double currentTime = getTimeAtX(e.getPosition().getX());
    double delta = currentTime - dragStartTime;

    if (dragMode == DragMode::MoveEvent)
    {
        double newTime = juce::jmax(0.0, dragOriginalValue + delta);
        if (onEventTimingChanged)
            onEventTimingChanged(dragEventIndex, newTime);
    }
    else if (dragMode == DragMode::ResizeEnd)
    {
        double newDuration = juce::jmax(minEventDuration, dragOriginalValue + delta);
        events[dragEventIndex].duration = newDuration;
    }
    else if (dragMode == DragMode::ResizeStart)
    {
        double newTime = juce::jmax(0.0, dragOriginalValue + delta);
        if (onEventTimingChanged)
            onEventTimingChanged(dragEventIndex, newTime);
    }

    repaint();
}

void TimelineComponent::mouseUp(const juce::MouseEvent& e)
{
    dragMode = DragMode::None;
    dragEventIndex = -1;
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);
    if (!trackArea.contains(e.getPosition())) return;

    int eventIdx = getEventAtPosition(e.getPosition());
    if (eventIdx >= 0)
    {
        // Double-click to clear the timing assignment
        lyricManager.clearTiming(eventIdx);
        selectedEventIndex = eventIdx;
        repaint();
    }
}

void TimelineComponent::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    viewOffset = newRangeStart;
    repaint();
}

void TimelineComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        userIsZooming = true;
        double factor = wheel.deltaY > 0 ? 1.05 : 1.0 / 1.05;
        pixelsPerSecond = juce::jlimit(1.0, 200.0, pixelsPerSecond * factor);

        auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);
        double mouseTime = getTimeAtX(e.getPosition().getX());
        viewOffset = mouseTime - (double)(e.getPosition().getX() - trackArea.getX()) / pixelsPerSecond;
        viewOffset = juce::jmax(0.0, viewOffset);
        horizontalScrollBar.setCurrentRange(viewOffset, (double)trackArea.getWidth() / pixelsPerSecond);
        repaint();

        // Reset flag after a short delay so timerCallback doesn't auto-scroll immediately
        juce::Timer::callAfterDelay(500, [this]() { userIsZooming = false; });
    }
    else
    {
        viewOffset += wheel.deltaY * -5.0;
        viewOffset = juce::jmax(0.0, viewOffset);
        horizontalScrollBar.setCurrentRange(viewOffset, horizontalScrollBar.getCurrentRangeSize());
        repaint();
    }
}

void TimelineComponent::setPlayheadPosition(double timeInSeconds)
{
    playheadTime = timeInSeconds;
}

void TimelineComponent::setTotalDuration(double duration)
{
    totalDuration = duration;
    horizontalScrollBar.setRangeLimits(0.0, totalDuration);
}

void TimelineComponent::refreshEvents()
{
    repaint();
}

void TimelineComponent::selectEvent(int index)
{
    if (index >= 0 && index < (int)lyricManager.getEvents().size())
    {
        selectedEventIndex = index;
        repaint();
    }
}

double TimelineComponent::getTimeAtX(int x) const
{
    auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);
    double relX = (double)(x - trackArea.getX());
    return viewOffset + relX / pixelsPerSecond;
}

int TimelineComponent::getXAtTime(double time) const
{
    return (int)((time) * pixelsPerSecond);
}

juce::Rectangle<int> TimelineComponent::getEventBounds(int index) const
{
    const auto& events = lyricManager.getEvents();
    if (index < 0 || index >= (int)events.size())
        return {};

    const auto& ev = events[index];
    if (ev.startTime < 0.0)
        return {};

    auto trackArea = getLocalBounds().withTrimmedTop(headerHeight).withTrimmedBottom(20);

    int startX = (int)((ev.startTime - viewOffset) * pixelsPerSecond) + trackArea.getX();
    int width = juce::jmax(minEventWidth, (int)(ev.duration * pixelsPerSecond));
    if (ev.duration <= 0) width = juce::jmax(minEventWidth, (int)(1.0 * pixelsPerSecond));

    return juce::Rectangle<int>(startX, trackArea.getY() + 2, width, trackHeight - 4);
}

int TimelineComponent::getEventAtPosition(juce::Point<int> pos) const
{
    const auto& events = lyricManager.getEvents();
    for (int i = (int)events.size() - 1; i >= 0; --i)
    {
        if (getEventBounds(i).contains(pos))
            return i;
    }
    return -1;
}

TimelineComponent::DragMode TimelineComponent::getDragModeAtPosition(
    juce::Point<int> pos, int eventIndex) const
{
    auto bounds = getEventBounds(eventIndex);
    if (bounds.isEmpty()) return DragMode::None;

    int relX = pos.getX() - bounds.getX();
    if (relX < 6) return DragMode::ResizeStart;
    if (relX > bounds.getWidth() - 6) return DragMode::ResizeEnd;
    return DragMode::MoveEvent;
}
