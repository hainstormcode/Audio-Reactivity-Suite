#include "TimelineComponent.h"
#include <limits>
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
                                  LyricTheme::subtle.withAlpha(0.72f));
    horizontalScrollBar.setColour(juce::ScrollBar::trackColourId,
                                  juce::Colours::transparentBlack);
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

    g.fillAll(LyricTheme::panel);

    g.setColour(LyricTheme::borderSoft);
    g.drawHorizontalLine(rulerArea.getBottom() - 1, 0.0f, (float)getWidth());

    if (trackArea.isEmpty())
        return;

    g.setColour(LyricTheme::canvas);
    g.fillRoundedRectangle(laneArea.toFloat(), 6.0f);
    g.setColour(LyricTheme::borderSoft);
    g.drawRoundedRectangle(laneArea.toFloat().reduced(0.5f), 6.0f, 1.0f);

    // With a tempo, the track's lines are its beats (bars stronger) and the
    // seconds keep to the ruler.
    lastGrid = currentGrid();
    if (lastGrid.isValid())
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(trackArea);
        lastGrid.paint(g, trackArea, viewOffset, viewOffset + getVisibleDuration(), pixelsPerSecond,
                       [this, trackArea](double t) { return (float)trackArea.getX() + (float)((t - viewOffset) * pixelsPerSecond); },
                       LyricTheme::text, 1.4f);
    }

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

        g.setColour(LyricTheme::border.withAlpha(isMajor ? 0.7f : 0.28f));
        g.drawVerticalLine(juce::roundToInt(x),
                           (float)rulerArea.getBottom() - (isMajor ? 9.0f : 5.0f),
                           lastGrid.isValid() ? (float)rulerArea.getBottom() : (float)trackArea.getBottom());

        if (isMajor)
        {
            const bool showTenths = majorStep < 1.0;
            const auto label = formatTime(juce::jmax(0.0, time), showTenths);
            const int labelWidth = showTenths ? 54 : 46;
            int labelX = juce::roundToInt(x) + 5;
            if (labelX + labelWidth > rulerArea.getRight() - 68)
                labelX = juce::roundToInt(x) - labelWidth - 5;

            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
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

        const bool isSelected = isEventSelected(index);
        const bool isHovered = index == hoveredEventIndex;
        const bool isActive = index == activeEvent;

        // A cue is a neutral chip; the selected one has the accent outline,
        // and the line on screen now is the accent itself.
        auto fill = LyricTheme::raised;
        auto outline = LyricTheme::border;
        auto eventText = LyricTheme::text;

        if (isHovered)
        {
            fill = LyricTheme::elevated;
            outline = LyricTheme::borderStrong;
        }
        if (isSelected)
        {
            fill = LyricTheme::raised.overlaidWith(LyricTheme::accent.withAlpha(0.22f));
            outline = LyricTheme::accent;
        }
        if (isActive)
        {
            fill = LyricTheme::accent;
            outline = isSelected ? LyricTheme::text : LyricTheme::accent;
            eventText = LyricTheme::onAccent;
        }

        auto eventRect = eventBounds.toFloat();
        g.setColour(fill);
        g.fillRoundedRectangle(eventRect, 5.0f);
        g.setColour(outline);
        g.drawRoundedRectangle(eventRect.reduced(0.5f), 5.0f,
                               isSelected ? 1.5f : 1.0f);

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
            g.setFont(juce::Font(LyricTheme::ui(11.5f, isSelected || isActive)));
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

    paintSections(g);
    paintBlendLane(g);
    paintDrops(g);
    // A rectangle being dragged: what it selects.
    if (marqueeActive)
    {
        const auto box = marqueeBounds().toFloat();
        g.setColour(LyricTheme::accent.withAlpha(0.12f));
        g.fillRect(box);
        g.setColour(LyricTheme::accent.withAlpha(0.8f));
        g.drawRect(box, 1.0f);
    }
    paintAudioLane(g);

    const int playheadX = trackArea.getX()
                        + juce::roundToInt((playheadTime - viewOffset) * pixelsPerSecond);
    if (playheadX >= trackArea.getX() && playheadX <= trackArea.getRight())
    {
        const int playheadBottom = juce::jmax(trackArea.getBottom(), getAudioLaneArea().getBottom());
        g.setColour(LyricTheme::record.withAlpha(0.14f));
        g.fillRect(playheadX - 2, trackArea.getY(), 5, playheadBottom - trackArea.getY());
        g.setColour(LyricTheme::record);
        g.drawVerticalLine(playheadX, (float)rulerArea.getBottom(), (float)playheadBottom);

        juce::Path marker;
        marker.addTriangle((float)playheadX - 5.0f, (float)rulerArea.getBottom(),
                           (float)playheadX + 5.0f, (float)rulerArea.getBottom(),
                           (float)playheadX, (float)rulerArea.getBottom() + 7.0f);
        g.fillPath(marker);
    }

    const auto playheadLabel = formatTime(playheadTime, true);
    auto timeBadge = rulerArea.removeFromRight(64).reduced(4, 5);
    g.setColour(LyricTheme::record.withAlpha(0.16f));
    g.fillRoundedRectangle(timeBadge.toFloat(), 5.0f);
    g.setColour(LyricTheme::text);
    g.setFont(LyricTheme::ui(10.5f, true));
    g.drawText(playheadLabel, timeBadge, juce::Justification::centred, false);

    int timedCount = 0;
    for (const auto& event : events)
        if (event.startTime >= 0.0)
            ++timedCount;

    if (!showsCues)
    {
        if (!showsBlendLane())
        {
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::label());
            g.drawText("Add a second snapshot above the preview to draw Blend here, over the song",
                       trackArea.reduced(16, 3), juce::Justification::centred, true);
        }
    }
    else if (timedCount == 0)
    {
        // A script with no timings otherwise looks like a broken, empty track.
        g.setColour(LyricTheme::canvas);
        g.fillRoundedRectangle(laneArea.toFloat().reduced(1.0f), 6.0f);
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::label());
        g.drawText(events.empty() ? "Add lyrics in Script to begin your timeline"
                                  : AppMode::pick("Start timing  /  Play your DAW  /  Tap Down Arrow for each line",
                                                  "Start timing  /  Press Space to play  /  Tap Down Arrow for each line"),
                   laneArea.reduced(16, 3),
                   juce::Justification::centred, true);
    }
    else if (getBlendLaneArea().isEmpty() && trackArea.getHeight() >= 84)
    {
        const int helperY = trackArea.getBottom() - 20;
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::ui(10.0f));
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

    if (appHost != nullptr && appHost->getAudioVersion() != lastAudioVersion)
    {
        lastAudioVersion = appHost->getAudioVersion();
        updateTimelineExtent();
        if (const double length = appHost->getAudioLength(); length != lastAudioLength)
        {
            lastAudioLength = length; // A new song: show all of it.
            if (length > 0.0) fitToEvents();
        }
        needsRepaint = true;
    }

    const bool autoFollowAllowed = dragMode == DragMode::None && !scrubbing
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

    if (currentGrid() != lastGrid) // A tempo found or typed, or the DAW's changed.
        needsRepaint = true;
    if (playheadMovedSinceLastTick)
        needsRepaint = true;
    playheadMovedSinceLastTick = false;

    if (needsRepaint)
        repaint();
}

void TimelineComponent::mouseDown(const juce::MouseEvent& e)
{
    const auto position = e.getPosition();
    if (e.mods.isPopupMenu())
    {
        if (appHost != nullptr && getAudioLaneArea().contains(position)) showAudioMenu(position);
        else if (getRulerArea().contains(position) || dropAt(position) >= 0) showRulerMenu(position);
        else if (getBlendLaneArea().contains(position)) showLaneMenu(position);
        else if (const int cue = getEventAtPosition(position); cue >= 0)
        {
            selectedEventIndex = cue;
            if (onEventSelected) onEventSelected(cue);
            if (onEventMenu) onEventMenu(cue);
            repaint();
        }
        return;
    }
    if (appHost != nullptr && getAudioLaneArea().contains(position))
    {
        if (!appHost->hasAudio()) appHost->chooseAudioFile();
        else { scrubbing = true; seekTo(position.x); }
        return;
    }
    if (appHost != nullptr && getRulerArea().contains(position) && dropAt(position) < 0)
    {
        scrubbing = true;
        seekTo(position.x);
        return;
    }
    if (const int drop = dropAt(position); drop >= 0)
    {
        dragMode = DragMode::MoveDrop;
        dragDropIndex = drop;
        lyricManager.beginEdit();
        repaint();
        return;
    }
    if (!getTrackArea().contains(position))
        return;

    grabKeyboardFocus();
    suspendAutoFollow();
    updateHover(e.getPosition());

    if (const int transition = transitionAt(position); transition >= 0)
    {
        if (onTransitionClick) onTransitionClick(transition);
        return;
    }
    const bool adding = e.mods.isShiftDown() || e.mods.isCommandDown();
    if (getBlendLaneArea().contains(position))
    {
        const int key = keyAt(position);
        if (key < 0)
        {
            // Empty: a rectangle if dragged, else a point added there (when let go).
            marqueePending = true;
            marqueeAddsKey = true;
            marqueeSnaps = !e.mods.isAltDown();
            marqueeFrom = marqueeTo = position;
            return;
        }
        if (adding)
        {
            // Shift or Command: added to the points selected, or taken out.
            if (isKeySelected(key)) selectedKeys.erase(std::find(selectedKeys.begin(), selectedKeys.end(), key));
            else selectedKeys.push_back(key);
            repaint();
            return;
        }
        if (!isKeySelected(key)) selectedKeys = { key };
        lyricManager.beginEdit();
        dragMode = DragMode::MoveKey;
        dragKeyIndex = key;
        // The points selected move together.
        groupKeys.clear();
        const auto& keys = lyricManager.getBlendLane();
        for (const int k : selectedKeys)
            if (k >= 0 && k < (int)keys.size()) groupKeys.push_back(keys[(size_t)k]);
        groupFrom = position;
        repaint();
        return;
    }

    const int eventIndex = getEventAtPosition(e.getPosition());
    if (eventIndex >= 0 && adding && onEventClicked)
    {
        // Command: added to the lines selected, or taken out; Shift: a range (the script's way).
        onEventClicked(eventIndex, e.mods);
        repaint();
        return;
    }
    if (eventIndex >= 0)
    {
        // One of several selected: they stay selected, and move together.
        const bool ofSeveral = selectedEvents.size() > 1 && isEventSelected(eventIndex);
        if (!ofSeveral)
        {
            selectedEventIndex = eventIndex;
            if (onEventSelected)
                onEventSelected(eventIndex);
        }
        selectedKeys.clear();
        groupCues.clear();
        if (ofSeveral && getDragModeAtPosition(e.getPosition(), eventIndex) == DragMode::MoveEvent)
        {
            // Each as it is, and how far they may go: no cue past a line
            // (timed, not moving) before or after it in the script.
            const auto& events = lyricManager.getEvents();
            groupMinDelta = -std::numeric_limits<double>::max();
            groupMaxDelta = std::numeric_limits<double>::max();
            for (const int index : selectedEvents)
            {
                if (index < 0 || index >= (int)events.size() || events[(size_t)index].startTime < 0.0) continue;
                const double start = events[(size_t)index].startTime;
                groupCues.emplace_back(index, start);
                groupMinDelta = juce::jmax(groupMinDelta, -start);
                for (int j = 0; j < (int)events.size(); ++j)
                {
                    if (isEventSelected(j) || events[(size_t)j].startTime < 0.0) continue;
                    if (j < index) groupMinDelta = juce::jmax(groupMinDelta, events[(size_t)j].startTime + 0.001 - start);
                    else groupMaxDelta = juce::jmin(groupMaxDelta, events[(size_t)j].startTime - 0.001 - start);
                }
            }
            if (groupMaxDelta < groupMinDelta) groupMaxDelta = groupMinDelta = 0.0;
        }

        dragMode = getDragModeAtPosition(e.getPosition(), eventIndex);
        dragEventIndex = eventIndex;
        dragStartTime = getTimeAtX(e.getPosition().getX());
        dragOriginalStart = lyricManager.getEvents()[eventIndex].startTime;
        dragOriginalDuration = lyricManager.getEvents()[eventIndex].duration;
        findDragLimits(eventIndex);
        dragChangedTiming = false;
        lyricManager.beginEdit();
        updateMouseCursor();
        repaint();
        return;
    }

    // Empty: a rectangle if dragged, else the playhead there (when let go).
    dragMode = DragMode::None;
    dragEventIndex = -1;
    marqueePending = true;
    marqueeAddsKey = false;
    marqueeFrom = marqueeTo = position;
}

bool TimelineComponent::isEventSelected(int index) const
{
    return index >= 0 && (index == selectedEventIndex || std::find(selectedEvents.begin(), selectedEvents.end(), index) != selectedEvents.end());
}

bool TimelineComponent::isKeySelected(int index) const
{
    return std::find(selectedKeys.begin(), selectedKeys.end(), index) != selectedKeys.end();
}

void TimelineComponent::setSelectedEvents(const std::vector<int>& indices)
{
    if (indices == selectedEvents) return;
    selectedEvents = indices;
    repaint();
}

juce::Rectangle<int> TimelineComponent::marqueeBounds() const
{
    // (Both corners in it: a flat drag along a row still touches what it crosses.)
    return juce::Rectangle<int>::leftTopRightBottom(juce::jmin(marqueeFrom.x, marqueeTo.x), juce::jmin(marqueeFrom.y, marqueeTo.y),
                                                    juce::jmax(marqueeFrom.x, marqueeTo.x) + 1, juce::jmax(marqueeFrom.y, marqueeTo.y) + 1);
}

void TimelineComponent::updateMarquee()
{
    const auto box = marqueeBounds();
    // The cues it touches.
    auto cues = marqueeBaseEvents;
    if (showsCues)
        for (int i = 0; i < (int)lyricManager.getEvents().size(); ++i)
            if (getEventBounds(i).intersects(box) && std::find(cues.begin(), cues.end(), i) == cues.end()) cues.push_back(i);
    // The Blend points in it.
    selectedKeys = marqueeBaseKeys;
    if (showsBlendLane())
    {
        const auto& keys = lyricManager.getBlendLane();
        for (int i = 0; i < (int)keys.size(); ++i)
        {
            const juce::Point<int> point { getXAtTime(keys[(size_t)i].time), yAtBlend(keys[(size_t)i].blend) };
            if (box.expanded(4).contains(point) && !isKeySelected(i)) selectedKeys.push_back(i);
        }
    }
    if (cues != selectedEvents && !cues.empty() && onEventsSelected) onEventsSelected(cues);
    repaint();
}

void TimelineComponent::findDragLimits(int index)
{
    // The preview and the export show the last line (in the script) that has
    // started, so a cue moved onto or past a later line's start never shows,
    // and one moved onto or before an earlier line's start hides that line.
    // A dragged cue stops a millisecond short of both. (A cue already hidden
    // before the drag is not held back.)
    const auto& events = lyricManager.getEvents();
    constexpr double margin = 0.001;
    dragMinStart = 0.0;
    dragMaxStart = std::numeric_limits<double>::max();
    const double start = events[(size_t)index].startTime;
    if (start < 0.0) return;
    double earliestLater = std::numeric_limits<double>::max();
    for (size_t j = (size_t)index + 1; j < events.size(); ++j)
        if (events[j].startTime >= 0.0) earliestLater = juce::jmin(earliestLater, events[j].startTime);
    if (earliestLater <= start) return; // Hidden already.
    // The earlier lines that show: none of the lines after them starts at or before them.
    double latestEarlier = -1.0, earliestAfter = start;
    for (int k = index - 1; k >= 0; --k)
    {
        const double other = events[(size_t)k].startTime;
        if (other < 0.0) continue;
        if (other < earliestAfter && other > latestEarlier) latestEarlier = other;
        earliestAfter = juce::jmin(earliestAfter, other);
    }
    if (latestEarlier >= 0.0) dragMinStart = latestEarlier + margin;
    if (earliestLater < std::numeric_limits<double>::max()) dragMaxStart = juce::jmax(dragMinStart, earliestLater - margin);
}

void TimelineComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (scrubbing)
    {
        seekTo(e.getPosition().x);
        return;
    }
    if (marqueePending)
    {
        marqueeTo = e.getPosition();
        if (!marqueeActive && marqueeFrom.getDistanceFrom(marqueeTo) < 4) return;
        if (!marqueeActive)
        {
            // Shift or Command: added to what is selected; else it starts afresh.
            marqueeActive = true;
            const bool adding = e.mods.isShiftDown() || e.mods.isCommandDown();
            marqueeBaseEvents = adding ? selectedEvents : std::vector<int> {};
            marqueeBaseKeys = adding ? selectedKeys : std::vector<int> {};
        }
        updateMarquee();
        return;
    }
    if (dragMode == DragMode::MoveKey && groupKeys.size() > 1)
    {
        // Several points: all by as much (in time, and in Blend).
        const double dt = getTimeAtX(e.getPosition().x) - getTimeAtX(groupFrom.x);
        const float dBlend = blendAtY(e.getPosition().y, false) - blendAtY(groupFrom.y, false);
        auto keys = lyricManager.getBlendLane();
        std::vector<BlendKey> moved;
        for (const auto& was : groupKeys)
        {
            const auto it = std::find(keys.begin(), keys.end(), was);
            if (it != keys.end()) keys.erase(it);
        }
        double earliest = std::numeric_limits<double>::max();
        for (const auto& was : groupKeys) earliest = juce::jmin(earliest, was.time);
        const double shift = juce::jmax(dt, -earliest); // (None before 0.)
        for (const auto& was : groupKeys)
            moved.push_back({ was.time + shift, juce::jlimit(0.0f, 1.0f, was.blend + dBlend) });
        keys.insert(keys.end(), moved.begin(), moved.end());
        lyricManager.setBlendLane(keys);
        const auto& sorted = lyricManager.getBlendLane();
        selectedKeys.clear();
        for (const auto& key : moved)
            if (const auto it = std::find(sorted.begin(), sorted.end(), key); it != sorted.end()) selectedKeys.push_back((int)(it - sorted.begin()));
        groupKeys = moved;
        groupFrom = e.getPosition();
        repaint();
        return;
    }
    if (dragMode == DragMode::MoveKey && dragKeyIndex >= 0)
    {
        auto keys = lyricManager.getBlendLane();
        if (dragKeyIndex >= (int)keys.size()) return;
        const BlendKey moved { juce::jmax(0.0, getTimeAtX(e.getPosition().x)), blendAtY(e.getPosition().y, !e.mods.isAltDown()) };
        keys[(size_t)dragKeyIndex] = moved;
        lyricManager.setBlendLane(keys);
        const auto& sorted = lyricManager.getBlendLane();
        dragKeyIndex = (int)(std::find(sorted.begin(), sorted.end(), moved) - sorted.begin());
        selectedKeys = { dragKeyIndex };
        setTooltip("Blend " + juce::String(juce::roundToInt(moved.blend * 100.0f)) + "% at " + formatTime(moved.time, true));
        repaint();
        return;
    }
    if (dragMode == DragMode::MoveDrop && dragDropIndex >= 0)
    {
        auto drops = lyricManager.getDrops();
        if (dragDropIndex >= (int)drops.size()) return;
        auto moved = drops[(size_t)dragDropIndex];
        moved.time = juce::jmax(0.0, getTimeAtX(e.getPosition().x));
        drops[(size_t)dragDropIndex] = moved;
        lyricManager.setDrops(drops);
        const auto& sorted = lyricManager.getDrops();
        dragDropIndex = (int)(std::find(sorted.begin(), sorted.end(), moved) - sorted.begin());
        repaint();
        return;
    }
    if (dragMode == DragMode::None || dragEventIndex < 0)
        return;

    auto& events = lyricManager.getEditableEvents();
    if (dragEventIndex >= (int)events.size())
        return;

    suspendAutoFollow();
    const double currentTime = getTimeAtX(e.getPosition().getX());
    const double delta = currentTime - dragStartTime;

    if (dragMode == DragMode::MoveEvent && !groupCues.empty())
    {
        // Several cues: all by as much, each keeping its length.
        const double shift = juce::jlimit(groupMinDelta, groupMaxDelta, delta);
        for (const auto& [index, start] : groupCues)
            if (onEventTimingChanged) onEventTimingChanged(index, start + shift);
    }
    else if (dragMode == DragMode::MoveEvent)
    {
        // Later: the whole cue moves, its start and end together. Earlier:
        // its end stays on the next line's start (no gap opens between them).
        const double newTime = juce::jlimit(dragMinStart, dragMaxStart, juce::jmax(0.0, dragOriginalStart + delta));
        if (onEventTimingChanged)
            onEventTimingChanged(dragEventIndex, newTime);
        const bool nextTimed = dragEventIndex + 1 < (int)events.size() && events[(size_t)dragEventIndex + 1].startTime >= 0.0;
        if (delta < 0.0 && nextTimed)
            events[dragEventIndex].duration = juce::jmax(minEventDuration, events[(size_t)dragEventIndex + 1].startTime - newTime);
        else if (dragOriginalDuration > 0.0)
            events[dragEventIndex].duration = juce::jmax(minEventDuration, dragOriginalDuration);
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
        const double newTime = juce::jlimit(juce::jmax(0.0, dragMinStart), juce::jmax(dragMinStart, juce::jmin(originalEnd - minEventDuration, dragMaxStart)),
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
    if (scrubbing)
    {
        scrubbing = false;
        return;
    }
    if (marqueePending)
    {
        const bool dragged = marqueeActive;
        marqueePending = marqueeActive = false;
        if (!dragged)
        {
            selectedKeys.clear();
            if (marqueeAddsKey)
            {
                // A click on the empty lane: a point there.
                lyricManager.beginEdit();
                auto keys = lyricManager.getBlendLane();
                const BlendKey added { juce::jmax(0.0, getTimeAtX(marqueeFrom.x)), blendAtY(marqueeFrom.y, marqueeSnaps) };
                keys.push_back(added);
                lyricManager.setBlendLane(keys);
                lyricManager.endEdit();
                const auto& sorted = lyricManager.getBlendLane();
                selectedKeys = { (int)(std::find(sorted.begin(), sorted.end(), added) - sorted.begin()) };
            }
            else
                setPlayheadPosition(getTimeAtX(marqueeFrom.x));
        }
        repaint();
        return;
    }
    if (dragChangedTiming
        && (dragMode == DragMode::MoveEvent || dragMode == DragMode::ResizeStart || dragMode == DragMode::ResizeEnd))
    {
        lyricManager.syncToState();
        lastStateVersion = lyricManager.stateVersion.load();
    }

    if (dragMode != DragMode::None)
        lyricManager.endEdit();
    dragMode = DragMode::None;
    dragEventIndex = -1;
    dragKeyIndex = -1;
    dragDropIndex = -1;
    groupCues.clear();
    groupKeys.clear();
    repaint();
    dragChangedTiming = false;
    updateHover(e.getPosition());
    updateMouseCursor();
}

bool TimelineComponent::keyPressed(const juce::KeyPress& key)
{
    // Delete (or Backspace): the Blend points selected go.
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && !selectedKeys.empty())
    {
        auto keys = lyricManager.getBlendLane();
        auto doomed = selectedKeys;
        std::sort(doomed.rbegin(), doomed.rend());
        lyricManager.beginEdit();
        for (const int index : doomed)
            if (index >= 0 && index < (int)keys.size()) keys.erase(keys.begin() + index);
        lyricManager.setBlendLane(keys);
        lyricManager.endEdit();
        selectedKeys.clear();
        repaint();
        return true;
    }
    return juce::Component::keyPressed(key);
}

void TimelineComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (const int key = keyAt(e.getPosition()); key >= 0)
    {
        auto keys = lyricManager.getBlendLane();
        keys.erase(keys.begin() + key);
        lyricManager.setBlendLane(keys);
        repaint();
        return;
    }
    if (!getTrackArea().contains(e.getPosition()) || getBlendLaneArea().contains(e.getPosition()))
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
    if (hoveredTransition >= 0)
    {
        hoveredTransition = -1;
        if (onTransitionHover) onTransitionHover(-1);
        repaint();
    }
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
    if (const auto audio = getAudioLaneArea(); !audio.isEmpty())
        area.setBottom(audio.getY() - 2);
    return area;
}

juce::Rectangle<int> TimelineComponent::getAudioLaneArea() const
{
    if (appHost == nullptr) return {};
    auto area = getLocalBounds();
    area.removeFromTop(juce::jmin(rulerHeight, area.getHeight()));
    area.removeFromBottom(juce::jmin(scrollBarHeight, area.getHeight()));
    const int height = juce::jlimit(30, 56, (int)std::lround(area.getHeight() * 0.3));
    return area.removeFromBottom(height).reduced(4, 2);
}

bool TimelineComponent::hasSections() const
{
    // Asked for every cue's bounds (paint, hover): worked out once per script
    // version, not once per cue (a scan of every cue each time made painting
    // and hovering a word-level script grow with the square of its length).
    // (A drag moves a timed cue in place without a new version; it stays timed.)
    const int version = lyricManager.stateVersion.load();
    if (version == sectionsVersion && lyricManager.getEvents().size() == sectionsEvents) return sectionsShown;
    sectionsVersion = version;
    sectionsEvents = lyricManager.getEvents().size();
    sectionsShown = false;
    for (const auto& event : lyricManager.getEvents())
        if (event.section.isNotEmpty() && event.startTime >= 0.0) { sectionsShown = true; break; }
    return sectionsShown;
}

bool TimelineComponent::showsBlendLane() const
{
    // Only the apps have a Blend lane; in a DAW, Blend is automated in the DAW.
    return AppMode::isStandalone() && snapshotNames.size() >= 2 && getTrackArea().getHeight() >= (showsCues ? 70 : 24);
}

juce::Rectangle<int> TimelineComponent::getSectionBand() const
{
    const auto trackArea = getTrackArea();
    if (trackArea.isEmpty() || !hasSections()) return {};
    return { trackArea.getX() + 4, trackArea.getY() + 3, juce::jmax(0, trackArea.getWidth() - 8), 13 };
}

juce::Rectangle<int> TimelineComponent::getBlendLaneArea() const
{
    auto trackArea = getTrackArea();
    if (trackArea.isEmpty() || !showsBlendLane()) return {};
    if (!showsCues) return trackArea.reduced(4, 3);
    const int top = hasSections() ? 18 : 3;
    const int height = juce::jlimit(24, 42, (int)std::lround((trackArea.getHeight() - top) * 0.4));
    return { trackArea.getX() + 4, trackArea.getBottom() - height - 3, juce::jmax(0, trackArea.getWidth() - 8), height };
}

juce::Rectangle<int> TimelineComponent::getLaneArea() const
{
    auto trackArea = getTrackArea();
    if (trackArea.isEmpty() || !showsCues)
        return {};

    // Cues sit between the section band and the Blend lane.
    if (hasSections()) trackArea.removeFromTop(18);
    if (const auto blend = getBlendLaneArea(); !blend.isEmpty())
        trackArea.setBottom(blend.getY() - 4);
    const bool hasGuidanceSpace = getBlendLaneArea().isEmpty() && trackArea.getHeight() >= 84;
    const int spaceForGuidance = hasGuidanceSpace ? 34 : 4;
    const int desiredHeight = juce::jlimit(24, 54,
                                           juce::jmax(24, trackArea.getHeight() - spaceForGuidance));
    const int laneHeight = juce::jmin(desiredHeight, juce::jmax(8, trackArea.getHeight()));
    const int idealY = trackArea.getCentreY() - laneHeight / 2
                     - (hasGuidanceSpace ? 3 : 0);
    const int laneY = juce::jlimit(trackArea.getY(), juce::jmax(trackArea.getY(), trackArea.getBottom() - laneHeight),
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
    const auto clearCueHover = [this]
    {
        if (hoveredEventIndex == -1) return;
        hoveredEventIndex = -1;
        hoveredDragMode = DragMode::None;
        repaint();
    };
    const int transition = transitionAt(position);
    if (transition != hoveredTransition)
    {
        hoveredTransition = transition;
        if (onTransitionHover) onTransitionHover(transition);
        repaint();
    }
    if (transition >= 0)
    {
        setTooltip("Transition from snapshot " + juce::String(transition + 1) + " to " + juce::String(transition + 2)
                   + ": previewing it now. Click to choose the transition.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        clearCueHover();
        return;
    }
    if (const int drop = dropAt(position); drop >= 0)
    {
        const auto& marker = lyricManager.getDrops()[(size_t)drop];
        setTooltip(dropName(marker.kind) + " drop at " + formatTime(marker.time, true) + ". Drag to move; right-click to change or delete.");
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        clearCueHover();
        return;
    }
    if (getRulerArea().contains(position))
    {
        setTooltip("Right-click the ruler to add a drop: a one-shot flash, zoom punch, glitch or glow burst at that moment.");
        setMouseCursor(juce::MouseCursor::NormalCursor);
        clearCueHover();
        return;
    }
    if (getBlendLaneArea().contains(position))
    {
        setTooltip(keyAt(position) >= 0 ? "Drag this Blend point; double-click or right-click to delete it."
                   : "Blend lane: click to add a point (snaps to snapshots; hold Alt for any value). Right-click for options.");
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        clearCueHover();
        return;
    }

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
    double endTime = appHost != nullptr ? appHost->getAudioLength() : 0.0;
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

// --- Arrangement lanes ------------------------------------------------------------------------

void TimelineComponent::setSnapshots(const juce::StringArray& names)
{
    if (names == snapshotNames) return;
    snapshotNames = names;
    repaint();
}

juce::String TimelineComponent::dropName(int kind)
{
    static const char* names[] { "Flash", "Zoom punch", "Glitch", "Glow burst" };
    return names[juce::jlimit(0, 3, kind)];
}

float TimelineComponent::blendAtY(int y, bool snap) const
{
    const auto lane = getBlendLaneArea();
    const float value = juce::jlimit(0.0f, 1.0f, (float)(lane.getBottom() - 4 - y) / (float)juce::jmax(1, lane.getHeight() - 8));
    if (!snap || snapshotNames.size() < 2) return value;
    const float steps = (float)(snapshotNames.size() - 1);
    return std::round(value * steps) / steps;
}

int TimelineComponent::yAtBlend(float blend) const
{
    const auto lane = getBlendLaneArea();
    return lane.getBottom() - 4 - juce::roundToInt(juce::jlimit(0.0f, 1.0f, blend) * (float)(lane.getHeight() - 8));
}

int TimelineComponent::keyAt(juce::Point<int> position) const
{
    const auto trackArea = getTrackArea();
    const auto& keys = lyricManager.getBlendLane();
    for (int i = 0; i < (int)keys.size(); ++i)
    {
        const int x = trackArea.getX() + juce::roundToInt((keys[(size_t)i].time - viewOffset) * pixelsPerSecond);
        if (std::abs(position.x - x) <= 6 && std::abs(position.y - yAtBlend(keys[(size_t)i].blend)) <= 6) return i;
    }
    return -1;
}

int TimelineComponent::dropAt(juce::Point<int> position) const
{
    const auto ruler = getRulerArea();
    if (position.y < ruler.getBottom() - 14 || position.y > ruler.getBottom() + 2) return -1;
    const auto trackArea = getTrackArea();
    const auto& drops = lyricManager.getDrops();
    for (int i = 0; i < (int)drops.size(); ++i)
    {
        const int x = trackArea.getX() + juce::roundToInt((drops[(size_t)i].time - viewOffset) * pixelsPerSecond);
        if (std::abs(position.x - x) <= 6) return i;
    }
    return -1;
}

std::vector<TimelineComponent::TransitionMark> TimelineComponent::transitionMarks() const
{
    std::vector<TransitionMark> marks;
    const auto lane = getBlendLaneArea();
    const int count = snapshotNames.size();
    if (lane.isEmpty() || count < 2) return marks;
    if (lyricManager.getBlendLane().empty()) return marks;
    const auto valueAt = [&](double time) { return blendLaneValueAt(lyricManager.getBlendLane(), time); };
    const auto trackArea = getTrackArea();
    const float steps = (float)(count - 1);
    int previous = -1;
    for (int x = lane.getX(); x <= lane.getRight(); x += 2)
    {
        const double time = getTimeAtX(x);
        const int nearest = juce::roundToInt(valueAt(time) * steps);
        if (previous >= 0 && nearest != previous)
            marks.push_back({ x, juce::jmin(previous, nearest) });
        previous = nearest;
    }
    juce::ignoreUnused(trackArea);
    return marks;
}

int TimelineComponent::transitionAt(juce::Point<int> position) const
{
    const auto lane = getBlendLaneArea();
    if (lane.isEmpty() || std::abs(position.y - lane.getY()) > 8) return -1;
    for (const auto& mark : transitionMarks())
        if (std::abs(position.x - mark.x) <= 7) return mark.index;
    return -1;
}

void TimelineComponent::paintSections(juce::Graphics& g) const
{
    const auto band = getSectionBand();
    if (band.isEmpty()) return;
    const auto& events = lyricManager.getEvents();
    const auto trackArea = getTrackArea();
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(band);
    size_t i = 0;
    while (i < events.size())
    {
        const auto& section = events[i].section;
        size_t end = i + 1;
        while (end < events.size() && events[end].section == section) ++end;
        double from = -1.0, to = -1.0;
        for (size_t k = i; k < end; ++k)
            if (events[k].startTime >= 0.0)
            {
                if (from < 0.0) from = events[k].startTime;
                to = juce::jmax(to, events[k].startTime + (events[k].duration > 0.0 ? events[k].duration : 1.0));
            }
        if (section.isNotEmpty() && from >= 0.0)
        {
            const int x0 = trackArea.getX() + juce::roundToInt((from - viewOffset) * pixelsPerSecond);
            const int x1 = trackArea.getX() + juce::roundToInt((to - viewOffset) * pixelsPerSecond);
            const auto area = juce::Rectangle<int>(x0, band.getY(), juce::jmax(2, x1 - x0 - 2), band.getHeight()).toFloat();
            const auto colour = LyricTheme::sectionColour(section);
            g.setColour(colour.withAlpha(0.22f));
            g.fillRoundedRectangle(area, 3.0f);
            g.setColour(colour);
            g.fillRect(area.withWidth(2.0f));
            g.setFont(LyricTheme::ui(9.0f, true));
            g.drawText(section.toUpperCase(), area.reduced(5.0f, 0.0f), juce::Justification::centredLeft, true);
        }
        i = end;
    }
}

void TimelineComponent::paintBlendLane(juce::Graphics& g) const
{
    const auto lane = getBlendLaneArea();
    if (lane.isEmpty()) return;
    const auto trackArea = getTrackArea();
    const int count = snapshotNames.size();
    const auto& keys = lyricManager.getBlendLane();

    g.setColour(LyricTheme::canvas);
    g.fillRoundedRectangle(lane.toFloat(), 5.0f);
    g.setColour(LyricTheme::borderSoft);
    g.drawRoundedRectangle(lane.toFloat().reduced(0.5f), 5.0f, 1.0f);

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(lane);
    // One faint row per snapshot, numbered at the left.
    for (int i = 0; i < count; ++i)
    {
        const int y = yAtBlend(count > 1 ? (float)i / (float)(count - 1) : 0.0f);
        g.setColour(LyricTheme::snapshotColour(i).withAlpha(0.18f));
        g.drawHorizontalLine(y, (float)lane.getX() + 14.0f, (float)lane.getRight());
        if (lane.getHeight() >= 30 || i == 0 || i == count - 1)
        {
            g.setColour(LyricTheme::snapshotColour(i).withAlpha(0.9f));
            g.setFont(LyricTheme::ui(8.5f, true));
            g.drawText(juce::String(i + 1), lane.getX() + 3, y - 5, 10, 10, juce::Justification::centred, false);
        }
    }

    const auto xAt = [&](double time) { return (float)trackArea.getX() + (float)((time - viewOffset) * pixelsPerSecond); };
    const float steps = (float)juce::jmax(1, count - 1);
    const auto drawHomeStrip = [&](const std::function<float(double)>& valueAt, double from, double to)
    {
        for (int x = juce::jmax(lane.getX(), (int)xAt(from)); x <= juce::jmin(lane.getRight(), (int)xAt(to)); x += 2)
        {
            const int nearest = juce::roundToInt(valueAt(getTimeAtX(x)) * steps);
            g.setColour(LyricTheme::snapshotColour(nearest).withAlpha(0.7f));
            g.fillRect(x, lane.getBottom() - 3, 2, 2);
        }
    };

    if (!keys.empty())
    {
        juce::Path curve;
        curve.startNewSubPath((float)lane.getX(), (float)yAtBlend(keys.front().blend));
        for (const auto& key : keys) curve.lineTo(xAt(key.time), (float)yAtBlend(key.blend));
        curve.lineTo((float)lane.getRight(), (float)yAtBlend(keys.back().blend));
        drawHomeStrip([&](double t) { return blendLaneValueAt(keys, t); }, getTimeAtX(lane.getX()), getTimeAtX(lane.getRight()));
        g.setColour(LyricTheme::text.withAlpha(0.78f));
        g.strokePath(curve, juce::PathStrokeType(1.5f));
        for (int i = 0; i < (int)keys.size(); ++i)
        {
            // Each point in the colour of the snapshot it is nearest.
            const float blend = keys[(size_t)i].blend;
            const auto centre = juce::Point<float>(xAt(keys[(size_t)i].time), (float)yAtBlend(blend));
            g.setColour(LyricTheme::canvas);
            g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(centre));
            g.setColour(i == dragKeyIndex || isKeySelected(i) ? LyricTheme::accent : LyricTheme::snapshotColour(juce::roundToInt(blend * steps)));
            g.drawEllipse(juce::Rectangle<float>(7.5f, 7.5f).withCentre(centre), 1.6f);
            if (isKeySelected(i)) g.drawEllipse(juce::Rectangle<float>(12.5f, 12.5f).withCentre(centre), 1.2f); // (Selected.)
        }
    }
    else
    {
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::ui(10.0f));
        g.drawText("BLEND LANE: click to add a point (it snaps to snapshots; Alt for any value)", lane.reduced(18, 2),
                   juce::Justification::centredLeft, true);
    }
    // Transition diamonds where the nearest snapshot changes.
    for (const auto& mark : transitionMarks())
    {
        const auto centre = juce::Point<float>((float)mark.x, (float)lane.getY() + 1.0f);
        juce::Path diamond;
        diamond.addPolygon(centre, 4, mark.index == hoveredTransition ? 6.5f : 5.0f, juce::MathConstants<float>::pi * 0.25f);
        g.setColour(mark.index == hoveredTransition ? LyricTheme::text : LyricTheme::warning);
        g.fillPath(diamond);
    }
}

void TimelineComponent::paintDrops(juce::Graphics& g) const
{
    const auto trackArea = getTrackArea();
    const auto ruler = getRulerArea();
    for (int i = 0; i < (int)lyricManager.getDrops().size(); ++i)
    {
        const auto& drop = lyricManager.getDrops()[(size_t)i];
        const int x = trackArea.getX() + juce::roundToInt((drop.time - viewOffset) * pixelsPerSecond);
        if (x < trackArea.getX() || x > trackArea.getRight()) continue;
        const juce::Colour colour = LyricTheme::warning;
        g.setColour(colour.withAlpha(0.25f));
        for (int y = trackArea.getY(); y < trackArea.getBottom(); y += 6)
            g.drawVerticalLine(x, (float)y, (float)juce::jmin(y + 3, trackArea.getBottom()));
        juce::Path bolt;
        const float top = (float)ruler.getBottom() - 13.0f;
        bolt.startNewSubPath((float)x + 2.0f, top);
        bolt.lineTo((float)x - 3.0f, top + 7.0f);
        bolt.lineTo((float)x + 1.0f, top + 7.0f);
        bolt.lineTo((float)x - 2.0f, top + 13.0f);
        bolt.lineTo((float)x + 4.0f, top + 5.0f);
        bolt.lineTo((float)x, top + 5.0f);
        bolt.closeSubPath();
        g.setColour(i == dragDropIndex ? LyricTheme::text : colour);
        g.fillPath(bolt);
    }
}

void TimelineComponent::showLaneMenu(juce::Point<int> position)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const int key = keyAt(position);
    if (key >= 0) menu.addItem(1, "Delete this point");
    if (showsCues) menu.addItem(3, "Make a snapshot for each section", true);
    menu.addItem(4, "Clear the lane", !lyricManager.getBlendLane().empty());
    juce::Component::SafePointer<TimelineComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, key](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& manager = safe->lyricManager;
        auto keys = manager.getBlendLane();
        if (choice == 1 && key >= 0 && key < (int)keys.size())
        {
            keys.erase(keys.begin() + key);
            manager.setBlendLane(keys);
        }
        else if (choice == 3 && safe->onSnapshotPerSection) safe->onSnapshotPerSection();
        else if (choice == 4) manager.setBlendLane({});
        safe->repaint();
    });
}

void TimelineComponent::showRulerMenu(juce::Point<int> position)
{
    juce::PopupMenu menu, add;
    menu.setLookAndFeel(&getLookAndFeel());
    const int drop = dropAt(position);
    const double time = juce::jmax(0.0, getTimeAtX(position.x));
    for (int kind = 0; kind < 4; ++kind) add.addItem(10 + kind, dropName(kind));
    if (drop >= 0)
    {
        const int current = lyricManager.getDrops()[(size_t)drop].kind;
        juce::PopupMenu change;
        for (int kind = 0; kind < 4; ++kind) change.addItem(20 + kind, dropName(kind), true, kind == current);
        menu.addSubMenu("Drop kind", change);
        menu.addItem(2, "Delete this drop");
    }
    else
        menu.addSubMenu("Add a drop here (" + formatTime(time, true) + ")", add);
    juce::Component::SafePointer<TimelineComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, drop, time](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto drops = safe->lyricManager.getDrops();
        if (choice >= 10 && choice < 14)
        {
            drops.push_back({ time, choice - 10 });
            if (safe->onNotice)
                safe->onNotice(dropName(choice - 10) + " drop added: a one-shot hit at " + safe->formatTime(time, true)
                               + " (strength: Beat choreography > Drop hits)");
        }
        else if (choice >= 20 && choice < 24 && drop >= 0 && drop < (int)drops.size()) drops[(size_t)drop].kind = choice - 20;
        else if (choice == 2 && drop >= 0 && drop < (int)drops.size()) drops.erase(drops.begin() + drop);
        else return;
        safe->lyricManager.setDrops(drops);
        safe->repaint();
    });
}

// --- The app's audio track -----------------------------------------------------

void TimelineComponent::setAppHost(AppHost* host)
{
    appHost = host;
    lastAudioVersion = -1;
    setTitle(host != nullptr ? "Timeline and audio track" : "Lyric timing timeline");
    updateTimelineExtent();
    resized();
    repaint();
}

void TimelineComponent::setShowsCues(bool shows)
{
    if (showsCues == shows) return;
    showsCues = shows;
    if (!shows)
        setTooltip("Blend over the song: click to add a key, drag keys to move them. Click the ruler or the audio track to move the playhead.");
    repaint();
}

void TimelineComponent::setAudioDropHighlight(bool highlighted)
{
    if (audioDropHighlight == highlighted) return;
    audioDropHighlight = highlighted;
    repaint(getAudioLaneArea().expanded(3));
}

void TimelineComponent::seekTo(int x)
{
    if (appHost == nullptr) return;
    const double length = appHost->getAudioLength();
    const double time = juce::jlimit(0.0, length > 0.0 ? length : getProjectEndTime(), getTimeAtX(x));
    appHost->setPlayPosition(time);
    setPlayheadPosition(time);
    repaint();
}

void TimelineComponent::paintAudioLane(juce::Graphics& g) const
{
    const auto area = getAudioLaneArea();
    if (area.isEmpty() || appHost == nullptr) return;
    const auto lane = area.toFloat();
    g.setColour(LyricTheme::canvas);
    g.fillRoundedRectangle(lane, 6.0f);

    if (!appHost->hasAudio())
    {
        // Empty: an inviting drop zone.
        juce::Path outline;
        outline.addRoundedRectangle(lane.reduced(1.0f), 6.0f);
        juce::Path dashed;
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType(1.2f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour((audioDropHighlight ? LyricTheme::accent : LyricTheme::border).withAlpha(audioDropHighlight ? 1.0f : 0.9f));
        g.fillPath(dashed);
        g.setColour(audioDropHighlight ? LyricTheme::accent : LyricTheme::subtle);
        g.setFont(LyricTheme::Type::label());
        g.drawText(audioDropHighlight ? "Drop to use this song" : "AUDIO  /  Drop a song here, or click to choose one",
                   area.reduced(12, 0), juce::Justification::centred, true);
        return;
    }

    // The waveform of the visible part of the song.
    const double visibleStart = viewOffset, visibleEnd = viewOffset + getVisibleDuration();
    const double length = appHost->getAudioLength();
    const double shownEnd = juce::jmin(visibleEnd, length);
    if (shownEnd > visibleStart)
    {
        // On screen, as the ruler and cues place time (getXAtTime ignores the scroll).
        const auto screenX = [this](double time)
        {
            return getTrackArea().getX() + juce::roundToInt((time - viewOffset) * pixelsPerSecond);
        };
        const int x0 = screenX(juce::jmax(0.0, visibleStart));
        const int x1 = screenX(shownEnd);
        const juce::Rectangle<int> wave(x0, area.getY() + 3, juce::jmax(1, x1 - x0), area.getHeight() - 6);
        auto& thumbnail = appHost->getThumbnail();
        g.saveState();
        g.reduceClipRegion(area.reduced(1));
        g.setColour(LyricTheme::audio.withAlpha(0.07f));
        g.fillRect(wave);
        g.setColour(LyricTheme::audio.withAlpha(0.8f));
        if (thumbnail.getNumChannels() > 0)
            thumbnail.drawChannels(g, wave, juce::jmax(0.0, visibleStart), shownEnd, 1.0f);
        g.restoreState();
    }
    g.setColour(audioDropHighlight ? LyricTheme::accent : LyricTheme::borderSoft);
    g.drawRoundedRectangle(lane.reduced(0.5f), 6.0f, audioDropHighlight ? 1.6f : 1.0f);

    // The song's name, on a small tab at the lane's start.
    const auto name = appHost->getAudioFile().getFileName();
    const juce::Font font(LyricTheme::ui(10.5f, true));
    const int width = juce::jmin(area.getWidth() - 12, juce::GlyphArrangement::getStringWidthInt(font, name) + 14);
    const auto tab = juce::Rectangle<int>(area.getX() + 6, area.getY() + 4, width, 16);
    g.setColour(LyricTheme::canvas.withAlpha(0.82f));
    g.fillRoundedRectangle(tab.toFloat(), 4.0f);
    g.setColour(LyricTheme::text);
    g.setFont(font);
    g.drawText(name, tab.reduced(7, 0), juce::Justification::centredLeft, true);
}

void TimelineComponent::showAudioMenu(juce::Point<int> position)
{
    juce::ignoreUnused(position);
    if (appHost == nullptr) return;
    juce::PopupMenu menu;
    menu.addItem(1, appHost->hasAudio() ? "Replace audio..." : "Choose audio...");
    menu.addItem(2, "Remove audio", appHost->hasAudio());
   #if JUCE_MAC
    menu.addItem(3, "Show in Finder", appHost->hasAudio());
   #else
    menu.addItem(3, "Show in Explorer", appHost->hasAudio());
   #endif
    juce::Component::SafePointer<TimelineComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safeThis](int result)
    {
        if (safeThis == nullptr || safeThis->appHost == nullptr) return;
        auto* host = safeThis->appHost;
        if (result == 1) host->chooseAudioFile();
        else if (result == 2) host->removeAudio();
        else if (result == 3) host->getAudioFile().revealToUser();
    });
}
