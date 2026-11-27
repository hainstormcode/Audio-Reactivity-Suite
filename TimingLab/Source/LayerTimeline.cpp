#include "LayerTimeline.h"
#include "AppHost.h"
#include "HoverHelp.h"
#include "MediaService.h"
#include "PluginProcessor.h"
#include <cmath>

using namespace TimingIds;

namespace
{
int laneHeightFor(LayerKind kind) { return kind == LayerKind::video ? 60 : 44; }

const char* dropName(int kind)
{
    switch (kind)
    {
        case 1: return "Zoom punch";
        case 2: return "Glitch";
        case 3: return "Glow burst";
        default: return "Flash";
    }
}

juce::Colour dropColour(int kind)
{
    switch (kind)
    {
        case 1: return LyricTheme::info;
        case 2: return juce::Colour(0xffc39bff);
        case 3: return LyricTheme::warning;
        default: return LyricTheme::text;
    }
}

// Ruler steps: the smallest that leaves room for a label.
double rulerStep(double pixelsPerSecond)
{
    for (const double step : { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
        if (step * pixelsPerSecond >= 64.0) return step;
    return 1200.0;
}

constexpr double minimumPixelsPerSecond = 0.5, maximumPixelsPerSecond = 600.0;

// Solo: an "S" in a rounded box (filled in the warning colour when on).
void drawSolo(juce::Graphics& g, juce::Rectangle<float> box, bool on)
{
    if (on)
    {
        g.setColour(LyricTheme::warning);
        g.fillRoundedRectangle(box, 3.0f);
    }
    g.setColour(on ? LyricTheme::warning : LyricTheme::subtle);
    g.drawRoundedRectangle(box.reduced(0.5f), 3.0f, 1.0f);
    g.setColour(on ? juce::Colours::black : LyricTheme::muted);
    g.setFont(LyricTheme::ui(10.0f, true));
    g.drawText("S", box, juce::Justification::centred, false);
}

// A padlock: shut and lit when locked, open and faint when not.
void drawLock(juce::Graphics& g, juce::Rectangle<float> box, bool shut)
{
    const auto c = box.getCentre();
    const float w = box.getWidth() * 0.62f, h = box.getHeight() * 0.42f;
    const auto body = juce::Rectangle<float>(w, h).withCentre({ c.x, c.y + h * 0.42f });
    juce::Path shackle;
    const float r = w * 0.32f, top = body.getY() - r * 1.15f;
    shackle.startNewSubPath(c.x - r, body.getY());
    shackle.lineTo(c.x - r, top);
    shackle.addCentredArc(c.x, top, r, r, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
    shackle.lineTo(c.x + r, shut ? body.getY() : top + r * 0.6f);
    const auto colour = shut ? LyricTheme::accent : LyricTheme::subtle;
    g.setColour(colour);
    g.strokePath(shackle, juce::PathStrokeType(1.4f));
    if (shut) g.fillRoundedRectangle(body, 1.5f);
    else g.drawRoundedRectangle(body.reduced(0.5f), 1.5f, 1.2f);
}

void drawEye(juce::Graphics& g, juce::Rectangle<float> box, bool open, juce::Colour colour)
{
    const auto c = box.getCentre();
    const float w = box.getWidth() * 0.42f, h = box.getHeight() * 0.24f;
    juce::Path eye;
    eye.startNewSubPath(c.x - w, c.y);
    eye.quadraticTo(c.x, c.y - h * 2.0f, c.x + w, c.y);
    eye.quadraticTo(c.x, c.y + h * 2.0f, c.x - w, c.y);
    eye.closeSubPath();
    g.setColour(colour);
    g.strokePath(eye, juce::PathStrokeType(1.3f));
    if (open) g.fillEllipse(juce::Rectangle<float>(h * 1.6f, h * 1.6f).withCentre(c));
    else g.drawLine(c.x - w, c.y + h * 1.8f, c.x + w, c.y - h * 1.8f, 1.4f);
}
}

// --- Construction --------------------------------------------------------------------------------------------

LayerTimeline::LayerTimeline(TimingContext& c) : context(c)
{
    setTitle("Timeline");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);


    LyricTheme::setStyle(zoomOutButton, LyricTheme::ButtonStyle::quiet, "minus", true);
    LyricTheme::setStyle(fitButton, LyricTheme::ButtonStyle::quiet, "fit");
    LyricTheme::setStyle(zoomInButton, LyricTheme::ButtonStyle::quiet, "plus", true);
    zoomOutButton.setTitle("Zoom out");
    zoomInButton.setTitle("Zoom in");
    zoomOutButton.setTooltip("Zoom out (Command-minus, or pinch)");
    zoomInButton.setTooltip("Zoom in (Command-plus, or pinch)");
    fitButton.setTooltip("Show the whole timeline");
    zoomOutButton.onClick = [this] { zoomBy(1.0 / 1.6); };
    zoomInButton.onClick = [this] { zoomBy(1.6); };
    fitButton.onClick = [this] { zoomToFit(); };
    for (auto* button : { &zoomOutButton, &fitButton, &zoomInButton }) addAndMakeVisible(button);

    horizontal.setAutoHide(false);
    horizontal.addListener(this);
    vertical.setAutoHide(true);
    vertical.addListener(this);
    for (auto* bar : { &horizontal, &vertical })
    {
        bar->setColour(juce::ScrollBar::thumbColourId, LyricTheme::subtle.withAlpha(0.7f));
        addAndMakeVisible(bar);
    }

    context.project.addChangeListener(this);
    context.addChangeListener(this);
    context.media.addChangeListener(this);
    refresh();
}

LayerTimeline::~LayerTimeline()
{
    endGesture();
    context.media.removeChangeListener(this);
    context.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

void LayerTimeline::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context.project) refresh();
    else
    {
        if (songSelected && !context.getSelectedClips().isEmpty()) songSelected = false; // Clips selected instead.
        repaint();
    }
}

void LayerTimeline::refresh()
{
    snapshot = context.processor.getSnapshot();
    layOutLanes();
    updateScrollBars();
    repaint();
}

void LayerTimeline::layOutLanes()
{
    lanes.clear();
    int y = 0;
    const auto layers = context.project.getLayers();
    for (int i = layers.getNumChildren(); --i >= 0;)
    {
        const auto layer = layers.getChild(i);
        Lane lane;
        lane.layerId = layer[id].toString();
        lane.name = layer[name].toString();
        lane.kind = TimingProject::kindOf(layer);
        lane.visible = (bool)layer.getProperty(visible, true);
        lane.opacity = (float)layer.getProperty(opacity, 1.0f);
        lane.solo = (bool)layer.getProperty(solo, false);
        lane.locked = (bool)layer.getProperty(TimingIds::locked, false);
        lane.top = y;
        // Its own height when dragged to one.
        const int own = (int)layer.getProperty(trackHeight, 0);
        lane.height = own > 0 ? juce::jlimit(minimumLaneHeight, maximumLaneHeight, own) : laneHeightFor(lane.kind);
        y += lane.height + 1;
        lanes.push_back(lane);
    }
    // Fewer than fill the view: they sit at its bottom, by the song (as
    // DaVinci Resolve stacks its tracks), the room above them. So a track
    // dragged taller by its top edge grows upward, its bottom where it was.
    const int room = juce::jmax(0, lanesArea().getHeight() - y);
    for (auto& lane : lanes) lane.top += room;
    lanesHeight = y + room;
    scrollY = juce::jlimit(0, juce::jmax(0, lanesHeight - lanesArea().getHeight()), scrollY);
}

// --- Geometry ------------------------------------------------------------------------------------------------

juce::Rectangle<int> LayerTimeline::bodyArea() const { return getLocalBounds().withTrimmedTop(headerHeight); }

juce::Rectangle<int> LayerTimeline::rulerArea() const
{
    return bodyArea().removeFromTop(rulerHeight).withTrimmedLeft(nameWidth).withTrimmedRight(scrollbarSize);
}

juce::Rectangle<int> LayerTimeline::lanesArea() const
{
    auto body = bodyArea();
    body.removeFromTop(rulerHeight);
    body.removeFromBottom(scrollbarSize + songHeight);
    return body.withTrimmedLeft(nameWidth).withTrimmedRight(scrollbarSize);
}

juce::Rectangle<int> LayerTimeline::namesArea() const
{
    auto body = bodyArea();
    body.removeFromTop(rulerHeight);
    body.removeFromBottom(scrollbarSize + songHeight);
    return body.withWidth(nameWidth);
}

juce::Rectangle<int> LayerTimeline::songArea() const
{
    auto body = bodyArea();
    body.removeFromBottom(scrollbarSize);
    return body.removeFromBottom(songHeight).withTrimmedLeft(nameWidth).withTrimmedRight(scrollbarSize);
}

float LayerTimeline::timeToX(double seconds) const
{
    return (float)lanesArea().getX() + (float)((seconds - viewStart) * pixelsPerSecond);
}

double LayerTimeline::xToTime(float x) const
{
    return viewStart + (double)(x - (float)lanesArea().getX()) / pixelsPerSecond;
}

double LayerTimeline::totalLength() const
{
    double length = snapshot != nullptr ? snapshot->duration : 0.0;
    if (auto* app = context.host()) length = juce::jmax(length, app->getAudioLength());
    return juce::jmax(10.0, length) * 1.04 + 2.0;
}

int LayerTimeline::laneAt(int y) const
{
    const auto area = lanesArea();
    if (y < area.getY() || y >= area.getBottom()) return -1;
    const int inLanes = y - area.getY() + scrollY;
    for (size_t i = 0; i < lanes.size(); ++i)
        if (inLanes >= lanes[i].top && inLanes < lanes[i].top + lanes[i].height + 1) return (int)i;
    return -1;
}

juce::Rectangle<int> LayerTimeline::laneBounds(const Lane& lane) const
{
    const auto area = lanesArea();
    return { area.getX(), area.getY() + lane.top - scrollY, area.getWidth(), lane.height };
}

const LayerView* LayerTimeline::layerView(const juce::String& layerId) const
{
    if (snapshot == nullptr) return nullptr;
    const int index = snapshot->layerIndex(layerId);
    return index >= 0 ? &snapshot->layers[(size_t)index] : nullptr;
}

juce::Rectangle<float> LayerTimeline::clipBounds(const Lane& lane, const ClipView& clip) const
{
    const auto area = laneBounds(lane).toFloat();
    const float x1 = timeToX(clip.start), x2 = timeToX(clip.end);
    return { x1, area.getY() + 3.0f, juce::jmax(2.0f, x2 - x1), area.getHeight() - 6.0f };
}

const ClipView* LayerTimeline::clipAt(juce::Point<int> point, int* edge, const Lane** laneOut) const
{
    const int index = laneAt(point.y);
    if (index < 0 || !lanesArea().contains(point)) return nullptr;
    const auto& lane = lanes[(size_t)index];
    const auto* view = layerView(lane.layerId);
    if (view == nullptr) return nullptr;
    // The top-most first: a later clip starts over an earlier one's held end.
    for (int i = (int)view->clips.size(); --i >= 0;)
    {
        const auto& clip = view->clips[(size_t)i];
        const auto bounds = clipBounds(lane, clip);
        if (!bounds.expanded(3.0f, 0.0f).contains(point.toFloat())) continue;
        if (edge != nullptr)
        {
            *edge = 0;
            if (bounds.getWidth() >= 14.0f)
            {
                if ((float)point.x <= bounds.getX() + 5.0f) *edge = -1;
                else if ((float)point.x >= bounds.getRight() - 5.0f) *edge = 1;
            }
        }
        if (laneOut != nullptr) *laneOut = &lane;
        return &clip;
    }
    return nullptr;
}

const TransitionView* LayerTimeline::transitionAt(juce::Point<int> point) const
{
    const int index = laneAt(point.y);
    if (index < 0 || snapshot == nullptr) return nullptr;
    const auto& lane = lanes[(size_t)index];
    const auto area = laneBounds(lane).toFloat();
    for (const auto& transition : snapshot->transitions)
    {
        if (transition.layer != lane.layerId) continue;
        const float x1 = timeToX(transition.begin), x2 = timeToX(transition.finish);
        const float middle = (x1 + x2) * 0.5f;
        // The badge in its middle, or its band when it is wide enough to aim at.
        const auto badge = juce::Rectangle<float>(22.0f, 22.0f).withCentre({ middle, area.getCentreY() });
        if (badge.contains(point.toFloat())) return &transition;
        if (x2 - x1 >= 18.0f && juce::Rectangle<float>(x1, area.getY(), x2 - x1, area.getHeight()).contains(point.toFloat())
            && std::abs((float)point.y - area.getCentreY()) < area.getHeight() * 0.22f)
            return &transition;
    }
    return nullptr;
}

const TransitionView* LayerTimeline::transitionEdgeAt(juce::Point<int> point, int& edge) const
{
    edge = 0;
    const int index = laneAt(point.y);
    if (index < 0 || snapshot == nullptr || !lanesArea().contains(point)) return nullptr;
    const auto& lane = lanes[(size_t)index];
    const auto area = laneBounds(lane).toFloat();
    if ((float)point.y < area.getY() + 3.0f || (float)point.y > area.getBottom() - 3.0f) return nullptr;
    const TransitionView* best = nullptr;
    float bestDistance = 5.0f;
    for (const auto& transition : snapshot->transitions)
    {
        if (transition.layer != lane.layerId) continue;
        const float x1 = timeToX(transition.begin), x2 = timeToX(transition.finish);
        // (A narrow band: its edges only, the badge between them stays clickable.)
        if (x2 - x1 < 10.0f) continue;
        if (transition.fromClip >= 0)
            if (const float d = std::abs((float)point.x - x1); d < bestDistance) { bestDistance = d; best = &transition; edge = -1; }
        if (transition.toClip >= 0)
            if (const float d = std::abs((float)point.x - x2); d < bestDistance) { bestDistance = d; best = &transition; edge = 1; }
    }
    if (best == nullptr) edge = 0;
    return best;
}

int LayerTimeline::dropMarkerAt(juce::Point<int> point) const
{
    if (snapshot == nullptr || !rulerArea().contains(point)) return -1;
    for (size_t i = 0; i < snapshot->drops.size(); ++i)
        if (std::abs(timeToX(snapshot->drops[i].time) - (float)point.x) <= 6.0f) return (int)i;
    return -1;
}

LayerTimeline::Meeting LayerTimeline::meetingNear(juce::Point<int> point) const
{
    Meeting best;
    const int index = laneAt(point.y);
    if (index < 0) return best;
    const auto& lane = lanes[(size_t)index];
    if (lane.kind == LayerKind::audio) return best; // Sound: no transitions.
    const auto* view = layerView(lane.layerId);
    if (view == nullptr || view->clips.empty()) return best;
    float bestDistance = 40.0f;
    const auto consider = [&](const juce::String& from, const juce::String& to, double time, float distance)
    {
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = { lane.layerId, from, to, time, true };
        }
    };
    const auto& clips = view->clips;
    for (size_t i = 0; i < clips.size(); ++i)
    {
        const auto& clip = clips[i];
        const bool touchesBefore = i > 0 && std::abs(clips[i - 1].end - clip.start) < 1.0e-3;
        const bool touchesAfter = i + 1 < clips.size() && std::abs(clip.end - clips[i + 1].start) < 1.0e-3;
        const float fromStart = (float)point.x - timeToX(clip.start), fromEnd = (float)point.x - timeToX(clip.end);
        if (touchesBefore)
        {
            // At a cut between two clips that touch: on it, between them;
            // further into either clip, that clip's own entrance or exit.
            if (std::abs(fromStart) <= cutReach) consider(clips[i - 1].id, clip.id, clip.start, std::abs(fromStart));
            else if (fromStart > 0.0f) consider({}, clip.id, clip.start, fromStart - cutReach);
        }
        else
            consider({}, clip.id, clip.start, std::abs(fromStart));
        if (touchesAfter)
        {
            if (fromEnd < -cutReach) consider(clip.id, {}, clip.end, -fromEnd - cutReach);
        }
        else
            consider(clip.id, {}, clip.end, std::abs(fromEnd));
    }
    return best;
}

double LayerTimeline::snap(double time, const juce::StringArray& ignoring, bool allowed)
{
    snappedTo = -1.0;
    if (!allowed || snapshot == nullptr) return time;
    double best = time;
    float bestDistance = 7.0f;
    const auto consider = [&](double candidate)
    {
        const float distance = std::abs((float)((candidate - time) * pixelsPerSecond));
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = candidate;
            snappedTo = candidate;
        }
    };
    consider(0.0);
    consider(playhead);
    if (snapTargetsTaken)
        for (const double target : snapTargets) consider(target);
    else
    {
        for (const auto& layer : snapshot->layers)
            for (const auto& clip : layer.clips)
                if (!ignoring.contains(clip.id))
                {
                    consider(clip.start);
                    consider(clip.end);
                }
        for (const auto& drop : snapshot->drops) consider(drop.time);
    }
    if (snappedTo >= 0.0) return best;

    // The magnet: the nearest beat.
    double offset = 0.0, beatLength = 0.0;
    if (!beatSnapOn() || !beats(offset, beatLength)) return time;
    const double step = gridStep(beatLength, 6.0);
    if (step <= 0.0) return time;
    double beat = offset + std::round((time - offset) / step) * step;
    if (beat < 0.0) beat += step * std::ceil(-beat / step - 1.0e-9);
    snappedTo = beat;
    return beat;
}

void LayerTimeline::takeSnapTargets(const juce::StringArray& dragged, int draggedDrop, bool projectEndMoves)
{
    snapTargets.clear();
    snapTargetsTaken = true;
    if (snapshot != nullptr)
    {
        // Where a clip would end were the clip after it not there: its set
        // end, or its file's end (a lyric or a looping clip: none).
        const auto ownEnd = [this](const LayerView& layer, const ClipView& clip)
        {
            if (clip.endSet) return (double)context.project.findClip(clip.id).getProperty(TimingIds::end, -1.0);
            if ((layer.kind != LayerKind::video && layer.kind != LayerKind::audio) || clip.loop) return -1.0;
            const auto* media = snapshot->mediaOf(clip);
            const double duration = media != nullptr ? media->info.duration : 0.0;
            const double last = clip.out >= 0.0 ? juce::jmin(clip.out, duration) : duration;
            const double natural = juce::jmax(0.0, last - clip.in) / juce::jmax(0.01, clip.speed);
            return clip.start + (natural > 1.0e-3 ? natural : 1.0);
        };
        // The project's end, which lyrics and looping clips run to, is the
        // song's (being dragged) or may be a dragged clip's.
        bool endMoves = projectEndMoves;
        for (const auto& layer : snapshot->layers)
            for (const auto& clip : layer.clips)
                if (dragged.contains(clip.id)
                    && (std::abs(clip.end - snapshot->duration) < 1.0e-6 || std::abs(clip.start + 1.0 - snapshot->duration) < 1.0e-6))
                    endMoves = true;
        for (const auto& layer : snapshot->layers)
            for (size_t i = 0; i < layer.clips.size(); ++i)
            {
                const auto& clip = layer.clips[i];
                if (dragged.contains(clip.id)) continue;
                snapTargets.push_back(clip.start);
                const bool last = i + 1 == layer.clips.size();
                if (!last && dragged.contains(layer.clips[i + 1].id) && std::abs(clip.end - layer.clips[i + 1].start) < 1.0e-6)
                {
                    // It ends where a dragged clip starts only because that one
                    // is there: the edge it has of its own instead, if any.
                    if (const double end = ownEnd(layer, clip); end > clip.start + 1.0e-6) snapTargets.push_back(end);
                    continue;
                }
                if (last && endMoves && (TimingNames::runsOn(layer.kind) || clip.loop) && std::abs(clip.end - snapshot->duration) < 1.0e-6)
                    continue;
                snapTargets.push_back(clip.end);
            }
    }
    const auto drops = context.project.getDrops();
    for (size_t i = 0; i < drops.size(); ++i)
        if ((int)i != draggedDrop) snapTargets.push_back(drops[i].time);
}

double LayerTimeline::snapPlayhead(double time, bool allowed)
{
    snappedTo = -1.0;
    time = juce::jmax(0.0, time);
    // (Its magnet off, at the top: where it is put.)
    if (!(bool)context.project.getSetting("playheadSnap", true)) allowed = false;
    if (!allowed || snapshot == nullptr || pixelsPerSecond <= 0.0) return time;
    double best = time;
    float bestDistance = 8.0f;
    const auto consider = [&](double candidate)
    {
        const float distance = std::abs((float)((candidate - time) * pixelsPerSecond));
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = candidate;
            snappedTo = candidate;
        }
    };
    consider(0.0);
    for (const auto& layer : snapshot->layers)
        for (const auto& clip : layer.clips)
        {
            consider(clip.start);
            consider(clip.end);
            // A selected clip's keyframes (to land on one, to change or remove it).
            if (context.isSelected(clip.id))
                for (const auto& track : clip.keys)
                    for (const auto& key : track.keys)
                        if (clip.start + key.time <= clip.end + 1.0e-6) consider(clip.start + key.time);
        }
    return best;
}

bool LayerTimeline::beats(double& offset, double& beatLength) const
{
    auto* app = context.host();
    if (app == nullptr || app->getTempo() <= 0.0) return false;
    beatLength = 60.0 / app->getTempo();
    offset = app->getBeatOffset();
    return true;
}

bool LayerTimeline::beatSnapOn() const
{
    return (bool)context.project.getSetting("beatSnap", true);
}

BeatGrid LayerTimeline::beatGrid() const
{
    BeatGrid grid;
    if (auto* app = context.host(); app != nullptr && app->getTempo() > 0.0)
    {
        grid.bpm = app->getTempo();
        grid.offset = app->getBeatOffset();
    }
    return grid;
}

double LayerTimeline::gridStep(double beatLength, double minimumPixels) const
{
    if (beatLength <= 0.0) return 0.0;
    BeatGrid grid;
    grid.bpm = 60.0 / beatLength;
    return grid.stepFor(pixelsPerSecond, minimumPixels);
}

void LayerTimeline::paintBeatGrid(juce::Graphics& g, juce::Rectangle<int> area, float alpha)
{
    beatGrid().paint(g, area, xToTime((float)area.getX()), xToTime((float)area.getRight()), pixelsPerSecond,
                     [this](double t) { return timeToX(t); }, LyricTheme::text, alpha);
}

juce::Point<int> LayerTimeline::pointFor(const juce::String& layerId, double seconds) const
{
    for (const auto& lane : lanes)
        if (lane.layerId == layerId) return { juce::roundToInt(timeToX(seconds)), laneBounds(lane).getCentreY() };
    return {};
}

// --- Scrolling and zoom ------------------------------------------------------------------------------------

void LayerTimeline::setViewStart(double seconds)
{
    const double visible = (double)lanesArea().getWidth() / pixelsPerSecond;
    const double clamped = juce::jlimit(0.0, juce::jmax(0.0, totalLength() - visible), seconds);
    if (std::abs(clamped - viewStart) < 1.0e-9) return;
    viewStart = clamped;
    updateScrollBars();
    repaint();
}

void LayerTimeline::zoomToFit()
{
    const int width = lanesArea().getWidth();
    if (width <= 0) return;
    pixelsPerSecond = juce::jlimit(minimumPixelsPerSecond, maximumPixelsPerSecond, (double)width / totalLength());
    viewStart = 0.0;
    fitted = true;
    updateScrollBars();
    repaint();
}

void LayerTimeline::zoomBy(double factor)
{
    const auto area = lanesArea();
    // Around the playhead when it is in view, else the middle.
    float anchor = timeToX(playhead);
    if (anchor < (float)area.getX() || anchor > (float)area.getRight()) anchor = (float)area.getCentreX();
    zoomAround(factor, anchor);
}

void LayerTimeline::zoomAround(double factor, float anchor)
{
    const auto area = lanesArea();
    anchor = juce::jlimit((float)area.getX(), (float)area.getRight(), anchor);
    const double anchorTime = xToTime(anchor);
    const double fitScale = (double)juce::jmax(1, area.getWidth()) / totalLength();
    pixelsPerSecond = juce::jlimit(juce::jmax(minimumPixelsPerSecond, fitScale), maximumPixelsPerSecond, pixelsPerSecond * factor);
    viewStart = anchorTime - (double)(anchor - (float)area.getX()) / pixelsPerSecond;
    const double visible = (double)area.getWidth() / pixelsPerSecond;
    viewStart = juce::jlimit(0.0, juce::jmax(0.0, totalLength() - visible), viewStart);
    updateScrollBars();
    repaint();
}

void LayerTimeline::updateScrollBars()
{
    const auto area = lanesArea();
    const double visible = (double)juce::jmax(1, area.getWidth()) / pixelsPerSecond;
    horizontal.setRangeLimits(0.0, juce::jmax(totalLength(), visible), juce::dontSendNotification);
    horizontal.setCurrentRange(viewStart, visible, juce::dontSendNotification);
    vertical.setRangeLimits(0.0, (double)juce::jmax(lanesHeight, area.getHeight()), juce::dontSendNotification);
    vertical.setCurrentRange((double)scrollY, (double)area.getHeight(), juce::dontSendNotification);
}

void LayerTimeline::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &horizontal)
    {
        viewStart = juce::jmax(0.0, newRangeStart);
        repaint();
    }
    else
    {
        scrollY = juce::jlimit(0, juce::jmax(0, lanesHeight - lanesArea().getHeight()), juce::roundToInt(newRangeStart));
        repaint();
    }
}

void LayerTimeline::scrollToKeepPlayheadVisible()
{
    const auto area = lanesArea();
    const float x = timeToX(playhead);
    const double visible = (double)area.getWidth() / pixelsPerSecond;
    if (x > (float)area.getRight() - 24.0f || x < (float)area.getX()) setViewStart(playhead - visible * 0.08);
}

void LayerTimeline::setPlayhead(double seconds, bool isPlaying)
{
    // The song: its waveform fills in as it loads (drawn again each time it
    // gains detail), a new song fits the view, a new tempo moves the beats.
    if (auto* app = context.host())
    {
        const int version = app->getAudioVersion();
        const double length = app->getAudioLength();
        const double tempo = app->getTempo(), offset = app->getBeatOffset();
        const bool magnet = beatSnapOn();
        if (std::abs(length - lastAudioLength) > 1.0e-9)
        {
            const bool newSong = length > 0.0;
            lastAudioLength = length;
            if (newSong && lanesArea().getWidth() > 40) zoomToFit();
            else updateScrollBars();
            repaint();
        }
        else if (version != lastAudioVersion || tempo != lastTempo || offset != lastBeatOffset || magnet != lastBeatSnap)
            repaint();
        lastAudioVersion = version;
        lastTempo = tempo;
        lastBeatOffset = offset;
        lastBeatSnap = magnet;
    }
    const bool armedBreathing = timingArmed;
    if (seconds == playhead && isPlaying == playing && !armedBreathing) return;
    const float oldX = timeToX(playhead);
    playhead = seconds;
    playing = isPlaying;
    if (playing && drag == Drag::none) scrollToKeepPlayheadVisible();
    const float newX = timeToX(playhead);
    const auto body = bodyArea();
    for (const float x : { oldX, newX })
        repaint(juce::Rectangle<int>((int)x - 6, body.getY(), 12, body.getHeight()));
    if (armedBreathing)
    {
        auto bounds = getLocalBounds();
        repaint(bounds.removeFromTop(5));
        repaint(bounds.removeFromBottom(5));
        repaint(bounds.removeFromLeft(5));
        repaint(bounds.removeFromRight(5));
    }
}

void LayerTimeline::setTimingArmed(bool armed)
{
    if (armed == timingArmed) return;
    timingArmed = armed;
    armedSince = juce::Time::getMillisecondCounterHiRes();
    repaint();
}

// --- Layout -----------------------------------------------------------------------------------------------

void LayerTimeline::resized()
{
    auto header = getLocalBounds().removeFromTop(headerHeight).reduced(8, 6);
    header.removeFromLeft(96); // The title.
    zoomInButton.setBounds(header.removeFromRight(30));
    header.removeFromRight(2);
    fitButton.setBounds(header.removeFromRight(58));
    header.removeFromRight(2);
    zoomOutButton.setBounds(header.removeFromRight(30));

    auto body = bodyArea();
    horizontal.setBounds(body.removeFromBottom(scrollbarSize).withTrimmedLeft(nameWidth).withTrimmedRight(scrollbarSize));
    const auto lanes = lanesArea();
    vertical.setBounds(lanes.getRight(), lanes.getY(), scrollbarSize, lanes.getHeight());
    layOutLanes();
    if (!fitted && lanes.getWidth() > 40) zoomToFit();
    updateScrollBars();
    if (renameEditor != nullptr) finishRename(true);
}

// --- Painting ---------------------------------------------------------------------------------------------

void LayerTimeline::drawOverPlayhead(juce::Graphics& g, std::function<void(juce::Graphics&)> draw)
{
    overPlayhead.push_back({ g.getClipBounds(), std::move(draw) });
}

void LayerTimeline::paint(juce::Graphics& g)
{
    overPlayhead.clear();
    g.fillAll(LyricTheme::panel);
    const auto header = getLocalBounds().removeFromTop(headerHeight);
    TimingUI::drawPanelTitle(g, header.withWidth(110), "Timeline");
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(0, headerHeight - 1, getWidth(), 1);

    paintRuler(g);
    {
        const auto lanesBlock = lanesArea().withLeft(0).withRight(getWidth());
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(lanesBlock);
        g.setColour(LyricTheme::canvas);
        g.fillRect(lanesArea());
        {
            juce::Graphics::ScopedSaveState grid(g);
            g.reduceClipRegion(lanesArea());
            paintBeatGrid(g, lanesArea(), 1.0f);
        }
        for (const auto& lane : lanes) paintLane(g, lane);
        paintNames(g);
        if (lanes.empty())
        {
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::body());
            g.drawText("No layers: add a video layer or a text layer above", lanesArea(), juce::Justification::centred, true);
        }
    }
    paintSong(g);

    // The playhead, through the ruler, the layers and the song.
    const auto ruler = rulerArea();
    const float x = timeToX(playhead);
    if (x >= (float)ruler.getX() - 1.0f && x <= (float)ruler.getRight() + 1.0f)
    {
        const float bottom = (float)songArea().getBottom();
        g.setColour(LyricTheme::record);
        g.fillRect(x - 0.75f, (float)ruler.getY(), 1.5f, bottom - (float)ruler.getY());
        juce::Path head;
        head.addTriangle(x - 5.0f, (float)ruler.getY(), x + 5.0f, (float)ruler.getY(), x, (float)ruler.getY() + 7.0f);
        g.fillPath(head);
    }
    // The volume tags, over it.
    for (const auto& tag : overPlayhead)
    {
        const juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(tag.clip);
        tag.draw(g);
    }
    overPlayhead.clear();
}

void LayerTimeline::paintRuler(juce::Graphics& g)
{
    const auto area = rulerArea();
    g.setColour(LyricTheme::panel);
    g.fillRect(area);
    // The names' corner.
    auto corner = juce::Rectangle<int>(0, area.getY(), nameWidth, area.getHeight()).reduced(12, 0);
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::Type::overline());
    g.drawText("LAYERS", corner, juce::Justification::centredLeft, false);
    g.setFont(LyricTheme::Type::caption());
    g.drawText(TimingUI::clock(playhead), corner, juce::Justification::centredRight, false);

    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(area);
    const double step = rulerStep(pixelsPerSecond);
    const double end = xToTime((float)area.getRight());
    g.setFont(LyricTheme::Type::caption().withHeight(10.0f));
    for (double t = std::floor(viewStart / step) * step; t <= end + step; t += step)
    {
        if (t < 0.0) continue;
        const float x = timeToX(t);
        g.setColour(LyricTheme::border);
        g.fillRect(x, (float)area.getY() + 3.0f, 1.0f, 11.0f);
        g.setColour(LyricTheme::subtle);
        g.drawText(TimingUI::clock(t, step < 1.0), juce::Rectangle<float>(x + 3.0f, (float)area.getY() + 2.0f, 60.0f, 14.0f),
                   juce::Justification::centredLeft, false);
    }
    // Bars: their numbers along the bottom (bar 1 at the downbeat found),
    // with a tick at each beat between; without a tempo, ticks between the
    // seconds' marks.
    double offset = 0.0, beatLength = 0.0;
    if (beats(offset, beatLength))
    {
        const double barLength = beatLength * 4.0;
        double every = barLength;
        while (every * pixelsPerSecond < 26.0 && every < 7200.0) every *= 2.0;
        const double from = juce::jmax(0.0, viewStart);
        g.setColour(LyricTheme::border);
        if (const double tick = gridStep(beatLength, 5.0); tick > 0.0 && tick < every)
            for (double t = offset + std::ceil((from - offset) / tick - 1.0e-9) * tick; t <= end; t += tick)
                g.fillRect(timeToX(t), (float)area.getBottom() - 4.0f, 1.0f, 4.0f);
        g.setFont(LyricTheme::Type::caption().withHeight(9.5f));
        for (double t = offset + std::ceil((from - offset) / every - 1.0e-9) * every; t <= end; t += every)
        {
            const int bar = juce::roundToInt((t - offset) / barLength) + 1;
            const float x = timeToX(t);
            g.setColour(LyricTheme::audio.withAlpha(0.8f));
            g.fillRect(x, (float)area.getBottom() - 9.0f, 1.0f, 9.0f);
            g.setColour(LyricTheme::audio.withAlpha(0.75f));
            g.drawText(juce::String(bar <= 0 ? bar - 1 : bar), juce::Rectangle<float>(x + 3.0f, (float)area.getBottom() - 11.0f, 34.0f, 10.0f),
                       juce::Justification::centredLeft, false);
        }
    }
    else
    {
        g.setColour(LyricTheme::border);
        for (double t = std::floor(viewStart / step) * step; t <= end + step; t += step)
            for (int k = 1; k < 4; ++k)
                g.fillRect(timeToX(t + step * k / 4.0), (float)area.getBottom() - 4.0f, 1.0f, 4.0f);
    }
    // Drops.
    if (snapshot != nullptr)
        for (const auto& drop : snapshot->drops)
        {
            const float x = timeToX(drop.time);
            juce::Path diamond;
            const float y = (float)area.getBottom() - 9.0f;
            diamond.addQuadrilateral(x, y - 5.0f, x + 5.0f, y, x, y + 5.0f, x - 5.0f, y);
            g.setColour(dropColour(drop.kind));
            g.fillPath(diamond);
        }
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(area.getX(), area.getBottom() - 1, area.getWidth(), 1);
}

void LayerTimeline::paintNames(juce::Graphics& g)
{
    const auto area = namesArea();
    g.setColour(LyricTheme::panel);
    g.fillRect(area);
    const auto scriptLayers = juce::StringArray { context.getMediaLayer(), context.getLyricLayer() };
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        const auto& lane = lanes[i];
        const juce::Rectangle<int> row(0, area.getY() + lane.top - scrollY, nameWidth, lane.height);
        if (row.getBottom() < area.getY() || row.getY() > area.getBottom()) continue;
        const bool dragged = drag == Drag::layer && dragLayer == lane.layerId && dragMoved;
        g.setColour(dragged ? LyricTheme::elevated : LyricTheme::panel);
        g.fillRect(row);
        if (scriptLayers.contains(lane.layerId))
        {
            // The layer a script shows.
            g.setColour(LyricTheme::accent);
            g.fillRoundedRectangle(2.0f, (float)row.getY() + 8.0f, 3.0f, (float)row.getHeight() - 16.0f, 1.5f);
        }
        auto content = row.reduced(10, 0);
        const auto kindColour = TimingUI::kindColour(lane.kind).withAlpha(lane.visible ? 1.0f : 0.4f);
        TimingUI::drawKindMark(g, lane.kind, content.removeFromLeft(18).toFloat().withSizeKeepingCentre(16.0f, 16.0f), kindColour);
        content.removeFromLeft(6);
        const auto eye = content.removeFromRight(20).toFloat().withSizeKeepingCentre(18.0f, 18.0f);
        drawEye(g, eye, lane.visible, lane.visible ? LyricTheme::muted : LyricTheme::subtle);
        // Solo: only soloed tracks of its sort play (pictures, or sound).
        content.removeFromRight(4);
        drawSolo(g, content.removeFromRight(18).toFloat().withSizeKeepingCentre(16.0f, 15.0f), lane.solo);
        // Locked: the move tool passes over its clips (pictures' tracks only).
        content.removeFromRight(4);
        const auto lockArea = content.removeFromRight(18);
        if (lane.kind != LayerKind::audio) drawLock(g, lockArea.toFloat().withSizeKeepingCentre(16.0f, 16.0f), lane.locked);
        auto text = content.reduced(0, 6);
        g.setColour(lane.visible ? LyricTheme::text : LyricTheme::subtle);
        g.setFont(LyricTheme::ui(12.0f, true));
        g.drawText(lane.name, text.removeFromTop(text.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);
        juce::String detail = lane.kind == LayerKind::video ? "Video" : lane.kind == LayerKind::text ? "Text"
                            : lane.kind == LayerKind::visualizer ? "Visualizer" : "Audio";
        if (lane.opacity < 0.995f) detail << "  /  " << juce::roundToInt(lane.opacity * 100.0f) << "%";
        if (!lane.visible) detail << (lane.kind == LayerKind::audio ? "  /  muted" : "  /  hidden");
        if (lane.locked && lane.kind != LayerKind::audio) detail << "  /  locked";
        const bool pasteHere = context.getPasteLayer() == lane.layerId;
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
        g.drawText(detail, text, juce::Justification::topLeft, true);
        if (pasteHere)
        {
            // The paste target: outlined.
            g.setColour(LyricTheme::accent.withAlpha(0.7f));
            g.drawRoundedRectangle(row.toFloat().reduced(1.5f, 2.5f), 5.0f, 1.2f);
        }
        g.setColour(LyricTheme::borderSoft);
        g.fillRect(0, row.getBottom(), nameWidth, 1);
    }
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(area.getRight() - 1, area.getY(), 1, area.getHeight());
    // A layer being dragged: where it would go.
    if (drag == Drag::layer && dragMoved && layerTarget >= 0)
    {
        const int y = area.getY() - scrollY + (layerTarget < (int)lanes.size() ? lanes[(size_t)layerTarget].top : lanesHeight);
        g.setColour(LyricTheme::accent);
        g.fillRect(0, y - 1, getWidth() - scrollbarSize, 3);
    }
}

void LayerTimeline::paintLane(juce::Graphics& g, const Lane& lane)
{
    const auto area = laneBounds(lane);
    const auto visibleArea = lanesArea();
    if (area.getBottom() < visibleArea.getY() || area.getY() > visibleArea.getBottom()) return;
    const bool scriptLayer = lane.layerId == context.getMediaLayer() || lane.layerId == context.getLyricLayer();
    g.setColour(scriptLayer ? LyricTheme::accent.withAlpha(0.035f) : juce::Colours::transparentBlack);
    g.fillRect(area);
    // A dropped clip or transition: where it goes.
    if (dropLayer == lane.layerId && dropTime >= 0.0)
    {
        g.setColour(LyricTheme::accent.withAlpha(0.10f));
        g.fillRect(area);
    }
    const auto* view = layerView(lane.layerId);
    if (view != nullptr)
    {
        // A hidden layer's clips, faded.
        if (!lane.visible) g.beginTransparencyLayer(0.45f);
        for (const auto& clip : view->clips)
        {
            const auto bounds = clipBounds(lane, clip);
            if (bounds.getRight() < (float)visibleArea.getX() || bounds.getX() > (float)visibleArea.getRight()) continue;
            paintClip(g, lane, *view, clip);
        }
        paintTransitions(g, lane);
        if (!lane.visible) g.endTransparencyLayer();
        if (view->clips.empty())
        {
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption());
            g.drawText(lane.kind == LayerKind::video ? "Time this layer's clips (media script), or drop video files here"
                       : lane.kind == LayerKind::text ? "Time this layer's lines (lyric script)"
                       : lane.kind == LayerKind::visualizer ? "Right-click > Add a visualizer clip at the playhead"
                                                      : "Video clips' sound: right-click a video clip > Use its audio",
                       area.reduced(12, 0), juce::Justification::centredLeft, true);
        }
    }
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(area.getX(), area.getBottom(), area.getWidth(), 1);
}

void LayerTimeline::paintClip(juce::Graphics& g, const Lane& lane, const LayerView& layer, const ClipView& clip)
{
    auto bounds = clipBounds(lane, clip);
    const bool isSelected = context.isSelected(clip.id);
    const bool hovered = clip.id == hoverClip;
    const auto kindColour = TimingUI::kindColour(lane.kind);
    juce::Path shape;
    shape.addRoundedRectangle(bounds, 4.0f);

    if (lane.kind == LayerKind::visualizer)
    {
        // Its colour, with a spectrum's bars along its bottom.
        g.setColour(kindColour.withAlpha(isSelected ? 0.28f : 0.14f));
        g.fillPath(shape);
        const auto bars = bounds.reduced(3.0f, 3.0f).withTrimmedTop(15.0f);
        if (bars.getHeight() >= 6.0f)
        {
            juce::Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(bars.toNearestInt());
            g.setColour(kindColour.withAlpha(0.35f));
            const auto visibleArea = lanesArea().toFloat();
            const float from = juce::jmax(bars.getX(), visibleArea.getX()), to = juce::jmin(bars.getRight(), visibleArea.getRight());
            // (Fixed to the timeline, so they stay put as it scrolls.)
            for (float x = std::floor((from - bars.getX()) / 6.0f) * 6.0f + bars.getX(); x < to; x += 6.0f)
            {
                const float h = bars.getHeight() * (0.3f + 0.6f * std::abs(std::sin(xToTime(x) * 2.7 + std::sin(xToTime(x) * 0.9))));
                g.fillRect(x, bars.getBottom() - h, 3.0f, h);
            }
        }
        g.setColour(kindColour.withAlpha(0.9f));
        g.fillRect(bounds.withWidth(juce::jmin(3.0f, bounds.getWidth())));
    }
    else if (lane.kind == LayerKind::text)
    {
        const auto colour = clip.section.isNotEmpty() ? LyricTheme::sectionColour(clip.section) : kindColour;
        g.setColour(colour.withAlpha(isSelected ? 0.30f : 0.16f));
        g.fillPath(shape);
        g.setColour(colour.withAlpha(0.8f));
        g.fillRect(bounds.withWidth(juce::jmin(3.0f, bounds.getWidth())));
    }
    else if (lane.kind == LayerKind::audio)
    {
        // Its own colour (the song's is blue), with its waveform.
        g.setColour(kindColour.withAlpha(isSelected ? 0.28f : 0.15f));
        g.fillPath(shape);
        const auto* media = snapshot->mediaOf(clip);
        auto* app = context.host();
        auto* waveform = media != nullptr && app != nullptr ? app->getClipWaveform(media->file) : nullptr;
        const auto wave = bounds.reduced(2.0f, 3.0f).withTrimmedTop(13.0f);
        if (waveform != nullptr && waveform->getTotalLength() > 0.0 && wave.getHeight() >= 6.0f)
        {
            juce::Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(wave.toNearestInt());
            g.setColour(kindColour.withAlpha(0.85f));
            const auto visibleArea = lanesArea().toFloat();
            const float from = juce::jmax(wave.getX(), visibleArea.getX()), to = juce::jmin(wave.getRight(), visibleArea.getRight());
            if (!clip.loop && std::abs(clip.speed - 1.0) < 1.0e-6)
            {
                // The file's stretch it plays, drawn under the part in view.
                const double a = clip.in + (xToTime(from) - clip.start), b = clip.in + (xToTime(to) - clip.start);
                waveform->drawChannels(g, juce::Rectangle<float>(from, wave.getY(), to - from, wave.getHeight()).toNearestInt(), a, b,
                                       juce::jlimit(0.2f, 2.0f, clip.gain));
            }
            else
                // Sped up, slowed or looping: a few pixels at a time.
                for (float x = from; x < to; x += 3.0f)
                {
                    const double a = clip.sourceTimeAt(xToTime(x), waveform->getTotalLength());
                    const double b = juce::jmax(a + 1.0e-3, clip.sourceTimeAt(xToTime(x + 3.0f), waveform->getTotalLength()));
                    waveform->drawChannels(g, juce::Rectangle<float>(x, wave.getY(), 3.0f, wave.getHeight()).toNearestInt(), a, b,
                                           juce::jlimit(0.2f, 2.0f, clip.gain));
                }
        }
        else if (media != nullptr && app != nullptr && wave.getHeight() >= 6.0f)
        {
            const auto problem = app->getClipSoundProblem(media->file);
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption().withHeight(10.0f));
            g.drawText(problem.isNotEmpty() ? problem : juce::String("Extracting its sound..."), wave.reduced(4.0f, 0.0f),
                       juce::Justification::centredLeft, true);
        }
        g.setColour(kindColour.withAlpha(0.9f));
        g.fillRect(bounds.withWidth(juce::jmin(3.0f, bounds.getWidth())));
        // Its volume line (drag it up or down), with the volume while it is hovered or dragged.
        if (wave.getHeight() >= 6.0f)
        {
            const bool active = hoverVolume == clip.id || (drag == Drag::volume && volumeClip == clip.id);
            const float y = volumeLineY(wave, clip.gain);
            g.setColour(juce::Colours::white.withAlpha(active ? 0.95f : 0.55f));
            g.fillRect(bounds.getX() + 2.0f, y - (active ? 1.0f : 0.5f), bounds.getWidth() - 4.0f, active ? 2.0f : 1.0f);
            if (active)
            {
                const auto text = juce::String(juce::roundToInt(clip.gain * 100.0f)) + "%";
                const auto tag = juce::Rectangle<float>(bounds.getRight() - 42.0f, juce::jlimit(wave.getY(), wave.getBottom() - 13.0f, y - 14.0f), 38.0f, 13.0f);
                drawOverPlayhead(g, [text, tag](juce::Graphics& over)
                {
                    over.setColour(juce::Colours::black.withAlpha(0.6f));
                    over.fillRoundedRectangle(tag, 3.0f);
                    over.setColour(LyricTheme::text);
                    over.setFont(LyricTheme::Type::caption().withHeight(10.0f));
                    over.drawText(text, tag, juce::Justification::centred, false);
                });
            }
        }
    }
    else
    {
        g.setColour(LyricTheme::raised);
        g.fillPath(shape);
        // A strip of stills along it.
        if (const auto* media = snapshot->mediaOf(clip))
        {
            const auto strip = bounds.reduced(2.0f).withTrimmedTop(15.0f);
            const float tileHeight = strip.getHeight();
            const float tileWidth = juce::jmax(12.0f, tileHeight * 16.0f / 9.0f);
            if (tileHeight >= 10.0f)
            {
                juce::Graphics::ScopedSaveState save(g);
                juce::Path clipShape;
                clipShape.addRoundedRectangle(strip, 3.0f);
                g.reduceClipRegion(clipShape);
                const auto visibleArea = lanesArea().toFloat();
                const float from = juce::jmax(strip.getX(), visibleArea.getX() - tileWidth);
                const float to = juce::jmin(strip.getRight(), visibleArea.getRight());
                float x = strip.getX() + std::floor((from - strip.getX()) / tileWidth) * tileWidth;
                const int pictureHeight = juce::jlimit(24, 120, juce::roundToInt(tileHeight * 2.0f));
                for (; x < to; x += tileWidth)
                {
                    const double at = juce::jlimit(clip.start, clip.end, xToTime(x + tileWidth * 0.5f));
                    // To a tenth of a second: nearby tiles share their stills as the view scrolls.
                    const double source = std::round(clip.sourceTimeAt(at, media->info.duration) * 10.0) / 10.0;
                    const auto still = context.media.thumbnail(media->file, source, pictureHeight);
                    if (still.isValid())
                        g.drawImage(still, juce::Rectangle<float>(x, strip.getY(), tileWidth, tileHeight),
                                    juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
                }
                if (clip.cutout)
                {
                    // A cut-out: dimmed, as only its subject shows.
                    g.setColour(juce::Colours::black.withAlpha(0.35f));
                    g.fillRect(strip);
                }
            }
        }
    }
    // Its name on top.
    auto label = bounds.reduced(6.0f, 1.0f).removeFromTop(14.0f);
    if (lane.kind == LayerKind::text) label = bounds.reduced(7.0f, 3.0f);
    juce::String title;
    if (const auto tree = context.project.findClip(clip.id); tree.isValid()) title = context.clipName(tree);
    if ((lane.kind == LayerKind::audio || clip.cutout) && clip.linked) title << "  (linked)";
    if (lane.kind != LayerKind::text)
    {
        const float textWidth = juce::jmin(label.getWidth(), (float)juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), title) + 10.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(label.withWidth(textWidth).translated(-3.0f, 1.0f), 3.0f);
    }
    g.setColour(LyricTheme::text);
    g.setFont(lane.kind == LayerKind::text ? LyricTheme::ui(11.5f) : LyricTheme::Type::caption());
    if (lane.kind == LayerKind::text) g.drawFittedText(title, label.toNearestInt(), juce::Justification::centredLeft, 2, 0.85f);
    else g.drawText(title, label, juce::Justification::centredLeft, true);

    // Cut-outs: the frames painted, as ticks along the bottom, and how far
    // tracking has gone, as a line under them while it runs.
    if (clip.cutout)
    {
        std::vector<double> painted;
        if (clip.roto != nullptr)
            for (const auto& key : clip.roto->keys) painted.push_back(key.time);
        else
            for (const auto& key : clip.mask.keys) painted.push_back(key.time);
        if (clip.roto != nullptr)
            if (const float done = tracker->progress(*clip.roto); done < 0.999f)
            {
                const auto bar = juce::Rectangle<float>(bounds.getX() + 2.0f, bounds.getBottom() - 3.0f, bounds.getWidth() - 4.0f, 2.0f);
                g.setColour(juce::Colours::black.withAlpha(0.5f));
                g.fillRect(bar);
                g.setColour(LyricTheme::accent);
                g.fillRect(bar.withWidth(bar.getWidth() * done));
            }
        g.setColour(LyricTheme::success);
        for (const auto keyTime : painted)
        {
            const struct { double time; } key { keyTime };
            const double at = clip.start + (key.time - clip.in) / juce::jmax(0.01, clip.speed);
            if (at < clip.start - 1.0e-6 || at > clip.end + 1.0e-6) continue;
            const float x = timeToX(at);
            juce::Path tick;
            tick.addQuadrilateral(x, bounds.getBottom() - 9.0f, x + 4.0f, bounds.getBottom() - 5.0f, x, bounds.getBottom() - 1.0f,
                                  x - 4.0f, bounds.getBottom() - 5.0f);
            g.fillPath(tick);
        }
    }

    // Fades: the faded corner shaded under a line from the clip's bottom
    // corner to where the fade ends, and the handles at the top.
    for (const int side : { -1, 1 })
    {
        const double length = side < 0 ? clip.fadeIn : clip.fadeOut;
        const auto handle = fadeHandle(bounds, clip, side);
        const bool dragging = drag == Drag::fade && fadeClip == clip.id && fadeSide == side;
        if (length > 1.0e-4)
        {
            const float corner = side < 0 ? bounds.getX() : bounds.getRight();
            const float reach = handle.getCentreX();
            juce::Path faded;
            faded.startNewSubPath(corner, bounds.getY());
            faded.lineTo(reach, bounds.getY());
            faded.quadraticTo(corner + (reach - corner) * 0.15f, bounds.getY() + bounds.getHeight() * 0.25f, corner, bounds.getBottom());
            faded.closeSubPath();
            g.setColour(juce::Colours::black.withAlpha(0.42f));
            g.fillPath(faded);
            juce::Path edgeLine;
            edgeLine.startNewSubPath(reach, bounds.getY());
            edgeLine.quadraticTo(corner + (reach - corner) * 0.15f, bounds.getY() + bounds.getHeight() * 0.25f, corner, bounds.getBottom());
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.strokePath(edgeLine, juce::PathStrokeType(1.2f));
        }
        if (hovered || dragging || length > 1.0e-4)
        {
            g.setColour(juce::Colours::black.withAlpha(0.6f));
            g.fillRect(handle.expanded(1.0f));
            g.setColour(dragging ? LyricTheme::accent : juce::Colours::white.withAlpha(0.95f));
            g.fillRect(handle);
        }
        if (dragging)
        {
            const auto text = TimingUI::length(length);
            const auto tag = juce::Rectangle<float>(48.0f, 13.0f)
                                 .withPosition(side < 0 ? handle.getRight() + 3.0f : handle.getX() - 51.0f, bounds.getY() + 2.0f);
            drawOverPlayhead(g, [text, tag](juce::Graphics& over)
            {
                over.setColour(juce::Colours::black.withAlpha(0.65f));
                over.fillRoundedRectangle(tag, 3.0f);
                over.setColour(LyricTheme::text);
                over.setFont(LyricTheme::Type::caption().withHeight(10.0f));
                over.drawText(text, tag, juce::Justification::centred, false);
            });
        }
    }

    // Keyframes: diamonds near the top (purple; yellow while selected).
    for (const auto& mark : keyMarks(lane, clip))
    {
        juce::Path diamond;
        const float r = 4.5f;
        diamond.addQuadrilateral(mark.at.x, mark.at.y - r, mark.at.x + r, mark.at.y, mark.at.x, mark.at.y + r, mark.at.x - r, mark.at.y);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.strokePath(diamond, juce::PathStrokeType(2.4f));
        g.setColour(isSelectedKey(mark) ? juce::Colour(0xffffd23f) : juce::Colour(0xffa98bff));
        g.fillPath(diamond);
    }

    // A hand-set end: a bracket.
    if (clip.endSet)
    {
        g.setColour(LyricTheme::muted);
        g.fillRect(bounds.getRight() - 3.0f, bounds.getY() + 3.0f, 2.0f, bounds.getHeight() - 6.0f);
    }
    g.setColour(isSelected ? LyricTheme::accent : hovered ? LyricTheme::borderStrong : LyricTheme::border);
    if (clip.cutout && !isSelected)
    {
        // A cut-out: a dashed outline.
        const float dashes[] { 4.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, shape, dashes, 2);
        g.setColour(TimingUI::kindColour(LayerKind::subject).withAlpha(0.8f));
        g.fillPath(dashed);
    }
    else
        g.strokePath(shape, juce::PathStrokeType(isSelected ? 2.0f : 1.0f));
    // The edge under the pointer: a handle.
    if (hovered && hoverEdge != 0 && drag == Drag::none)
    {
        const float x = hoverEdge < 0 ? bounds.getX() + 1.0f : bounds.getRight() - 4.0f;
        g.setColour(LyricTheme::text);
        g.fillRoundedRectangle(x, bounds.getCentreY() - 9.0f, 3.0f, 18.0f, 1.5f);
    }
    juce::ignoreUnused(layer);
}

void LayerTimeline::paintTransitions(juce::Graphics& g, const Lane& lane)
{
    if (snapshot == nullptr) return;
    const auto area = laneBounds(lane).toFloat();
    for (const auto& transition : snapshot->transitions)
    {
        if (transition.layer != lane.layerId) continue;
        const float x1 = timeToX(transition.begin), x2 = timeToX(transition.finish);
        const bool isSelected = transition.id == context.getSelectedTransition();
        const bool hovered = transition.id == hoverTransition;
        const auto band = juce::Rectangle<float>(x1, area.getY() + 3.0f, juce::jmax(2.0f, x2 - x1), area.getHeight() - 6.0f);
        g.setColour(LyricTheme::accent.withAlpha(isSelected ? 0.34f : hovered ? 0.26f : 0.18f));
        g.fillRoundedRectangle(band, 4.0f);
        g.setColour(LyricTheme::accent.withAlpha(isSelected ? 1.0f : 0.7f));
        g.drawRoundedRectangle(band, 4.0f, isSelected ? 1.6f : 1.0f);
        // Its draggable edges, under the pointer (or being dragged).
        const bool dragging = drag == Drag::transitionEdge && transition.id == dragTransition;
        if ((hovered && hoverTransitionEdge != 0) || dragging)
            for (const int side : { -1, 1 })
            {
                if ((side < 0 && transition.fromClip < 0) || (side > 0 && transition.toClip < 0)) continue;
                const float x = side < 0 ? x1 + 1.0f : x2 - 4.0f;
                g.setColour(LyricTheme::text);
                g.fillRoundedRectangle(x, band.getCentreY() - 9.0f, 3.0f, 18.0f, 1.5f);
            }
        // The badge: a bow tie (two clips meeting).
        const auto badge = juce::Rectangle<float>(20.0f, 20.0f).withCentre({ (x1 + x2) * 0.5f, area.getCentreY() });
        g.setColour(isSelected ? LyricTheme::accent : LyricTheme::elevated);
        g.fillRoundedRectangle(badge, 5.0f);
        g.setColour(isSelected ? LyricTheme::onAccent : LyricTheme::accent);
        juce::Path tie;
        const auto c = badge.getCentre();
        tie.addTriangle(c.x - 6.0f, c.y - 5.0f, c.x - 6.0f, c.y + 5.0f, c.x, c.y);
        tie.addTriangle(c.x + 6.0f, c.y - 5.0f, c.x + 6.0f, c.y + 5.0f, c.x, c.y);
        g.fillPath(tie);
    }
}

void LayerTimeline::paintSong(juce::Graphics& g)
{
    const auto area = songArea();
    const juce::Rectangle<int> name(0, area.getY(), nameWidth, area.getHeight());
    g.setColour(songSelected ? LyricTheme::panel.brighter(0.08f) : LyricTheme::panel);
    g.fillRect(name);
    g.setColour(LyricTheme::canvas.darker(0.1f));
    g.fillRect(area);
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(0, area.getY(), getWidth() - scrollbarSize, 1);
    g.fillRect(name.getRight() - 1, area.getY(), 1, area.getHeight());

    auto* app = context.host();
    const bool hasSong = app != nullptr && app->hasAudio();
    auto label = name.reduced(10, 6);
    LyricIcons::draw(g, "music", label.removeFromLeft(18).toFloat().withSizeKeepingCentre(15.0f, 15.0f),
                     hasSong ? LyricTheme::audio : LyricTheme::subtle);
    label.removeFromLeft(6);
    g.setColour(hasSong ? LyricTheme::text : LyricTheme::muted);
    g.setFont(LyricTheme::ui(12.0f, true));
    g.drawText("Song", label.removeFromTop(label.getHeight() / 2 + 2), juce::Justification::bottomLeft, false);
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
    g.drawText(hasSong ? app->getAudioFile().getFileNameWithoutExtension() : juce::String("None yet"), label,
               juce::Justification::topLeft, true);
    if (hasSong)
        drawSolo(g, soloBox(name.reduced(10, 0).withTrimmedRight(-24)).toFloat().withSizeKeepingCentre(16.0f, 15.0f),
                 (bool)context.project.getSetting("songSolo", false));

    if (!hasSong)
    {
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption());
        g.drawText("Add a song: click here, or drop an audio file anywhere on the window", area.reduced(12, 0),
                   juce::Justification::centredLeft, true);
        return;
    }
    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(area);
    paintBeatGrid(g, area, 0.8f);
    auto& thumbnail = app->getThumbnail();
    if (thumbnail.getTotalLength() <= 0.0) return;
    const double from = xToTime((float)area.getX()), to = xToTime((float)area.getRight());
    // The song's part of the view (none past its end); past where it is cut off, faint.
    const double fileEnd = juce::jmin(to, app->getAudioLength());
    const double cut = juce::jmin(fileEnd, songLengthNow());
    const float gain = songGainNow();
    if (fileEnd > from)
    {
        const auto waveAt = [&](double a, double b)
        {
            return juce::Rectangle<int>(juce::roundToInt(timeToX(juce::jmax(0.0, a))), area.getY() + 4,
                                        juce::roundToInt(timeToX(b)) - juce::roundToInt(timeToX(juce::jmax(0.0, a))), area.getHeight() - 8);
        };
        if (cut > from)
        {
            g.setColour(LyricTheme::audio.withAlpha(0.7f));
            thumbnail.drawChannels(g, waveAt(juce::jmax(0.0, from), cut), juce::jmax(0.0, from), cut, juce::jmax(0.05f, gain));
        }
        if (fileEnd > cut)
        {
            g.setColour(LyricTheme::audio.withAlpha(0.16f));
            thumbnail.drawChannels(g, waveAt(juce::jmax(cut, from), fileEnd), juce::jmax(cut, from), fileEnd, juce::jmax(0.05f, gain));
        }
    }
    // Its end (drag it to cut the song off sooner), and its volume line.
    const float endX = timeToX(songLengthNow());
    const bool endHot = drag == Drag::songEnd || (drag == Drag::none && songEndAt(getMouseXYRelative()));
    g.setColour(endHot ? LyricTheme::accent : LyricTheme::audio.withAlpha(0.9f));
    g.fillRect(endX - 2.0f, (float)area.getY() + 3.0f, 3.0f, (float)area.getHeight() - 6.0f);
    const auto wave = songWave();
    const float lineY = volumeLineY(wave, gain);
    const bool lineHot = drag == Drag::songVolume || (drag == Drag::none && songLineAt(getMouseXYRelative()));
    const float lineEnd = juce::jmin(endX, (float)area.getRight());
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillRect((float)area.getX(), lineY - 1.0f, lineEnd - (float)area.getX(), 3.0f);
    g.setColour(juce::Colours::white.withAlpha(lineHot ? 1.0f : 0.75f));
    g.fillRect((float)area.getX(), lineY - (lineHot ? 1.0f : 0.5f), lineEnd - (float)area.getX(), lineHot ? 2.0f : 1.0f);
    if (lineHot)
    {
        const auto tag = juce::String(juce::roundToInt(gain * 100.0f)) + "%";
        const auto box = juce::Rectangle<float>(44.0f, 16.0f).withPosition((float)getMouseXYRelative().x + 8.0f, lineY - 18.0f);
        drawOverPlayhead(g, [tag, box](juce::Graphics& over)
        {
            over.setColour(juce::Colours::black.withAlpha(0.7f));
            over.fillRoundedRectangle(box, 4.0f);
            over.setColour(LyricTheme::text);
            over.setFont(LyricTheme::Type::caption());
            over.drawText(tag, box, juce::Justification::centred, false);
        });
    }
    if (songSelected)
    {
        // Selected: outlined, as a selected clip is.
        g.setColour(LyricTheme::accent);
        g.drawRect(juce::Rectangle<float>((float)area.getX(), (float)area.getY() + 1.0f,
                                          juce::jmin(endX, (float)area.getRight()) - (float)area.getX(), (float)area.getHeight() - 2.0f), 1.5f);
    }
}

float LayerTimeline::songGainNow() const { return juce::jlimit(0.0f, maximumGain, (float)context.project.getSetting("songGain", 1.0f)); }

double LayerTimeline::songLengthNow() const
{
    auto* app = context.host();
    const double full = app != nullptr ? app->getAudioLength() : 0.0;
    const double end = (double)context.project.getSetting("songEnd", -1.0);
    return end > 0.0 ? juce::jmin(end, full) : full;
}

juce::Rectangle<float> LayerTimeline::songWave() const { return songArea().toFloat().reduced(2.0f, 5.0f); }

bool LayerTimeline::songEndAt(juce::Point<int> point) const
{
    auto* app = context.host();
    if (app == nullptr || !app->hasAudio() || !songArea().contains(point)) return false;
    return std::abs((float)point.x - timeToX(songLengthNow())) <= 5.0f;
}

bool LayerTimeline::songLineAt(juce::Point<int> point) const
{
    auto* app = context.host();
    if (app == nullptr || !app->hasAudio() || !songArea().contains(point) || songEndAt(point)) return false;
    if ((float)point.x > timeToX(songLengthNow())) return false;
    return std::abs((float)point.y - volumeLineY(songWave(), songGainNow())) <= 4.0f;
}

juce::Point<int> LayerTimeline::songLinePoint(double seconds) const
{
    return { juce::roundToInt(timeToX(seconds)), juce::roundToInt(volumeLineY(songWave(), songGainNow())) };
}

juce::Point<int> LayerTimeline::songWavePoint(double seconds) const
{
    const auto area = songArea();
    const int lineY = juce::roundToInt(volumeLineY(songWave(), songGainNow()));
    const int y = std::abs(lineY - (area.getY() + 8)) > 8 ? area.getY() + 8 : area.getBottom() - 8;
    return { juce::roundToInt(timeToX(seconds)), y };
}

juce::Point<int> LayerTimeline::songEndPoint() const { return { juce::roundToInt(timeToX(songLengthNow())), songArea().getCentreY() }; }

int LayerTimeline::laneEdgeAt(int y, int& sign) const
{
    const auto area = namesArea();
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        const int top = area.getY() + lanes[i].top - scrollY;
        const int bottom = top + lanes[i].height;
        // Only a track's top edge resizes it (dragged up: taller), as in DaVinci Resolve.
        juce::ignoreUnused(bottom);
        if (std::abs(y - top) <= 3 && y >= area.getY()) { sign = -1; return (int)i; }
    }
    return -1;
}

juce::Point<int> LayerTimeline::laneBottomPoint(const juce::String& layerId) const
{
    for (const auto& lane : lanes)
        if (lane.layerId == layerId) return { nameWidth / 2, namesArea().getY() + lane.top - scrollY + lane.height };
    return {};
}

juce::Point<int> LayerTimeline::laneTopPoint(const juce::String& layerId) const
{
    for (const auto& lane : lanes)
        if (lane.layerId == layerId) return { nameWidth / 2, namesArea().getY() + lane.top - scrollY };
    return {};
}

juce::Point<int> LayerTimeline::soloPoint(const juce::String& layerId) const
{
    for (const auto& lane : lanes)
        if (lane.layerId == layerId)
            return soloBox({ 0, namesArea().getY() + lane.top - scrollY, nameWidth, lane.height }).getCentre();
    return {};
}

juce::Point<int> LayerTimeline::lockPoint(const juce::String& layerId) const
{
    for (const auto& lane : lanes)
        if (lane.layerId == layerId)
            return lockBox({ 0, namesArea().getY() + lane.top - scrollY, nameWidth, lane.height }).getCentre();
    return {};
}

void LayerTimeline::paintOverChildren(juce::Graphics& g)
{
    // A transition being dragged in: the meeting point it would go on.
    if (transitionTarget.valid)
        for (const auto& lane : lanes)
            if (lane.layerId == transitionTarget.layerId)
            {
                const auto area = laneBounds(lane).toFloat();
                const float x = timeToX(transitionTarget.time);
                // Between two clips: on the cut; a clip's entrance or exit: inside that clip.
                const bool between = transitionTarget.from.isNotEmpty() && transitionTarget.to.isNotEmpty();
                const bool entrance = transitionTarget.from.isEmpty();
                auto glow = juce::Rectangle<float>(28.0f, area.getHeight() - 4.0f).withCentre({ x, area.getCentreY() });
                if (!between) glow = glow.withX(entrance ? x : x - 28.0f);
                g.setColour(LyricTheme::accent.withAlpha(0.25f));
                g.fillRoundedRectangle(glow, 6.0f);
                g.setColour(LyricTheme::accent);
                g.fillRect(x - 1.0f, area.getY() + 2.0f, 2.0f, area.getHeight() - 4.0f);
                g.setFont(LyricTheme::Type::caption());
                const juce::String label = between ? "Between" : entrance ? "In" : "Out";
                g.drawText(label, juce::Rectangle<float>(60.0f, 14.0f).withCentre({ between ? x : entrance ? x + 34.0f : x - 34.0f, area.getY() + 10.0f }),
                           juce::Justification::centred, false);
            }
    // A clip being dropped: where it starts.
    if (dropTime >= 0.0 && dropLayer.isNotEmpty())
        for (const auto& lane : lanes)
            if (lane.layerId == dropLayer)
            {
                const auto area = laneBounds(lane).toFloat();
                const float x = timeToX(dropTime);
                g.setColour(LyricTheme::accent);
                g.fillRect(x - 1.0f, area.getY(), 2.0f, area.getHeight());
                g.setFont(LyricTheme::Type::caption());
                g.drawText(TimingUI::clock(dropTime), juce::Rectangle<float>(x + 4.0f, area.getY() + 2.0f, 60.0f, 14.0f),
                           juce::Justification::centredLeft, false);
            }
    // Snapped: the line it snapped to.
    if (snappedTo >= 0.0 && (drag == Drag::move || drag == Drag::trimStart || drag == Drag::trimEnd || drag == Drag::transitionEdge || drag == Drag::scrub))
    {
        const auto area = lanesArea().toFloat();
        const float x = timeToX(snappedTo);
        g.setColour(LyricTheme::warning.withAlpha(0.8f));
        g.fillRect(x - 0.5f, area.getY(), 1.0f, area.getHeight());
    }
    // Stretching: its speed now, by the pointer.
    if (warping && warpLabel.isNotEmpty() && (drag == Drag::trimStart || drag == Drag::trimEnd) && dragMoved)
    {
        const auto at = getMouseXYRelative().toFloat();
        const auto box = juce::Rectangle<float>(52.0f, 20.0f).withPosition(at.x + 10.0f, at.y - 26.0f);
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.fillRoundedRectangle(box, 5.0f);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::caption());
        g.drawText(warpLabel, box, juce::Justification::centred, false);
    }
    if (drag == Drag::marquee && dragMoved)
    {
        const auto box = marqueeBounds().getIntersection(lanesArea().toFloat().getUnion(songArea().toFloat()));
        g.setColour(LyricTheme::accent.withAlpha(0.12f));
        g.fillRect(box);
        g.setColour(LyricTheme::accent.withAlpha(0.8f));
        g.drawRect(box, 1.0f);
    }
    if (timingArmed)
    {
        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - armedSince) * 0.001;
        const float pulse = 0.5f + 0.5f * (float)std::sin(elapsed * juce::MathConstants<double>::twoPi / 2.4);
        const auto outline = getLocalBounds().toFloat().reduced(1.5f);
        for (int spread = 4; spread >= 1; --spread)
        {
            g.setColour(LyricTheme::record.withAlpha((0.014f + pulse * 0.014f) * (float)(5 - spread)));
            g.drawRoundedRectangle(outline.reduced((float)spread), 4.0f, 1.5f);
        }
        g.setColour(LyricTheme::record.withAlpha(0.34f + pulse * 0.26f));
        g.drawRoundedRectangle(outline, 4.0f, 1.3f);
    }
}

// --- The mouse ------------------------------------------------------------------------------------------------

void LayerTimeline::mouseMove(const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    juce::String clipUnder, transitionUnder, volumeUnder;
    int edge = 0;
    juce::String tip;
    auto cursor = juce::MouseCursor::NormalCursor;
    int transitionSide = 0, fadeSideUnder = 0;
    if (const auto* edged = transitionEdgeAt(pos, transitionSide))
    {
        transitionUnder = edged->id;
        tip = TimingNames::transitionTitle(edged->kind) + " (" + TimingUI::length(edged->finish - edged->begin)
            + "): drag its edge to make it longer or shorter";
        cursor = juce::MouseCursor::LeftRightResizeCursor;
    }
    else if (const auto* transition = transitionAt(pos))
    {
        transitionUnder = transition->id;
        tip = TimingNames::transitionTitle(transition->kind) + " (" + TimingUI::length(transition->finish - transition->begin)
            + "): click to edit it in Transitions; right-click to change or remove it";
        cursor = juce::MouseCursor::PointingHandCursor;
    }
    else if (juce::String fadeId; fadeHandleAt(pos, fadeId, fadeSideUnder))
    {
        clipUnder = fadeId;
        cursor = juce::MouseCursor::LeftRightResizeCursor;
        tip = fadeSideUnder < 0 ? "Fade in: drag into the clip to fade it in from its start (double-click: no fade)"
                                : "Fade out: drag into the clip to fade it out to its end (double-click: no fade)";
    }
    else if (KeyMark mark; keyMarkAt(pos, mark))
    {
        clipUnder = mark.clipId;
        cursor = juce::MouseCursor::PointingHandCursor;
        tip = isSelectedKey(mark) ? "A keyframe (selected): Backspace or Delete removes it" : "A keyframe: click to select it";
    }
    else if (const auto* line = volumeLineAt(pos))
    {
        clipUnder = line->id;
        volumeUnder = line->id;
        cursor = juce::MouseCursor::UpDownResizeCursor;
        tip = "Its volume (" + juce::String(juce::roundToInt(line->gain * 100.0f)) + "%): drag the line up or down (Shift: finely)";
    }
    else if (const auto* clip = clipAt(pos, &edge))
    {
        clipUnder = clip->id;
        if (edge != 0) cursor = juce::MouseCursor::LeftRightResizeCursor;
        tip = edge < 0 ? "Drag to change where it starts in its file (earlier: more of what came before). Command-drag: stretch it"
            : edge > 0 ? (clip->endSet ? "Drag to change when it ends (Command-drag: stretch it faster or slower; double-click: end where the next clip starts)"
                                       : "Drag to set when it ends (it ends where the next clip starts until you do)")
                       : "Click to select (Command: add, Shift: a range), drag to move it. Right-click for more.";
    }
    else if (int sign = 0; namesArea().contains(pos) && laneEdgeAt(pos.y, sign) >= 0)
    {
        cursor = juce::MouseCursor::UpDownResizeCursor;
        tip = "Drag the track's top edge up or down to make it taller or shorter (double-click: its usual height)";
    }
    else if (songEndAt(pos))
    {
        cursor = juce::MouseCursor::LeftRightResizeCursor;
        tip = "The song's end: drag it left to cut the song off sooner (back to the right for all of it)";
    }
    else if (songLineAt(pos))
    {
        cursor = juce::MouseCursor::UpDownResizeCursor;
        tip = "The song's volume (" + juce::String(juce::roundToInt(songGainNow() * 100.0f)) + "%): drag the line up or down; double-click: 100%";
    }
    else if (rulerArea().contains(pos))
        tip = dropMarkerAt(pos) >= 0 ? "A drop: drag to move it, right-click to change or remove it"
                                     : "Click or drag to move the playhead (it snaps to clips' starts and ends and the selected clips' keyframes; Alt: freely). Right-click to add a drop (flash, zoom punch, glitch, glow burst) here";
    else if (namesArea().contains(pos) && laneAt(pos.y) >= 0 && lanes[(size_t)laneAt(pos.y)].kind != LayerKind::audio
             && lockBox({ 0, namesArea().getY() + lanes[(size_t)laneAt(pos.y)].top - scrollY, nameWidth, lanes[(size_t)laneAt(pos.y)].height }).contains(pos))
        tip = lanes[(size_t)laneAt(pos.y)].locked ? "Locked: the preview's move tool passes over this track's clips, and Position leaves them be. Click to unlock"
                                                  : "Lock the track: the preview's move tool passes over its clips (pick what is under them), and Position leaves them be";
    else if (namesArea().contains(pos) && laneAt(pos.y) >= 0)
        tip = "Click to show this layer's script. Drag to reorder layers (the top one is drawn over the others); "
              "double-click to rename; the eye hides it, S solos it, the lock keeps the move tool off it; right-click for more (and to add layers)";
    else if (namesArea().contains(pos))
        tip = "Right-click to add a video, text or audio layer";
    else if (songArea().contains(pos))
        tip = context.host() != nullptr && context.host()->hasAudio()
                  ? "Drag to select clips (the ruler at the top moves the playhead); right-click to replace or remove the song"
                  : "Click to choose the song";
    else if (lanesArea().contains(pos))
        tip = "Drag to select the clips in a rectangle (Shift: add to the selection); click to select nothing";
    setMouseCursor(cursor);
    if (tip != getTooltip()) setTooltip(tip);
    if (clipUnder != hoverClip || edge != hoverEdge || transitionUnder != hoverTransition || transitionSide != hoverTransitionEdge
        || volumeUnder != hoverVolume)
    {
        hoverVolume = volumeUnder;
        hoverClip = clipUnder;
        hoverEdge = edge;
        hoverTransition = transitionUnder;
        hoverTransitionEdge = transitionSide;
        repaint(lanesArea());
    }
}

void LayerTimeline::mouseExit(const juce::MouseEvent&)
{
    if (hoverClip.isNotEmpty() || hoverTransition.isNotEmpty())
    {
        hoverClip.clear();
        hoverTransition.clear();
        hoverEdge = 0;
        repaint(lanesArea());
    }
}

void LayerTimeline::mouseDown(const juce::MouseEvent& e)
{
    if (renameEditor != nullptr) finishRename(true);
    const auto pos = e.getPosition();
    dragMoved = false;
    drag = Drag::none;
    snappedTo = -1.0;
    snapTargetsTaken = false;
    const double time = juce::jmax(0.0, xToTime((float)pos.x));
    // The song selected: a click anywhere else lets it go.
    marqueeFromSong = false;
    if (songSelected && !songArea().contains(pos) && !songNameArea().contains(pos)) selectSong(false);
    // A selected keyframe: a click anywhere but on a keyframe lets it go.
    if (KeyMark hit; selectedKey.clipId.isNotEmpty() && (e.mods.isPopupMenu() || !keyMarkAt(pos, hit)))
    {
        selectedKey = {};
        repaint();
    }

    if (rulerArea().contains(pos))
    {
        const int marker = dropMarkerAt(pos);
        if (e.mods.isPopupMenu())
        {
            showRulerMenu(time, marker);
            return;
        }
        if (marker >= 0)
        {
            drag = Drag::drop;
            dragDrop = marker;
            return;
        }
        drag = Drag::scrub;
        context.seek(snapPlayhead(time, !e.mods.isAltDown()));
        repaint();
        return;
    }
    // The song's name: its solo button; else a click selects the song, a right-click its menu.
    if (songNameArea().contains(pos))
    {
        const bool hasSong = context.host() != nullptr && context.host()->hasAudio();
        if (e.mods.isPopupMenu())
        {
            if (hasSong) selectSong(true);
            showSongMenu(false);
            return;
        }
        if (soloBox(songNameArea().reduced(10, 0).withTrimmedRight(-24)).contains(pos) && hasSong)
        {
            const bool soloed = (bool)context.project.getSetting("songSolo", false);
            context.project.beginTransaction(soloed ? "Unsolo the song" : "Solo the song");
            context.project.setSetting("songSolo", !soloed, true);
            repaint();
        }
        else if (hasSong)
            selectSong(true);
        else if (onChooseSong)
            onChooseSong();
        return;
    }
    if (namesArea().contains(pos) && !e.mods.isPopupMenu())
    {
        // A track's edge: its height.
        int sign = 1;
        if (const int edgeLane = laneEdgeAt(pos.y, sign); edgeLane >= 0)
        {
            drag = Drag::laneHeight;
            resizeLayer = lanes[(size_t)edgeLane].layerId;
            resizeFrom = lanes[(size_t)edgeLane].height;
            resizeSign = sign;
            resizeScrollFrom = scrollY;
            resizeBottomFrom = lanes[(size_t)edgeLane].top + lanes[(size_t)edgeLane].height - scrollY;
            return;
        }
    }
    if (namesArea().contains(pos))
    {
        const int index = laneAt(pos.y);
        if (index < 0)
        {
            // Where no layer is (above them, or below): new ones.
            if (e.mods.isPopupMenu()) showAddLayerMenu();
            return;
        }
        const auto& lane = lanes[(size_t)index];
        if (e.mods.isPopupMenu())
        {
            showLayerMenu(lane.layerId);
            return;
        }
        const auto row = juce::Rectangle<int>(0, namesArea().getY() + lane.top - scrollY, nameWidth, lane.height);
        if (pos.x >= row.getRight() - 32)
        {
            // The eye.
            context.project.beginTransaction(lane.visible ? "Hide a layer" : "Show a layer");
            context.project.setLayerVisible(lane.layerId, !lane.visible);
            return;
        }
        if (soloBox(row).contains(pos))
        {
            context.project.beginTransaction(lane.solo ? "Unsolo a layer" : "Solo a layer");
            context.project.setLayerSolo(lane.layerId, !lane.solo);
            return;
        }
        if (lane.kind != LayerKind::audio && lockBox(row).contains(pos))
        {
            context.project.beginTransaction(lane.locked ? "Unlock a layer" : "Lock a layer");
            context.project.setLayerLocked(lane.layerId, !lane.locked);
            context.notice(lane.locked ? lane.name + " unlocked: the move tool can pick its clips again"
                                       : lane.name + " locked: the move tool passes over its clips, and they stay where they are");
            return;
        }
        drag = Drag::layer;
        dragLayer = lane.layerId;
        layerTarget = -1;
        // The paste target: the track clicked (clicked again, none).
        wasPasteLayer = context.getPasteLayer() == lane.layerId;
        if (!wasPasteLayer)
        {
            context.setPasteLayer(lane.layerId);
            context.notice("Pasting onto " + lane.name + " (click its name again, or Escape, to paste each clip onto its own track)");
        }
        if (lane.kind == LayerKind::text)
        {
            context.setLyricLayer(lane.layerId);
            if (context.showScript) context.showScript(0);
        }
        else if (lane.kind == LayerKind::video)
        {
            context.setMediaLayer(lane.layerId);
            if (context.showScript) context.showScript(1);
        }
        repaint();
        return;
    }
    if (songArea().contains(pos))
    {
        auto* app = context.host();
        const bool hasSong = app != nullptr && app->hasAudio();
        if (e.mods.isPopupMenu())
        {
            if (hasSong) selectSong(true);
            showSongMenu(true);
            return;
        }
        if (!hasSong)
        {
            if (onChooseSong) onChooseSong();
            return;
        }
        if (songEndAt(pos))
        {
            drag = Drag::songEnd;
            return;
        }
        if (songLineAt(pos))
        {
            drag = Drag::songVolume;
            songVolumeFrom = songGainNow();
            volumeFromY = pos.y;
            return;
        }
        // A click selects the song; a drag selects the clips in a rectangle.
        beginMarquee(e, time);
        marqueeFromSong = true;
        return;
    }
    if (!lanesArea().contains(pos)) return;

    int transitionSide = 0;
    if (juce::String fadeId; !e.mods.isPopupMenu() && fadeHandleAt(pos, fadeId, fadeSide))
    {
        // A fade handle: dragged into the clip.
        fadeClip = fadeId;
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(fadeId); index >= 0)
            {
                fadeClipStart = layer.clips[(size_t)index].start;
                fadeClipEnd = layer.clips[(size_t)index].end;
                fadeFrom = fadeSide < 0 ? layer.clips[(size_t)index].fadeIn : layer.clips[(size_t)index].fadeOut;
            }
        fadeDownTime = time;
        drag = Drag::fade;
        repaint();
        return;
    }
    if (const auto* edged = transitionEdgeAt(pos, transitionSide); edged != nullptr && !e.mods.isPopupMenu())
    {
        dragTransition = edged->id;
        transitionEdge = transitionSide;
        // Measured from where it is anchored: a cut's middle (it grows both
        // ways), or the clip's first or last moment (from or to nothing).
        transitionAtCut = edged->fromClip >= 0 && edged->toClip >= 0;
        transitionAnchor = transitionAtCut ? (edged->begin + edged->finish) * 0.5 : edged->fromClip < 0 ? edged->begin : edged->finish;
        transitionLimit = 8.0;
        if (snapshot != nullptr)
            if (const int layer = snapshot->layerIndex(edged->layer); layer >= 0)
                transitionLimit = longestTransition(snapshot->layers[(size_t)layer], edged->fromClip, edged->toClip);
        drag = Drag::transitionEdge;
        context.selectTransition(dragTransition);
        if (context.showClipTab) context.showClipTab(2); // (Transitions.)
        return;
    }
    if (const auto* transition = transitionAt(pos))
    {
        const auto transitionId = transition->id;
        context.selectTransition(transitionId);
        if (context.showClipTab) context.showClipTab(2); // (Transitions.)
        if (e.mods.isPopupMenu()) showTransitionMenu(transitionId);
        return;
    }
    if (KeyMark mark; !e.mods.isPopupMenu() && keyMarkAt(pos, mark))
    {
        // A keyframe: selected (every setting's key at that moment), its clip
        // with it; dragged, it moves (within its clip).
        selectedKey = mark;
        drag = Drag::keyframe;
        keyDragDownTime = time;
        keyClipStart = keyClipLength = 0.0;
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(mark.clipId); index >= 0)
            {
                keyClipStart = layer.clips[(size_t)index].start;
                keyClipLength = layer.clips[(size_t)index].length();
            }
        // (A key past the clip's end is drawn at its end: dragged from there.)
        keyDragFrom = juce::jlimit(0.0, juce::jmax(0.0, keyClipLength), mark.time);
        if (!context.isSelected(mark.clipId)) context.selectClips({ mark.clipId });
        grabKeyboardFocus();
        repaint();
        return;
    }
    if (const auto* line = volumeLineAt(pos); line != nullptr && !e.mods.isPopupMenu())
    {
        volumeClip = line->id;
        volumeAtStart = line->gain;
        volumeFromY = pos.y;
        if (!context.isSelected(volumeClip)) context.selectClips({ volumeClip });
        drag = Drag::volume;
        return;
    }
    int edge = 0;
    const Lane* lane = nullptr;
    if (const auto* clip = clipAt(pos, &edge, &lane))
    {
        const auto clipId = clip->id;
        if (e.mods.isPopupMenu())
        {
            if (!context.isSelected(clipId)) context.selectClips({ clipId });
            showClipMenu(clipId);
            return;
        }
        juce::StringArray range;
        if (const auto* view = layerView(lane->layerId))
            for (const auto& other : view->clips) range.add(other.id);
        // Command on an edge: stretched (warped), not added to the selection.
        warping = edge != 0 && e.mods.isCommandDown() && (lane->kind == LayerKind::video || lane->kind == LayerKind::audio);
        warpLabel.clear();
        if (warping)
        {
            warpClick = clipId; // (A click that does not drag: added to the selection, or taken out.)
            drag = edge < 0 ? Drag::trimStart : Drag::trimEnd;
            beginMove(*clip, *lane, time);
            return;
        }
        if (!context.isSelected(clipId) || e.mods.isCommandDown() || e.mods.isShiftDown())
            context.clickClip(clipId, e.mods, range);
        if (!e.mods.isCommandDown() && !e.mods.isShiftDown() && context.isSelected(clipId))
        {
            drag = edge < 0 ? Drag::trimStart : edge > 0 ? Drag::trimEnd : Drag::move;
            beginMove(*clip, *lane, time);
        }
        return;
    }
    if (e.mods.isPopupMenu())
    {
        if (const int index = laneAt(pos.y); index >= 0) showLayerMenu(lanes[(size_t)index].layerId);
        return;
    }
    // Empty: a click lets go of the selection; a drag draws a rectangle
    // that selects the clips it touches (Shift or Command: adding to them).
    beginMarquee(e, time);
}

void LayerTimeline::beginMarquee(const juce::MouseEvent& e, double time)
{
    const bool adding = e.mods.isShiftDown() || e.mods.isCommandDown();
    marqueeBase = adding ? context.getSelectedClips() : juce::StringArray();
    if (!adding) context.clearSelection();
    marqueeFromTime = marqueeToTime = time;
    marqueeFromY = marqueeToY = e.getPosition().y - lanesArea().getY() + scrollY;
    drag = Drag::marquee;
}

juce::Rectangle<float> LayerTimeline::marqueeBounds() const
{
    const float x1 = timeToX(marqueeFromTime), x2 = timeToX(marqueeToTime);
    const float y1 = (float)(lanesArea().getY() + marqueeFromY - scrollY), y2 = (float)(lanesArea().getY() + marqueeToY - scrollY);
    return juce::Rectangle<float>(juce::Point<float>(x1, y1), juce::Point<float>(x2, y2));
}

void LayerTimeline::updateMarquee()
{
    if (snapshot == nullptr) return;
    const double t1 = juce::jmin(marqueeFromTime, marqueeToTime), t2 = juce::jmax(marqueeFromTime, marqueeToTime);
    const int y1 = juce::jmin(marqueeFromY, marqueeToY), y2 = juce::jmax(marqueeFromY, marqueeToY);
    auto chosen = marqueeBase;
    for (const auto& lane : lanes)
    {
        if (lane.top + lane.height <= y1 || lane.top >= y2) continue;
        if (const auto* view = layerView(lane.layerId))
            for (const auto& clip : view->clips)
                if (clip.end > t1 && clip.start < t2) chosen.addIfNotAlreadyThere(clip.id);
    }
    if (chosen.isEmpty()) context.clearSelection();
    else context.selectClips(chosen);
}

void LayerTimeline::beginMove(const ClipView& clip, const Lane& lane, double mouseTime)
{
    dragClip = clip.id;
    dragLayer = dragFromLayer = lane.layerId;
    leftTransitions.clear();
    transitionsKept = false;
    grabOffset = (drag == Drag::trimEnd ? mouseTime - clip.end : mouseTime - clip.start);
    moving.clear();
    if (layerView(lane.layerId) == nullptr || snapshot == nullptr) return;
    // The selected clips move together, on every track (a trim is the one
    // clip's): the clip dragged and those chosen with it. (Clips selected
    // only as linked partners follow below, in time alone.)
    // The track each moving clip is on, by its id.
    std::map<juce::String, const LayerView*> layerOfMoving;
    for (const auto& layer : snapshot->layers)
        for (const auto& other : layer.clips)
            if (other.id == clip.id || (drag == Drag::move && context.getChosenClips().contains(other.id)))
            {
                moving.push_back(movingFrom(other, TimingNames::usesMedia(layer.kind), false));
                layerOfMoving[other.id] = &layer;
            }
    const auto isMoving = [this](const juce::String& id)
    {
        return std::any_of(moving.begin(), moving.end(), [&](const Moving& m) { return m.clipId == id; });
    };
    // Lyric chunks keep their lengths: one that shows until the next starts
    // gets its end as shown (so moving its start, or the chunk, leaves a
    // break rather than stretching it), and so does the chunk before each
    // (which would otherwise stretch into the gap). Set when the drag begins.
    // A clip buried under one being moved or trimmed (it starts at the same
    // moment and shows for less than a frame: overwritten) goes along with
    // it, so it never surfaces where the clip was. Each on its own track.
    buried.clear();
    lyricPins.clear();
    for (auto& m : moving)
    {
        const auto* own = layerOfMoving[m.clipId];
        if (own == nullptr) continue;
        if (own->kind != LayerKind::text && (drag == Drag::move || drag == Drag::trimStart))
            for (const auto& other : own->clips)
            {
                if (std::abs(other.start - m.start) > 1.0e-6 || other.end - other.start >= 0.02) continue;
                if (isMoving(other.id)) continue;
                if (std::any_of(buried.begin(), buried.end(), [&](const Pin& x) { return x.clipId == other.id; })) continue;
                const auto stored = context.project.findClip(other.id);
                const bool ends = (bool)stored[TimingIds::endSet];
                buried.push_back({ other.id, other.start, ends ? (double)stored.getProperty(TimingIds::end, -1.0) : -1.0 });
            }
        if (TimingNames::runsOn(own->kind) && (drag == Drag::move || drag == Drag::trimStart || drag == Drag::trimEnd))
        {
            if (!m.endSet && m.end > m.start)
            {
                m.endSet = true;
                lyricPins.push_back({ m.clipId, m.start, m.end });
            }
            const ClipView* before = nullptr;
            for (const auto& other : own->clips)
                if (other.start < m.start - 1.0e-9 && other.start >= 0.0 && !isMoving(other.id) && (before == nullptr || other.start > before->start))
                    before = &other;
            if (before != nullptr && !before->endSet && before->end > before->start
                && std::none_of(lyricPins.begin(), lyricPins.end(), [&](const Pin& x) { return x.clipId == before->id; }))
                lyricPins.push_back({ before->id, before->start, before->end });
        }
    }
    // Linked clips (an audio clip and its video) move, and trim, in time with them.
    const auto movingNow = moving;
    // (Below, once they are all known: the clips their ends may run over.)
    for (const auto& m : movingNow)
        for (const auto& linkedId : context.project.linkedClips(m.clipId))
        {
            if (std::any_of(moving.begin(), moving.end(), [&](const Moving& x) { return x.clipId == linkedId; })) continue;
            for (const auto& layer : snapshot->layers)
                if (const int index = layer.clipIndex(linkedId); index >= 0)
                {
                    const auto& partnerView = layer.clips[(size_t)index];
                    moving.push_back(movingFrom(partnerView, layer.kind == LayerKind::video || layer.kind == LayerKind::audio, true));
                }
        }
    // An end dragged later runs over the clips after it on its track; a
    // start dragged earlier, over the clips before it.
    overrun.clear();
    if (drag == Drag::trimEnd || drag == Drag::trimStart)
        for (const auto& m : moving)
            for (const auto& layer : snapshot->layers)
            {
                if (layer.clipIndex(m.clipId) < 0) continue;
                const bool before = drag == Drag::trimStart;
                for (const auto& other : layer.clips)
                {
                    if (before ? (other.end > m.start + 1.0e-6 || other.start >= m.start - 1.0e-6) : other.start < m.end - 1.0e-6) continue;
                    if (std::any_of(buried.begin(), buried.end(), [&](const Pin& x) { return x.clipId == other.id; })) continue;
                    if (std::any_of(moving.begin(), moving.end(), [&](const Moving& x) { return x.clipId == other.id; })) continue;
                    if (std::any_of(overrun.begin(), overrun.end(), [&](const Overrun& x) { return x.was.clipId == other.id; })) continue;
                    Overrun o;
                    o.was = movingFrom(other, TimingNames::usesMedia(layer.kind), false);
                    o.storedEnd = other.endSet ? (double)context.project.findClip(other.id).getProperty(TimingIds::end, -1.0) : -1.0;
                    // (A lyric pinned to the length it showed: given back that way.)
                    for (const auto& pin : lyricPins)
                        if (pin.clipId == other.id)
                        {
                            o.was.endSet = true;
                            o.storedEnd = pin.end;
                        }
                    o.byClip = m.clipId;
                    o.before = before;
                    overrun.push_back(std::move(o));
                }
            }
}

void LayerTimeline::runOverFollowing()
{
    for (auto& o : overrun)
    {
        const auto by = context.project.findClip(o.byClip);
        const auto& was = o.was;
        if (o.before)
        {
            // Its tail trimmed to where the clip after it now starts (covered
            // whole: a sliver at its start while the drag goes on).
            const double from = (double)by.getProperty(TimingIds::start, -1.0);
            const double under = from >= 0.0 ? was.end - from : 0.0;
            o.covered = under > 1.0e-6 && from <= was.start + 0.02;
            const double end = o.covered ? was.start + 0.01 : under > 1.0e-6 ? from : was.endSet ? o.storedEnd : -1.0;
            const auto clip = context.project.findClip(was.clipId);
            if (!clip.isValid()) continue;
            if (std::abs((double)clip.getProperty(TimingIds::start, -1.0) - was.start) > 1.0e-9
                || (bool)clip[TimingIds::endSet] != (end >= 0.0)
                || (end >= 0.0 && std::abs((double)clip.getProperty(TimingIds::end, -1.0) - end) > 1.0e-9))
                context.project.setClipTiming(was.clipId, was.start, end);
            continue;
        }
        const double reach = (double)by.getProperty(TimingIds::start, -1.0) >= 0.0 ? (double)by.getProperty(TimingIds::end, -1.0) : -1.0;
        const double over = reach - was.start;
        // Covered whole (less than a frame of it left): a sliver at its end
        // while the drag goes on, gone when it ends.
        o.covered = over > 1.0e-6 && reach >= was.end - 0.02;
        const double shift = o.covered ? was.end - 0.01 - was.start : juce::jmax(0.0, over);
        const double start = was.start + shift;
        const double end = o.covered ? was.end : was.endSet ? o.storedEnd : -1.0;
        const auto clip = context.project.findClip(was.clipId);
        if (!clip.isValid()) continue;
        if (std::abs((double)clip.getProperty(TimingIds::start, -1.0) - start) > 1.0e-9
            || (bool)clip[TimingIds::endSet] != (end >= 0.0)
            || (end >= 0.0 && std::abs((double)clip.getProperty(TimingIds::end, -1.0) - end) > 1.0e-9))
            context.project.setClipTiming(was.clipId, start, end);
        // Its head trimmed: its picture stays where it was in time (as a
        // trim of its start keeps it), its keyframes with it.
        if (was.media)
        {
            const double in = juce::jmax(0.0, was.in + shift * was.speed);
            if (std::abs((double)clip.getProperty(TimingIds::in, 0.0) - in) > 1.0e-9) context.project.setClipProperty(was.clipId, TimingIds::in, in);
            if (!was.keys.empty()) context.project.retimeClipKeys(was.clipId, was.keys, shift, 1.0);
        }
    }
}

void LayerTimeline::overwriteOverrun()
{
    juce::StringArray covered;
    for (const auto& o : overrun)
        if (o.covered) covered.add(o.was.clipId);
    overrun.clear();
    for (const auto& clipId : covered)
    {
        const auto clip = context.project.findClip(clipId);
        if (!clip.isValid()) continue;
        // A script's clip leaves the timeline (it stays in its script); any other goes.
        if (TimingProject::inScript(clip)) context.project.setClipTiming(clipId, -1.0);
        else context.project.removeClip(clipId);
    }
    if (covered.isEmpty()) return;
    context.pruneSelection();
    context.notice(covered.size() == 1 ? juce::String("Overwrote the clip it now covers (Undo brings it back)")
                                       : "Overwrote " + juce::String(covered.size()) + " clips it now covers (Undo brings them back)");
}

juce::Point<int> LayerTimeline::volumeLinePoint(const juce::String& clipId, double seconds) const
{
    for (const auto& lane : lanes)
        if (const auto* view = layerView(lane.layerId))
            if (const int index = view->clipIndex(clipId); index >= 0)
            {
                const auto& clip = view->clips[(size_t)index];
                return { juce::roundToInt(timeToX(seconds)), juce::roundToInt(volumeLineY(waveArea(clipBounds(lane, clip)), clip.gain)) };
            }
    return {};
}

std::vector<LayerTimeline::KeyMark> LayerTimeline::keyMarks(const Lane& lane, const ClipView& clip) const
{
    std::vector<KeyMark> marks;
    if (clip.keys.empty()) return marks;
    const auto bounds = clipBounds(lane, clip);
    const float y = bounds.getY() + juce::jmin(20.0f, bounds.getHeight() * 0.45f);
    for (const auto& track : clip.keys)
        for (const auto& key : track.keys)
        {
            const auto already = std::find_if(marks.begin(), marks.end(), [&](const KeyMark& m) { return std::abs(m.time - key.time) < 0.01; });
            if (already != marks.end()) continue;
            // A key past the clip's end (its end trimmed back since) shows at
            // its end, so it can still be selected, moved or removed.
            const float x = timeToX(clip.start + juce::jmin(key.time, clip.length()));
            if (x < bounds.getX() - 1.0f || x > bounds.getRight() + 1.0f) continue;
            marks.push_back({ clip.id, key.time, { x, y } });
        }
    return marks;
}

juce::Rectangle<float> LayerTimeline::fadeHandle(const juce::Rectangle<float>& bounds, const ClipView& clip, int side) const
{
    constexpr float size = 7.0f;
    const float reach = (float)((side < 0 ? clip.fadeIn : clip.fadeOut) * pixelsPerSecond);
    // At the corner (inside the clip) when not faded, else where the fade ends.
    float x = side < 0 ? bounds.getX() + 1.0f + reach : bounds.getRight() - 1.0f - size - reach;
    x = juce::jlimit(bounds.getX() + 1.0f, juce::jmax(bounds.getX() + 1.0f, bounds.getRight() - 1.0f - size), x);
    return { x, bounds.getY() + 1.0f, size, size };
}

bool LayerTimeline::fadeHandleAt(juce::Point<int> point, juce::String& clipId, int& side) const
{
    for (const auto& lane : lanes)
        if (laneBounds(lane).contains(point))
            if (const auto* view = layerView(lane.layerId))
                for (const auto& clip : view->clips)
                {
                    const auto bounds = clipBounds(lane, clip);
                    if (bounds.getWidth() < 24.0f || !bounds.expanded(2.0f).contains(point.toFloat())) continue;
                    for (const int s : { -1, 1 })
                        if (fadeHandle(bounds, clip, s).expanded(3.0f).contains(point.toFloat()))
                        {
                            clipId = clip.id;
                            side = s;
                            return true;
                        }
                }
    return false;
}

juce::Point<int> LayerTimeline::fadeHandlePoint(const juce::String& clipId, int side) const
{
    for (const auto& lane : lanes)
        if (const auto* view = layerView(lane.layerId))
            if (const int index = view->clipIndex(clipId); index >= 0)
            {
                const auto& clip = view->clips[(size_t)index];
                return fadeHandle(clipBounds(lane, clip), clip, side).getCentre().roundToInt();
            }
    return {};
}

void LayerTimeline::removeSelectedKey()
{
    const auto clip = context.project.findClip(selectedKey.clipId);
    bool there = false;
    for (const auto& track : TimingProject::clipKeys(clip))
        for (const auto& key : track.keys)
            there = there || std::abs(key.time - selectedKey.time) < 0.01;
    if (there)
    {
        context.project.beginTransaction("Remove a keyframe");
        context.project.removeKeysAt(selectedKey.clipId, selectedKey.time);
        context.notice("Keyframe removed");
    }
    selectedKey = {};
    repaint();
}

bool LayerTimeline::keyMarkAt(juce::Point<int> point, KeyMark& found) const
{
    for (const auto& lane : lanes)
        if (laneBounds(lane).contains(point))
            if (const auto* view = layerView(lane.layerId))
                for (const auto& clip : view->clips)
                    for (const auto& mark : keyMarks(lane, clip))
                        if (mark.at.getDistanceFrom(point.toFloat()) <= 6.0f)
                        {
                            found = mark;
                            return true;
                        }
    return false;
}

juce::Point<int> LayerTimeline::keyMarkPoint(const juce::String& clipId, double time) const
{
    for (const auto& lane : lanes)
        if (const auto* view = layerView(lane.layerId))
            if (const int index = view->clipIndex(clipId); index >= 0)
                for (const auto& mark : keyMarks(lane, view->clips[(size_t)index]))
                    if (std::abs(mark.time - time) < 0.01) return mark.at.roundToInt();
    return {};
}

const ClipView* LayerTimeline::volumeLineAt(juce::Point<int> point) const
{
    int edge = 0;
    const Lane* lane = nullptr;
    const auto* clip = clipAt(point, &edge, &lane);
    if (clip == nullptr || lane == nullptr || lane->kind != LayerKind::audio || edge != 0) return nullptr;
    const auto wave = waveArea(clipBounds(*lane, *clip));
    if (wave.getHeight() < 6.0f) return nullptr;
    return std::abs((float)point.y - volumeLineY(wave, clip->gain)) <= 4.0f ? clip : nullptr;
}

void LayerTimeline::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::none) return;
    if (!dragMoved && e.getDistanceFromDragStart() < 3) return;
    dragMoved = true;
    const auto pos = e.getPosition();
    const double time = xToTime((float)pos.x);
    // Near the ends, the view scrolls along.
    const auto area = lanesArea();
    if (drag != Drag::layer && drag != Drag::volume && drag != Drag::laneHeight && drag != Drag::songVolume)
    {
        const double visible = (double)area.getWidth() / pixelsPerSecond;
        if (pos.x > area.getRight() - 12) setViewStart(viewStart + visible * 0.02);
        else if (pos.x < area.getX() + 12 && viewStart > 0.0) setViewStart(viewStart - visible * 0.02);
    }
    switch (drag)
    {
        case Drag::scrub:
            context.seek(snapPlayhead(time, !e.mods.isAltDown()));
            repaint();
            break;
        case Drag::laneHeight:
        {
            const int height = juce::jlimit(minimumLaneHeight, maximumLaneHeight, resizeFrom + resizeSign * e.getDistanceFromDragStartY());
            context.project.setLayerHeight(resizeLayer, height);
            // Its bottom stays where it was on screen (the tracks above move,
            // or scroll), so its top edge follows the pointer.
            refresh();
            for (const auto& lane : lanes)
                if (lane.layerId == resizeLayer)
                {
                    scrollY = juce::jlimit(0, juce::jmax(0, lanesHeight - lanesArea().getHeight()), lane.top + lane.height - resizeBottomFrom);
                    updateScrollBars();
                    repaint();
                }
            break;
        }
        case Drag::songVolume:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture("Song volume");
                gestureOpen = true;
            }
            const float speed = e.mods.isShiftDown() ? 0.1f : 1.0f;
            float gain = songVolumeFrom + (float)(volumeFromY - pos.y) / juce::jmax(6.0f, songWave().getHeight()) * maximumGain * speed;
            if (!e.mods.isAltDown() && std::abs(gain - 1.0f) < 0.05f) gain = 1.0f;
            context.project.setSetting("songGain", juce::roundToInt(juce::jlimit(0.0f, maximumGain, gain) * 100.0f) / 100.0f, true);
            repaint();
            break;
        }
        case Drag::fade:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture(fadeSide < 0 ? "Fade in" : "Fade out");
                gestureOpen = true;
            }
            const auto tree = context.project.findClip(fadeClip);
            const double other = (double)tree.getProperty(fadeSide < 0 ? TimingIds::fadeOut : TimingIds::fadeIn, 0.0);
            const double room = juce::jmax(0.0, fadeClipEnd - fadeClipStart - other);
            // (From where it was taken: the handle sits a little inside the corner.)
            double length = fadeFrom + (fadeSide < 0 ? time - fadeDownTime : fadeDownTime - time);
            length = juce::jlimit(0.0, room, length);
            if (length * pixelsPerSecond < 3.0) length = 0.0; // (Dragged back to the corner: none.)
            context.project.setClipProperty(fadeClip, fadeSide < 0 ? TimingIds::fadeIn : TimingIds::fadeOut, length);
            repaint();
            break;
        }
        case Drag::keyframe:
        {
            if (selectedKey.clipId.isEmpty()) break;
            if (!gestureOpen)
            {
                context.project.beginGesture("Move a keyframe");
                gestureOpen = true;
                // The keys it moves, held on to: it passes over others on the
                // way (they stay), and replaces only one where it is let go.
                draggedKeys = context.project.keysAt(selectedKey.clipId, selectedKey.time);
            }
            // Snapped as clips are (the playhead, edges, beats; Alt: freely), within its clip.
            const double wanted = keyClipStart + keyDragFrom + (time - keyDragDownTime);
            const double at = snap(wanted, { selectedKey.clipId }, !e.mods.isAltDown());
            const double local = juce::jlimit(0.0, juce::jmax(0.0, keyClipLength), at - keyClipStart);
            if (std::abs(local - selectedKey.time) > 1.0e-6)
            {
                context.project.moveKeys(draggedKeys, local, false);
                selectedKey.time = local;
                repaint();
            }
            break;
        }
        case Drag::songEnd:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture("Song length");
                gestureOpen = true;
                takeSnapTargets({}, -1, true);
            }
            auto* app = context.host();
            const double full = app != nullptr ? app->getAudioLength() : 0.0;
            const double at = juce::jlimit(0.25, juce::jmax(0.25, full), snap(time, {}, !e.mods.isAltDown()));
            context.project.setSetting("songEnd", at >= full - 0.02 ? -1.0 : at, true);
            repaint();
            break;
        }
        case Drag::marquee:
        {
            if (songSelected) selectSong(false); // (A rectangle dragged from the song: clips, not the song.)
            // Near the top or bottom, the lanes scroll along.
            if (pos.y > area.getBottom() - 12) vertical.setCurrentRangeStart(scrollY + 8);
            else if (pos.y < area.getY() + 12 && scrollY > 0) vertical.setCurrentRangeStart(juce::jmax(0, scrollY - 8));
            marqueeToTime = juce::jmax(0.0, time);
            marqueeToY = juce::jlimit(0, juce::jmax(0, lanesHeight), pos.y - area.getY() + scrollY);
            updateMarquee();
            repaint();
            break;
        }
        case Drag::volume:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture("Clip volume");
                gestureOpen = true;
            }
            float height = 30.0f;
            for (const auto& laneNow : lanes)
                if (const auto* view = layerView(laneNow.layerId))
                    if (const int index = view->clipIndex(volumeClip); index >= 0)
                        height = juce::jmax(6.0f, waveArea(clipBounds(laneNow, view->clips[(size_t)index])).getHeight());
            // The line stays under the pointer (Shift: a tenth as fast, for fine steps).
            const float speed = e.mods.isShiftDown() ? 0.1f : 1.0f;
            float gain = volumeAtStart + (float)(volumeFromY - pos.y) / height * maximumGain * speed;
            if (!e.mods.isAltDown() && std::abs(gain - 1.0f) < 0.05f) gain = 1.0f; // It catches at 100%.
            gain = juce::jlimit(0.0f, maximumGain, gain);
            context.project.setClipProperty(volumeClip, TimingIds::gain, juce::roundToInt(gain * 100.0f) / 100.0f);
            repaint();
            break;
        }
        case Drag::transitionEdge:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture("Transition length");
                gestureOpen = true;
            }
            double length = transitionAtCut ? 2.0 * std::abs(time - transitionAnchor)
                          : transitionEdge > 0 ? time - transitionAnchor : transitionAnchor - time;
            // Snapped to the playhead, the clips' edges and the drops, as the clips are.
            const double edgeTime = transitionAtCut ? transitionAnchor + transitionEdge * length * 0.5
                                                    : transitionAnchor + transitionEdge * length;
            const double snappedEdge = snap(edgeTime, {}, !e.mods.isAltDown());
            if (snappedTo >= 0.0)
                length = transitionAtCut ? 2.0 * std::abs(snappedEdge - transitionAnchor) : std::abs(snappedEdge - transitionAnchor);
            // It stops at its clips' bounds (a snap past them does not count).
            const double longest = juce::jmax(0.04, transitionLimit);
            if (length > longest)
            {
                length = longest;
                snappedTo = -1.0;
            }
            context.project.setTransitionProperty(dragTransition, TimingIds::duration, juce::jlimit(0.04, longest, length));
            repaint();
            break;
        }
        case Drag::move:
        case Drag::trimStart:
        case Drag::trimEnd:
            if (!gestureOpen)
            {
                context.project.beginGesture(drag == Drag::move ? "Move clips" : warping ? "Stretch a clip" : "Trim a clip");
                gestureOpen = true;
                juce::StringArray dragged;
                for (const auto& m : moving) dragged.add(m.clipId);
                for (const auto& b : buried) dragged.add(b.clipId);
                takeSnapTargets(dragged);
                // (In the same undo step: the lyric ends as they showed.)
                for (const auto& pin : lyricPins) context.project.setClipTiming(pin.clipId, pin.start, pin.end);
                lyricPins.clear();
            }
            if (drag == Drag::move) dragMove(time, pos.y, !e.mods.isAltDown());
            else if (warping) dragWarp(time, !e.mods.isAltDown());
            else dragTrim(time, !e.mods.isAltDown());
            break;
        case Drag::layer:
        {
            // Between which lanes it would go.
            const int inLanes = pos.y - area.getY() + scrollY;
            int target = (int)lanes.size();
            for (size_t i = 0; i < lanes.size(); ++i)
                if (inLanes < lanes[i].top + lanes[i].height / 2) { target = (int)i; break; }
            if (target != layerTarget)
            {
                layerTarget = target;
                repaint();
            }
            break;
        }
        case Drag::drop:
        {
            if (!gestureOpen)
            {
                context.project.beginGesture("Move a drop");
                gestureOpen = true;
                takeSnapTargets({}, dragDrop);
            }
            auto drops = context.project.getDrops();
            if (dragDrop < 0 || dragDrop >= (int)drops.size()) break;
            const int kind = drops[(size_t)dragDrop].kind;
            const double moved = snap(juce::jmax(0.0, time), {}, !e.mods.isAltDown());
            drops[(size_t)dragDrop].time = moved;
            context.project.setDrops(drops);
            // (They are kept in time order: find it again.)
            const auto sorted = context.project.getDrops();
            for (size_t i = 0; i < sorted.size(); ++i)
                if (sorted[i].kind == kind && std::abs(sorted[i].time - moved) < 1.0e-9) dragDrop = (int)i;
            break;
        }
        case Drag::pan:
        case Drag::none:
        default:
            break;
    }
}

void LayerTimeline::dragMove(double mouseTime, int y, bool snapping)
{
    const auto primary = std::find_if(moving.begin(), moving.end(), [this](const Moving& m) { return m.clipId == dragClip; });
    if (primary == moving.end()) return;
    // Up or down onto another track of their kind: the clips go onto it.
    // Clips on several tracks move by as many tracks each (all of them, or
    // none: each must land on a track of its own kind).
    if (const int index = laneAt(y); index >= 0)
    {
        const auto laneIndexOf = [this](const juce::String& layerId)
        {
            for (size_t i = 0; i < lanes.size(); ++i)
                if (lanes[i].layerId == layerId) return (int)i;
            return -1;
        };
        const int fromIndex = laneIndexOf(dragLayer);
        if (lanes[(size_t)index].layerId != dragLayer && fromIndex >= 0)
        {
            // The clips going, by the track each is on now.
            std::map<juce::String, juce::StringArray> byLayer;
            const auto add = [this, &byLayer](const juce::String& clipId)
            {
                if (const auto clip = context.project.findClip(clipId); clip.isValid())
                    byLayer[clip.getParent()[TimingIds::id].toString()].addIfNotAlreadyThere(clipId);
            };
            for (const auto& m : moving)
                if (!m.follower) add(m.clipId);
            for (const auto& b : buried) add(b.clipId); // (Buried under them: they go too.)
            const int offset = index - fromIndex;
            std::vector<std::pair<juce::StringArray, juce::String>> plan;
            bool fits = true;
            for (const auto& [layerId, ids] : byLayer)
            {
                const int target = laneIndexOf(layerId) + offset;
                const auto from = context.project.findLayer(layerId);
                if (target < 0 || target >= (int)lanes.size() || !from.isValid() || lanes[(size_t)target].kind != TimingProject::kindOf(from))
                {
                    fits = false;
                    break;
                }
                plan.emplace_back(ids, lanes[(size_t)target].layerId);
            }
            if (fits && !plan.empty())
            {
                juce::StringArray going;
                for (const auto& [ids, target] : plan) going.addArray(ids);
                // Leaving their own tracks for the first time: the transitions
                // touching them, as they are, in case the drag ends back there.
                if (!transitionsKept)
                {
                    transitionsKept = true;
                    const auto transitions = context.project.getTransitions();
                    for (int i = 0; i < transitions.getNumChildren(); ++i)
                    {
                        const auto transition = transitions.getChild(i);
                        if (going.contains(transition[TimingIds::from].toString()) || going.contains(transition[TimingIds::to].toString()))
                            leftTransitions.emplace_back(i, transition.createCopy());
                    }
                }
                // Each track's clips together, so the transitions between them go with them.
                for (const auto& [ids, target] : plan) context.project.moveClipsToLayer(ids, target);
                if (const auto clip = context.project.findClip(dragClip); clip.isValid())
                    dragLayer = clip.getParent()[TimingIds::id].toString();
            }
        }
    }
    juce::StringArray ids;
    double earliest = primary->start;
    for (const auto& m : moving)
    {
        ids.add(m.clipId);
        earliest = juce::jmin(earliest, m.start);
    }
    double start = snap(mouseTime - grabOffset, ids, snapping);
    double delta = start - primary->start;
    delta = juce::jmax(delta, -earliest); // None before 0.
    for (const auto& m : moving)
        context.project.setClipTiming(m.clipId, m.start + delta, m.endSet ? m.end + delta : -1.0);
    // (A clip buried under them stays under them.)
    for (const auto& b : buried) context.project.setClipTiming(b.clipId, juce::jmax(0.0, b.start + delta), b.end >= 0.0 ? b.end + delta : -1.0);
    repaint();
}

LayerTimeline::Moving LayerTimeline::movingFrom(const ClipView& view, bool media, bool follower)
{
    Moving m;
    m.clipId = view.id;
    m.start = view.start;
    m.end = view.end;
    m.endSet = view.endSet;
    m.follower = follower;
    m.media = media;
    m.in = view.in;
    m.speed = view.speed;
    m.out = view.out;
    m.loops = view.loop;
    m.keys = view.keys;
    return m;
}

void LayerTimeline::dragWarp(double mouseTime, bool snapping)
{
    const auto primary = std::find_if(moving.begin(), moving.end(), [this](const Moving& m) { return m.clipId == dragClip; });
    if (primary == moving.end()) return;
    juce::StringArray ids;
    for (const auto& m : moving) ids.add(m.clipId);
    const double edge = snap(mouseTime - grabOffset, ids, snapping);
    const bool atEnd = drag == Drag::trimEnd;
    const double oldLength = juce::jmax(0.01, primary->end - primary->start);
    // How much longer (or shorter) it gets: the same share for its linked
    // clips, within the speeds each can take (a twentieth to sixteen times).
    double factor = (atEnd ? edge - primary->start : primary->end - edge) / oldLength;
    for (const auto& m : moving)
    {
        if (!m.media) continue;
        const double length = juce::jmax(0.01, m.end - m.start);
        factor = juce::jlimit(juce::jmax(m.speed / 16.0, 0.05 / length), m.speed / 0.05, factor);
        if (!atEnd) factor = juce::jmin(factor, m.end / length); // Not before 0.
    }
    for (const auto& m : moving)
    {
        const double length = juce::jmax(0.01, m.end - m.start);
        const double newLength = length * factor;
        if (m.media)
            context.project.setClipProperty(m.clipId, TimingIds::speed, juce::jlimit(0.05, 16.0, m.speed / factor));
        // Its end set, so the stretch of the file it shows stays the same.
        if (atEnd) context.project.setClipTiming(m.clipId, m.start, m.start + newLength);
        else context.project.setClipTiming(m.clipId, juce::jmax(0.0, m.end - newLength), m.end);
        // Its keyframes stretch with it, so each stays on the frame it was
        // on. (Fades are lengths at its edges: they stay as long.)
        if (!m.keys.empty()) context.project.retimeClipKeys(m.clipId, m.keys, 0.0, factor);
    }
    runOverFollowing();
    warpLabel = juce::String(primary->speed / factor, 2) + "x";
    repaint();
}

void LayerTimeline::dragTrim(double mouseTime, bool snapping)
{
    const auto primary = std::find_if(moving.begin(), moving.end(), [this](const Moving& m) { return m.clipId == dragClip; });
    if (primary == moving.end()) return;
    juce::StringArray ids;
    for (const auto& m : moving) ids.add(m.clipId);
    double edge = snap(mouseTime - grabOffset, ids, snapping);
    // The clip and its linked partners keep their edges together: the edge
    // goes no further than any of them can take it.
    if (drag == Drag::trimStart)
    {
        // The start's edge moves over the file: earlier, more of what comes
        // before it in the file shows (a subdivided piece reveals the end of
        // the piece before it); not past the file's beginning.
        double delta = edge - primary->start;
        for (const auto& m : moving)
        {
            delta = juce::jlimit(-m.start, juce::jmax(-m.start, m.end - 0.05 - m.start), delta);
            if (m.media) delta = juce::jmax(delta, -m.in / juce::jmax(0.01, m.speed));
        }
        for (const auto& m : moving)
        {
            if (m.media) context.project.setClipProperty(m.clipId, TimingIds::in, juce::jmax(0.0, m.in + delta * m.speed));
            context.project.setClipTiming(m.clipId, m.start + delta, m.endSet ? m.end : -1.0);
            // The picture stays where it was in time, so its keyframes (from
            // its start) do too: earlier by as much as it now starts later.
            // Those it is trimmed past go, the value at its new start becoming
            // its first. (A lyric's keys are its own animation, from its
            // start: they move with it. Fades stay at the edges.)
            if (m.media && !m.keys.empty()) context.project.retimeClipKeys(m.clipId, m.keys, delta, 1.0);
        }
        // (A clip buried under it stays under it.)
        for (const auto& b : buried) context.project.setClipTiming(b.clipId, juce::jmax(0.0, b.start + delta), b.end);
        // Earlier than the clip before it ends: it runs over it.
        runOverFollowing();
    }
    else
    {
        double delta = edge - primary->end;
        for (const auto& m : moving) delta = juce::jmax(delta, m.start + 0.05 - m.end);
        for (const auto& m : moving)
        {
            context.project.setClipTiming(m.clipId, m.start, m.end + delta);
            // Longer than its stretch of the file: it plays on into the file
            // (its out point moves on, as far as the file goes), rather than
            // holding its last frame. Shorter, its out point stays.
            if (m.media && !m.loops && m.out >= 0.0)
            {
                const double duration = TimingProject::mediaInfo(context.mediaOf(context.project.findClip(m.clipId))).duration;
                const double wanted = m.in + (m.end + delta - m.start) * m.speed;
                const double out = juce::jmax(m.out, duration > 0.0 ? juce::jmin(duration, wanted) : wanted);
                if (std::abs(out - (double)context.project.findClip(m.clipId).getProperty(TimingIds::out, -1.0)) > 1.0e-6)
                    context.project.setClipProperty(m.clipId, TimingIds::out, duration > 0.0 && out >= duration - 1.0e-3 ? -1.0 : out);
            }
        }
        // Later than the clip after it starts: it runs over it.
        runOverFollowing();
    }
    repaint();
}

void LayerTimeline::overwriteCovered()
{
    // A clip dragged to start exactly where another on its track starts
    // hides it (one of two clips starting together shows for no time), so
    // that one is overwritten, as video editors do: a script's clip leaves
    // the timeline (it stays in its script), any other goes. Then it can
    // never surface again when the clip over it moves.
    juce::StringArray dragged, covered;
    for (const auto& m : moving) dragged.add(m.clipId);
    for (const auto& m : moving)
    {
        const auto clip = context.project.findClip(m.clipId);
        if (!clip.isValid()) continue;
        const double start = (double)clip.getProperty(TimingIds::start, -1.0);
        if (start < 0.0) continue;
        for (const auto& other : clip.getParent())
        {
            const auto otherId = other[TimingIds::id].toString();
            if (dragged.contains(otherId) || covered.contains(otherId)) continue;
            if (std::abs((double)other.getProperty(TimingIds::start, -1.0) - start) < 1.0e-6) covered.add(otherId);
        }
    }
    for (const auto& clipId : covered)
    {
        const auto clip = context.project.findClip(clipId);
        if (!clip.isValid()) continue;
        if (TimingProject::inScript(clip)) context.project.setClipTiming(clipId, -1.0);
        else context.project.removeClip(clipId);
    }
    buried.clear();
    if (!covered.isEmpty())
    {
        context.pruneSelection();
        context.notice(covered.size() == 1 ? juce::String("Overwrote the clip it now starts on (still in its script; Undo brings it back)")
                                           : "Overwrote " + juce::String(covered.size()) + " clips it now starts on (Undo brings them back)");
    }
}

void LayerTimeline::endGesture()
{
    if (!gestureOpen) return;
    gestureOpen = false;
    context.project.endGesture();
}

void LayerTimeline::selectSong(bool selected)
{
    if (selected) context.clearSelection();
    if (songSelected == selected) return;
    songSelected = selected;
    repaint();
}

void LayerTimeline::showSongMenu(bool onWave)
{
    auto* app = context.host();
    const bool hasSong = app != nullptr && app->hasAudio();
    juce::PopupMenu menu;
    menu.addItem(1, hasSong ? "Replace the song..." : "Choose the song...");
    menu.addItem(2, "Remove the song", hasSong);
    menu.addSeparator();
    menu.addItem(3, "Find the tempo again", hasSong && !app->isDetectingTempo());
    if (onWave) menu.addItem(4, "Bar 1 starts at the playhead", hasSong && app->getTempo() > 0.0);
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int choice)
    {
        if (safe != nullptr) safe->songMenuChosen(choice);
    });
}

void LayerTimeline::songMenuChosen(int choice)
{
    if (choice == 1 && onChooseSong) onChooseSong();
    if (choice == 2 && onRemoveSong)
    {
        selectSong(false);
        onRemoveSong();
    }
    auto* host = context.host();
    if (host == nullptr) return;
    if (choice == 3)
    {
        host->detectTempo();
        context.notice("Finding the song's tempo...");
    }
    if (choice == 4)
    {
        // Where the playhead is (not where the menu was opened).
        const double at = juce::jmax(0.0, context.getPlayhead());
        host->setBeatOffset(at);
        context.notice("Bar 1 now starts at " + TimingUI::clock(at, true));
        repaint();
    }
}

void LayerTimeline::mouseUp(const juce::MouseEvent& e)
{
    const auto wasDrag = drag;
    // A click on the song's waveform (no rectangle dragged): the song selected.
    if (wasDrag == Drag::marquee && marqueeFromSong && !dragMoved && context.host() != nullptr && context.host()->hasAudio())
        selectSong(true);
    marqueeFromSong = false;
    drag = Drag::none;
    // A keyframe let go on another of its settings' keys: that one is
    // replaced (only now; those it passed over stay).
    if (wasDrag == Drag::keyframe && gestureOpen) context.project.moveKeys(draggedKeys, selectedKey.time, true);
    draggedKeys.clear();
    // Clips dragged onto another track and back onto their own: the
    // transitions they shared with the clips there come back.
    if (wasDrag == Drag::move && gestureOpen && transitionsKept && dragLayer == dragFromLayer)
        for (const auto& [index, copy] : leftTransitions) context.project.restoreTransition(copy, index);
    leftTransitions.clear();
    transitionsKept = false;
    // Moved or trimmed onto another clip's start: that one is overwritten
    // (in the same undo step).
    // Its end (or start) run over clips after (or before) it: those it covers
    // whole are overwritten (in the same undo step).
    if ((wasDrag == Drag::trimEnd || wasDrag == Drag::trimStart) && gestureOpen) overwriteOverrun();
    overrun.clear();
    if ((wasDrag == Drag::move || wasDrag == Drag::trimStart) && gestureOpen) overwriteCovered();
    endGesture();
    snappedTo = -1.0;
    snapTargetsTaken = false;
    snapTargets.clear();
    if (wasDrag == Drag::layer && dragMoved && layerTarget >= 0)
    {
        const int from = (int)std::distance(lanes.begin(), std::find_if(lanes.begin(), lanes.end(),
                                                                        [this](const Lane& lane) { return lane.layerId == dragLayer; }));
        if (from < (int)lanes.size())
        {
            const int display = layerTarget > from ? layerTarget - 1 : layerTarget;
            const int count = (int)lanes.size();
            if (display != from)
            {
                context.project.beginTransaction("Reorder layers");
                context.project.moveLayer(dragLayer, count - 1 - display);
            }
        }
    }
    // A click (no drag) on the paste target's name: no paste target.
    if (wasDrag == Drag::layer && !dragMoved && wasPasteLayer)
    {
        context.setPasteLayer({});
        context.notice("Pasting each clip onto its own track");
    }
    wasPasteLayer = false;
    // A click (no drag) on one of several selected clips: that one alone
    // (Option too: only Command adds, Shift a range).
    if (wasDrag == Drag::move && !dragMoved && !e.mods.isCommandDown() && !e.mods.isShiftDown() && context.getSelectedClips().size() > 1)
        context.selectClips({ dragClip });
    // Command-clicked on an edge without dragging: added to the selection (or taken out).
    if (warping && !dragMoved && warpClick.isNotEmpty()) context.clickClip(warpClick, e.mods);
    // Stretched by its edge: the clip selected.
    if (warping && dragMoved && warpClick.isNotEmpty() && !context.isSelected(warpClick)) context.selectClips({ warpClick });
    warpClick.clear();
    layerTarget = -1;
    dragMoved = false;
    warping = false;
    warpLabel.clear();
    repaint();
}

void LayerTimeline::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    if (namesArea().contains(pos))
    {
        // A track's edge: its usual height again.
        if (int sign = 1; laneEdgeAt(pos.y, sign) >= 0)
        {
            context.project.setLayerHeight(lanes[(size_t)laneEdgeAt(pos.y, sign)].layerId, 0);
            return;
        }
        if (const int index = laneAt(pos.y); index >= 0 && pos.x < nameWidth - 60) // (Not on its solo button or eye.)
            startRename(lanes[(size_t)index].layerId);
        return;
    }
    // A fade handle: no fade.
    juce::String fadeId;
    if (int side = 0; fadeHandleAt(pos, fadeId, side))
    {
        context.project.beginTransaction(side < 0 ? "No fade in" : "No fade out");
        context.project.setClipProperty(fadeId, side < 0 ? TimingIds::fadeIn : TimingIds::fadeOut, 0.0);
        return;
    }
    // A volume line: back to 100%.
    if (songLineAt(pos))
    {
        context.project.beginTransaction("Song volume");
        context.project.setSetting("songGain", 1.0f, true);
        return;
    }
    if (const auto* line = volumeLineAt(pos))
    {
        context.project.beginTransaction("Clip volume");
        context.project.setClipProperty(line->id, TimingIds::gain, 1.0f);
        return;
    }
    int edge = 0;
    if (const auto* clip = clipAt(pos, &edge))
    {
        if (edge > 0 && clip->endSet)
        {
            context.project.beginTransaction("End where the next clip starts");
            context.project.setClipTiming(clip->id, clip->start, -1.0);
        }
        // (Elsewhere a double-click does nothing more than its click: it never moves the playhead.)
    }
}

void LayerTimeline::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        const double factor = std::pow(2.0, -(double)wheel.deltaY * 2.0); // Scrolling down zooms out, up zooms in.
       #if JUCE_WINDOWS
        zoomAround(factor, e.position.x); // Around the pointer, as Windows editors zoom.
       #else
        zoomBy(factor);
       #endif
        return;
    }
    const auto area = lanesArea();
    const bool sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) || e.mods.isShiftDown();
    // Over the lanes or the tracks' names: up and down through the tracks.
    if (!sideways && lanesHeight > area.getHeight() && (area.contains(e.getPosition()) || namesArea().contains(e.getPosition())))
    {
        scrollY = juce::jlimit(0, lanesHeight - area.getHeight(), scrollY - juce::roundToInt(wheel.deltaY * 80.0f));
        updateScrollBars();
        repaint();
        return;
    }
    const float delta = sideways ? (std::abs(wheel.deltaX) > 0.0f ? wheel.deltaX : wheel.deltaY) : wheel.deltaY;
    setViewStart(viewStart - (double)delta * 200.0 / pixelsPerSecond);
}

void LayerTimeline::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
   #if JUCE_WINDOWS
    zoomAround(scaleFactor, e.position.x); // Around the pointer, as Windows editors zoom.
   #else
    juce::ignoreUnused(e);
    zoomBy(scaleFactor);
   #endif
}

bool LayerTimeline::keyPressed(const juce::KeyPress& key)
{
    const auto command = juce::ModifierKeys::commandModifier;
    // Delete or Backspace, alone or with Shift (ripple). (KeyPress == a key
    // code matches only with no modifier held.)
    const auto deleteMods = key.getModifiers().withoutMouseButtons();
    const bool rippleKey = deleteMods == juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
    if ((key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey))
        && (!deleteMods.isAnyModifierKeyDown() || rippleKey))
    {
        if (selectedKey.clipId.isNotEmpty())
        {
            removeSelectedKey();
            return true;
        }
        if (const auto transition = context.getSelectedTransition(); transition.isNotEmpty())
        {
            context.project.beginTransaction("Remove a transition");
            context.project.removeTransition(transition);
            context.pruneSelection();
            return true;
        }
        if (context.getSelectedClips().isEmpty()) return false;
        if (timingArmed) clearSelectedTiming();
        else removeSelected(rippleKey); // Shift: the clips after them close the gap.
        return true;
    }
    if (key == juce::KeyPress('=', command, 0) || key == juce::KeyPress('+', command, 0))
    {
        zoomBy(1.6);
        return true;
    }
    if (key == juce::KeyPress('-', command, 0))
    {
        zoomBy(1.0 / 1.6);
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        selectedKey = {};
        context.clearSelection();
        context.setPasteLayer({});
        return true;
    }
    return false;
}

// --- Dragged in ------------------------------------------------------------------------------------------------

bool LayerTimeline::isInterestedInDragSource(const SourceDetails& details)
{
    return TimingUI::dragged(details.description, "transition").isNotEmpty()
        || context.project.findClip(TimingUI::dragged(details.description, "clip")).isValid();
}

void LayerTimeline::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }

void LayerTimeline::itemDragMove(const SourceDetails& details)
{
    const auto pos = details.localPosition;
    transitionTarget = {};
    dropLayer.clear();
    dropTime = -1.0;
    if (TimingUI::dragged(details.description, "transition").isNotEmpty())
        transitionTarget = meetingNear(pos);
    else if (const int index = laneAt(pos.y); index >= 0)
    {
        const auto& lane = lanes[(size_t)index];
        const auto clipId = TimingUI::dragged(details.description, "clip");
        const auto clip = context.project.findClip(clipId);
        const bool fits = clip.isValid() && clip.getParent()[id].toString() == lane.layerId;
        if (fits)
        {
            dropLayer = lane.layerId;
            dropTime = snap(juce::jmax(0.0, xToTime((float)pos.x)), { clipId }, true);
            snappedTo = -1.0;
        }
    }
    repaint();
}

void LayerTimeline::itemDragExit(const SourceDetails&)
{
    transitionTarget = {};
    dropLayer.clear();
    dropTime = -1.0;
    repaint();
}

void LayerTimeline::itemDropped(const SourceDetails& details)
{
    itemDragMove(details);
    const auto target = transitionTarget;
    const auto layerId = dropLayer;
    const double time = dropTime;
    itemDragExit(details);

    if (const auto kindName = TimingUI::dragged(details.description, "transition"); kindName.isNotEmpty())
    {
        if (!target.valid)
        {
            context.notice("Drop a transition on the cut between two clips that touch, or on a clip's first or last moment (at a cut, a little into a clip: that clip's own)");
            return;
        }
        const auto kind = TimingNames::transitionKind(kindName);
        context.project.beginTransaction("Add a " + TimingNames::transitionTitle(kind) + " transition");
        const auto transitionId = context.project.addTransition(target.layerId, target.from, target.to, kind, 0.6);
        context.selectTransition(transitionId);
        if (context.showClipTab) context.showClipTab(2); // (Transitions.)
        const auto name = [this](const juce::String& clipId)
        {
            return clipId.isEmpty() ? juce::String("nothing") : "\"" + context.clipName(context.project.findClip(clipId)) + "\"";
        };
        context.notice(TimingNames::transitionTitle(kind) + " from " + name(target.from) + " to " + name(target.to));
        return;
    }
    if (layerId.isEmpty() || time < 0.0) return;
    if (const auto clipId = TimingUI::dragged(details.description, "clip"); clipId.isNotEmpty())
    {
        const auto clip = context.project.findClip(clipId);
        if (!clip.isValid()) return;
        context.project.beginTransaction("Time a clip at " + TimingUI::clock(time));
        const bool endSet = (bool)clip[TimingIds::endSet];
        const double length = (double)clip[TimingIds::end] - (double)clip[TimingIds::start];
        context.project.setClipTiming(clipId, time, endSet && length > 0.0 ? time + length : -1.0);
        context.selectClips({ clipId });
    }
}

bool LayerTimeline::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (VideoReader::isVideoFile(juce::File(path))) return true;
    return false;
}

void LayerTimeline::fileDragMove(const juce::StringArray&, int x, int y)
{
    dropLayer.clear();
    dropTime = -1.0;
    if (const int index = laneAt(y); index >= 0 && lanes[(size_t)index].kind == LayerKind::video)
    {
        dropLayer = lanes[(size_t)index].layerId;
        dropTime = snap(juce::jmax(0.0, xToTime((float)x)), {}, true);
        snappedTo = -1.0;
    }
    repaint();
}

void LayerTimeline::fileDragExit(const juce::StringArray&)
{
    dropLayer.clear();
    dropTime = -1.0;
    repaint();
}

void LayerTimeline::filesDropped(const juce::StringArray& files, int x, int y)
{
    fileDragMove(files, x, y);
    const auto layerId = dropLayer;
    const double time = dropTime;
    fileDragExit(files);
    juce::Array<juce::File> videos;
    for (const auto& path : files)
        if (VideoReader::isVideoFile(juce::File(path))) videos.add(juce::File(path));
    if (context.importVideos) context.importVideos(videos, layerId, -1, layerId.isNotEmpty() ? time : -1.0);
}

// --- Menus and edits ---------------------------------------------------------------------------------------

void LayerTimeline::removeSelected(bool ripple)
{
    // The clips chosen (not those that came along linked: a cut-out's clip stays).
    const auto selected = context.getChosenClips();
    if (selected.isEmpty()) return;
    context.project.beginTransaction(selected.size() == 1 ? (ripple ? "Ripple delete a clip" : "Remove a clip")
                                                          : (ripple ? "Ripple delete clips" : "Remove clips"));
    // Ripple (Shift-Delete): where each timed clip started, on its track.
    std::vector<std::pair<juce::String, double>> gaps;
    if (ripple)
        for (const auto& clipId : selected)
            if (const auto clip = context.project.findClip(clipId); clip.isValid())
                if (const double s = (double)clip.getProperty(TimingIds::start, -1.0); s >= 0.0)
                    gaps.push_back({ clip.getParent()[TimingIds::id].toString(), s });
    // A script's clips (a media script's videos, a lyric script's lines) only
    // leave the timeline: they stay in their script, untimed, to be timed
    // again or dragged back onto the timeline. Cut-outs and audio clips,
    // which are in no script, go.
    int untimed = 0, removed = 0;
    for (const auto& clipId : selected)
    {
        const auto clip = context.project.findClip(clipId);
        if (!clip.isValid()) continue;
        if (TimingProject::inScript(clip))
        {
            context.project.setClipTiming(clipId, -1.0);
            ++untimed;
        }
        else
        {
            context.project.removeClip(clipId);
            ++removed;
        }
    }
    // The latest gap first, so each closes on clips already in place.
    std::sort(gaps.begin(), gaps.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    int closed = 0;
    for (const auto& [layerId, at] : gaps) closed += context.project.closeGap(layerId, at) > 0 ? 1 : 0;
    // What still shows selected on the timeline (a linked clip that came
    // along, a cut-out's source) is selected on its own now: Delete again
    // takes it, without selecting it again first.
    juce::StringArray left;
    for (const auto& clipId : context.getSelectedClips())
        if (!selected.contains(clipId))
            if (const auto clip = context.project.findClip(clipId); clip.isValid() && (double)clip.getProperty(TimingIds::start, -1.0) >= 0.0)
                left.add(clipId);
    context.selectExactly(left);
    if (removed == 0)
        context.notice(untimed == 1 ? juce::String("Taken off the timeline: it is still in its script (drag it back, or time it again)")
                                    : "Took " + juce::String(untimed) + " clips off the timeline: they are still in their scripts");
    else
        context.notice(untimed > 0 ? "Took " + juce::String(untimed) + " off the timeline (still in their scripts), removed " + juce::String(removed)
                                   : removed == 1 ? juce::String("Removed the clip (Undo brings it back)")
                                                  : "Removed " + juce::String(removed) + " clips (Undo brings them back)");
}

void LayerTimeline::clearSelectedTiming()
{
    // The clips chosen (as Delete takes: not those that came along linked),
    // but only a script's: a cut-out or an audio clip, in no script, could
    // never be seen or timed again once untimed.
    juce::StringArray selected;
    for (const auto& clipId : context.getChosenClips())
        if (TimingProject::inScript(context.project.findClip(clipId))) selected.add(clipId);
    if (selected.isEmpty())
    {
        if (!context.getChosenClips().isEmpty())
            context.notice("Cut-outs and audio clips keep their timing (they are in no script): stop timing, then Delete removes them");
        return;
    }
    context.project.beginTransaction("Clear timing");
    for (const auto& clipId : selected) context.project.setClipTiming(clipId, -1.0);
    context.notice(selected.size() == 1 ? juce::String("Cleared its timing: it is the next to time")
                                        : "Cleared the timing of " + juce::String(selected.size()) + " clips");
}

void LayerTimeline::showClipMenu(const juce::String& clipId)
{
    const auto clip = context.project.findClip(clipId);
    if (!clip.isValid()) return;
    const auto kind = TimingProject::kindOf(clip.getParent());
    const int count = context.getSelectedClips().size();
    juce::PopupMenu menu;
    menu.addSectionHeader(context.clipName(clip));
    menu.addItem(4, "End where the next clip starts", (bool)clip[endSet]);
    if (kind == LayerKind::video)
    {
        menu.addSeparator();
        menu.addItem(5, "Subdivide...");
        menu.addItem(6, TimingProject::isCutout(clip) ? "Paint its subject (Masking)" : "Cut out its subject (Masking)...", count == 1);
    }
    if (kind == LayerKind::video)
    {
        // Its sound onto an audio track (of each selected video clip).
        const auto item = context.mediaOf(clip);
        const bool sounds = item.isValid() && TimingProject::mediaInfo(item).hasAudio;
        menu.addItem(13, sounds ? (count > 1 ? "Use their audio" : "Use its audio") : juce::String("Use its audio (it has no sound)"), sounds);
    }
    // Linked to its video (or its audio): they move and select together.
    const auto partners = context.project.partnerClips(clipId);
    const bool isLinked = !context.project.linkedClips(clipId).isEmpty();
    if (!partners.isEmpty() && (kind == LayerKind::audio || kind == LayerKind::video))
        menu.addItem(14, kind == LayerKind::audio ? (isLinked ? "Unlink from its video" : "Link to its video")
                         : TimingProject::isCutout(clip) && clip[TimingIds::partner].toString().isNotEmpty()
                             ? (isLinked ? "Unlink from its clip" : "Link to its clip")
                             : (isLinked ? "Unlink its audio and cut-outs" : "Link its audio and cut-outs"));
    if (kind == LayerKind::audio)
    {
        menu.addSeparator();
        juce::PopupMenu volumes;
        const float now = (float)clip.getProperty(TimingIds::gain, 1.0f);
        for (const int percent : { 150, 100, 75, 50, 25 })
            volumes.addItem(200 + percent, juce::String(percent) + "%", true, juce::roundToInt(now * 100.0f) == percent);
        menu.addSubMenu(count > 1 ? "Their volume" : "Its volume", volumes);
    }
    // (Cut, copy, paste and duplicate: the Edit menu and their keys.)
    menu.addSeparator();
    // Its settings onto other clips (any kind, as far as they share them).
    menu.addItem(20, "Copy settings\tCmd-Opt-C");
    const int targets = context.getChosenClips().size();
    menu.addItem(21, context.copiedSettings.isValid()
                         ? "Paste settings of " + context.copiedSettingsName.substring(0, 32).quoted()
                               + (targets > 1 ? " onto " + juce::String(targets) + " clips" : juce::String()) + "\tCmd-Opt-V"
                         : juce::String("Paste settings\tCmd-Opt-V"),
                 context.copiedSettings.isValid());
    menu.addSeparator();
    menu.addItem(12, "Quantize to the beat\tCmd-U", context.host() != nullptr && context.host()->getTempo() > 0.0);
    if (kind == LayerKind::video || kind == LayerKind::audio || kind == LayerKind::visualizer)
        menu.addItem(15, "Split at the playhead\tCmd-E");
    menu.addSeparator();
    menu.addItem(7, count > 1 ? "Remove " + juce::String(count) + " clips from the timeline" : juce::String("Remove from the timeline"));
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, clipId, kind](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& c = safe->context;
        const auto tree = c.project.findClip(clipId);
        switch (choice)
        {
            case 4:
                c.project.beginTransaction("End where the next clip starts");
                c.project.setClipTiming(clipId, (double)tree[TimingIds::start], -1.0);
                break;
            case 5:
                c.setMediaLayer(tree.getParent()[id].toString());
                if (c.showScript) c.showScript(1);
                if (c.openSubdivide) c.openSubdivide();
                break;
            case 6:
                if (c.maskClip) c.maskClip(clipId);
                break;
            case 7: safe->removeSelected(); break;
            case 13: safe->useSelectedClipsAudio(); break;
            case 14:
            {
                const bool link = c.project.linkedClips(clipId).isEmpty();
                c.project.beginTransaction(link ? "Link" : "Unlink");
                c.project.setLinked(clipId, link);
                c.notice(link ? "Linked: they move and select together, as they are now"
                              : "Unlinked: each moves on its own (right-click > Link to move them together again)");
                break;
            }
            case 12:
                if (c.editClips) c.editClips("quantize");
                break;
            case 20:
                if (!c.getSelectedClips().contains(clipId)) c.selectClips({ clipId });
                if (c.editClips) c.editClips("copySettings");
                break;
            case 21:
                if (!c.getSelectedClips().contains(clipId)) c.selectClips({ clipId });
                if (c.editClips) c.editClips("pasteSettings");
                break;
            case 15:
                if (!c.getSelectedClips().contains(clipId)) c.selectClips({ clipId });
                if (c.editClips) c.editClips("split");
                break;
            default:
                if (choice > 200 && choice <= 400)
                {
                    c.project.beginTransaction("Clip volume");
                    for (const auto& selected : c.getSelectedClips())
                        if (TimingProject::kindOf(c.project.findClip(selected).getParent()) == LayerKind::audio)
                            c.project.setClipProperty(selected, TimingIds::gain, (float)(choice - 200) / 100.0f);
                }
                break;
        }
    });
}

void LayerTimeline::useSelectedClipsAudio()
{
    context.project.beginTransaction("Use the clips' audio");
    juce::StringArray made;
    for (const auto& selected : context.getSelectedClips())
    {
        const auto clip = context.project.findClip(selected);
        if (!clip.isValid() || TimingProject::kindOf(clip.getParent()) != LayerKind::video) continue;
        double shownEnd = -1.0;
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(selected); index >= 0) shownEnd = layer.clips[(size_t)index].end;
        if (const auto audioClip = context.project.useClipAudio(selected, shownEnd); audioClip.isNotEmpty()) made.add(audioClip);
    }
    if (made.isEmpty()) return;
    context.selectClips(made);
    context.notice("Its sound is on " + context.project.findClip(made[0]).getParent()[name].toString()
                   + " (extracting it the first time takes a moment)");
}

void LayerTimeline::showTransitionMenu(const juce::String& transitionId)
{
    const auto transition = context.project.findTransition(transitionId);
    if (!transition.isValid()) return;
    const auto current = TimingNames::transitionKind(transition[kind].toString());
    juce::PopupMenu menu;
    menu.addSectionHeader(TimingNames::transitionTitle(current));
    juce::PopupMenu change;
    int item = 10;
    for (const auto other : TimingNames::allTransitions) change.addItem(item++, TimingNames::transitionTitle(other), true, other == current);
    menu.addSubMenu("Change to", change);
    menu.addItem(1, "Edit it in Transitions");
    menu.addSeparator();
    menu.addItem(2, "Remove");
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, transitionId](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& c = safe->context;
        if (choice >= 10)
        {
            const auto chosen = TimingNames::allTransitions[(size_t)juce::jlimit(0, TimingNames::transitionCount - 1, choice - 10)];
            c.project.beginTransaction("Change a transition");
            c.project.setTransitionProperty(transitionId, kind, TimingNames::transitionKind(chosen));
        }
        else if (choice == 1)
        {
            c.selectTransition(transitionId);
            if (c.showClipTab) c.showClipTab(2); // (Transitions.)
        }
        else if (choice == 2)
        {
            c.project.beginTransaction("Remove a transition");
            c.project.removeTransition(transitionId);
            c.pruneSelection();
        }
    });
}

void LayerTimeline::showLayerMenu(const juce::String& layerId)
{
    const auto layer = context.project.findLayer(layerId);
    if (!layer.isValid()) return;
    const bool shown = (bool)layer.getProperty(visible, true);
    const float alpha = (float)layer.getProperty(opacity, 1.0f);
    const int index = context.project.getLayers().indexOf(layer);
    const int count = context.project.getLayers().getNumChildren();
    juce::PopupMenu menu;
    menu.addSectionHeader(layer[name].toString());
    menu.addItem(1, "Rename...");
    menu.addItem(2, shown ? "Hide" : "Show");
    juce::PopupMenu opacities;
    for (const int percent : { 100, 75, 50, 25 })
        opacities.addItem(100 + percent, juce::String(percent) + "%", true, juce::roundToInt(alpha * 100.0f) == percent);
    menu.addSubMenu("Opacity", opacities);
    menu.addItem(3, "Move up", index < count - 1);
    menu.addItem(4, "Move down", index > 0);
    menu.addSeparator();
    // (Not on an audio track, nor on a track of cut-outs alone: their clips
    // are in no script, so untimed they could never be seen or timed again.
    // An empty track shows it, dimmed.)
    int clipCount = 0, scripted = 0;
    for (const auto& clip : layer)
        if (clip.hasType(Clip))
        {
            ++clipCount;
            scripted += TimingProject::inScript(clip) ? 1 : 0;
        }
    const auto layerKind = TimingProject::kindOf(layer);
    if (layerKind == LayerKind::visualizer)
    {
        // (Its clips are in no script: they are added here, and Delete removes them.)
        menu.addItem(11, "Add a visualizer clip at the playhead");
        menu.addSeparator();
    }
    else if (layerKind != LayerKind::audio && (scripted > 0 || clipCount == 0))
    {
        menu.addItem(5, "Clear this layer's timing", scripted > 0);
        menu.addSeparator();
    }
    menu.addItem(6, "Add a video layer above");
    menu.addItem(7, "Add a text layer above");
    menu.addItem(10, "Add a visualizer track above");
    menu.addItem(9, "Add an audio track below");
    menu.addSeparator();
    menu.addItem(8, "Delete this layer");
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, layerId, shown, index](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& c = safe->context;
        auto& project = c.project;
        if (choice >= 100)
        {
            project.beginTransaction("Layer opacity");
            project.setLayerOpacity(layerId, (float)(choice - 100) / 100.0f);
            return;
        }
        switch (choice)
        {
            case 1: safe->startRename(layerId); break;
            case 2: project.beginTransaction(shown ? "Hide a layer" : "Show a layer"); project.setLayerVisible(layerId, !shown); break;
            case 3: project.beginTransaction("Move a layer up"); project.moveLayer(layerId, index + 1); break;
            case 4: project.beginTransaction("Move a layer down"); project.moveLayer(layerId, index - 1); break;
            case 5:
            {
                project.beginTransaction("Clear a layer's timing");
                // (Its script's clips: a cut-out moved onto it keeps its timing.)
                juce::StringArray clips;
                for (const auto& clip : project.findLayer(layerId))
                    if (TimingProject::inScript(clip)) clips.add(clip[id].toString());
                for (const auto& clipId : clips) project.setClipTiming(clipId, -1.0);
                c.notice("Cleared the timing of " + juce::String(clips.size()) + (clips.size() == 1 ? " clip" : " clips"));
                break;
            }
            case 6: safe->addLayer(LayerKind::video, index + 1); break;
            case 7: safe->addLayer(LayerKind::text, index + 1); break;
            case 10: safe->addLayer(LayerKind::visualizer, index + 1); break;
            case 9: safe->addLayer(LayerKind::audio, index); break;
            case 11: safe->addVisualizerClip(layerId, c.getPlayhead()); break;
            case 8:
            {
                const auto doomed = project.findLayer(layerId);
                const int clips = doomed.getNumChildren();
                const auto title = doomed[name].toString();
                const auto remove = [safe, layerId, title]
                {
                    if (safe == nullptr) return;
                    safe->context.project.beginTransaction("Delete a layer");
                    safe->context.project.removeLayer(layerId);
                    safe->context.pruneSelection();
                    safe->context.notice("Deleted the layer " + title + " (Undo brings it back)");
                };
                if (clips == 0) remove();
                else
                    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Delete " + title + "?",
                        "Its " + juce::String(clips) + (clips == 1 ? " clip goes" : " clips go") + " with it (Undo brings them back).",
                        "Delete", "Cancel", nullptr,
                        juce::ModalCallbackFunction::create([remove](int result) { if (result != 0) remove(); }));
                break;
            }
            default: break;
        }
    });
}

void LayerTimeline::showRulerMenu(double time, int marker)
{
    juce::PopupMenu menu;
    juce::PopupMenu add;
    for (int kind = 0; kind < 4; ++kind) add.addItem(10 + kind, dropName(kind));
    menu.addSubMenu("Add a drop at " + TimingUI::clock(time), add);
    const auto drops = context.project.getDrops();
    if (marker >= 0 && marker < (int)drops.size())
    {
        juce::PopupMenu change;
        for (int kind = 0; kind < 4; ++kind) change.addItem(20 + kind, dropName(kind), true, drops[(size_t)marker].kind == kind);
        menu.addSubMenu("Change this drop to", change);
        menu.addItem(2, "Remove this drop");
    }
    menu.addSeparator();
    menu.addItem(3, "Move the playhead here");
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, time, marker](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& project = safe->context.project;
        auto drops = project.getDrops();
        if (choice >= 10 && choice < 14)
        {
            project.beginTransaction("Add a drop");
            drops.push_back({ time, choice - 10 });
            project.setDrops(drops);
            safe->context.notice(juce::String(dropName(choice - 10)) + " at " + TimingUI::clock(time)
                                 + " (Project Design > Movement sets how strong drops are)");
        }
        else if (choice >= 20 && marker >= 0 && marker < (int)drops.size())
        {
            project.beginTransaction("Change a drop");
            drops[(size_t)marker].kind = choice - 20;
            project.setDrops(drops);
        }
        else if (choice == 2 && marker >= 0 && marker < (int)drops.size())
        {
            project.beginTransaction("Remove a drop");
            drops.erase(drops.begin() + marker);
            project.setDrops(drops);
        }
        else if (choice == 3) safe->context.seek(time);
    });
}

void LayerTimeline::showAddLayerMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader("Add a layer");
    menu.addItem(1, "Video layer (on top)");
    menu.addItem(2, "Text layer (on top)");
    menu.addItem(4, "Visualizer track (on top)");
    menu.addItem(3, "Audio track (at the bottom)");
    juce::Component::SafePointer<LayerTimeline> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int choice)
    {
        if (safe == nullptr) return;
        if (choice == 1) safe->addLayer(LayerKind::video);
        if (choice == 2) safe->addLayer(LayerKind::text);
        if (choice == 4) safe->addLayer(LayerKind::visualizer);
        if (choice == 3) safe->addLayer(LayerKind::audio, 0);
    });
}

void LayerTimeline::addLayer(LayerKind kind, int index)
{
    context.project.beginTransaction(kind == LayerKind::text ? "Add a text layer" : kind == LayerKind::audio ? "Add an audio track"
                                     : kind == LayerKind::visualizer ? "Add a visualizer track" : "Add a video layer");
    const auto layerId = context.project.addLayer(kind, kind == LayerKind::text ? "Text 1" : kind == LayerKind::audio ? "Audio 1"
                                                        : kind == LayerKind::visualizer ? "Visualizer 1" : "Video 1", index);
    if (kind == LayerKind::visualizer)
    {
        // Audio Playground on a track: one clip from the start to the
        // project's end (cut it with Split, trim its edges), selected so
        // Clip Effects shows its look.
        const auto clipId = context.project.addVisualizerClip(layerId, 0.0);
        context.setPasteLayer(layerId);
        context.selectClips({ clipId });
        if (context.showClipTab) context.showClipTab(0); // (Clip Effects.)
        context.notice("A new visualizer track: an Audio Playground look drawn from the song (Clip Effects and Looks style it)");
    }
    else if (kind == LayerKind::audio)
    {
        context.setPasteLayer(layerId);
        context.notice("A new audio track: right-click a video clip > Use its audio (or paste audio clips here)");
    }
    else if (kind == LayerKind::text)
    {
        context.setLyricLayer(layerId);
        if (context.showScript) context.showScript(0);
        context.notice("A new text layer: write its lines in the lyric script");
    }
    else
    {
        context.setMediaLayer(layerId);
        if (context.showScript) context.showScript(1);
        context.notice("A new video layer: put clips in its media script");
    }
}

void LayerTimeline::addVisualizerClip(const juce::String& layerId, double time)
{
    context.project.beginTransaction("Add a visualizer clip");
    const auto clipId = context.project.addVisualizerClip(layerId, time);
    if (clipId.isEmpty()) return;
    context.selectClips({ clipId });
    if (context.showClipTab) context.showClipTab(0); // (Clip Effects.)
    context.notice("A visualizer clip from " + TimingUI::clock(time) + ": it shows until the next clip of its track (or the end)");
}

void LayerTimeline::startRename(const juce::String& layerId)
{
    finishRename(true);
    const auto it = std::find_if(lanes.begin(), lanes.end(), [&layerId](const Lane& lane) { return lane.layerId == layerId; });
    if (it == lanes.end()) return;
    renamingLayer = layerId;
    renameEditor = std::make_unique<juce::TextEditor>();
    renameEditor->setText(it->name, false);
    renameEditor->selectAll();
    renameEditor->setFont(LyricTheme::ui(12.0f, true));
    renameEditor->setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
    renameEditor->setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    renameEditor->onReturnKey = [this] { finishRename(true); };
    renameEditor->onEscapeKey = [this] { finishRename(false); };
    renameEditor->onFocusLost = [this] { finishRename(true); };
    addAndMakeVisible(*renameEditor);
    const auto row = juce::Rectangle<int>(30, namesArea().getY() + it->top - scrollY + 6, nameWidth - 62, 24);
    renameEditor->setBounds(row);
    renameEditor->grabKeyboardFocus();
}

void LayerTimeline::finishRename(bool keep)
{
    if (renameEditor == nullptr) return;
    auto editor = std::move(renameEditor);
    const auto text = editor->getText().trim();
    removeChildComponent(editor.get());
    if (keep && text.isNotEmpty())
    {
        context.project.beginTransaction("Rename a layer");
        context.project.setLayerName(renamingLayer, text);
    }
    renamingLayer.clear();
    // (Deleted after the callback that finished it has returned.)
    juce::MessageManager::callAsync([gone = std::shared_ptr<juce::TextEditor>(editor.release())] { juce::ignoreUnused(gone); });
}
