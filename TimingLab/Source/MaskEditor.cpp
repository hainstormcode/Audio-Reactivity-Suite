#include "MaskEditor.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"
#include "TimingRender.h"
#include <cmath>

using namespace TimingIds;

namespace
{
constexpr float pointRadius = 4.5f, grabDistance = 9.0f;

float distanceToSegment(juce::Point<float> p, juce::Point<float> a, juce::Point<float> b, juce::Point<float>* nearest = nullptr)
{
    const auto ab = b - a;
    const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
    const float t = lengthSquared > 1.0e-9f ? juce::jlimit(0.0f, 1.0f, ((p - a).x * ab.x + (p - a).y * ab.y) / lengthSquared) : 0.0f;
    const auto closest = a + ab * t;
    if (nearest != nullptr) *nearest = closest;
    return p.getDistanceFrom(closest);
}
}

MaskEditor::MaskEditor(TimingContext& c) : context(c)
{
    setTitle("Subject outline");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    context.project.addChangeListener(this);
}

MaskEditor::~MaskEditor()
{
    endGesture();
    context.project.removeChangeListener(this);
}

void MaskEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (subject.isNotEmpty() && !subjectClip().isValid())
    {
        // Undone, or removed: nothing to outline.
        subject.clear();
        drawing.clear();
    }
    repaint();
    stateChanged();
}

void MaskEditor::stateChanged()
{
    if (onStateChanged) onStateChanged();
}

void MaskEditor::edit(const juce::String& subjectClipId)
{
    endGesture();
    subject = subjectClipId;
    drawing.clear();
    dragPoint = hoverPoint = -1;
    dragShape = false;
    repaint();
    stateChanged();
}

void MaskEditor::setPlayhead(double seconds)
{
    if (seconds == playhead) return;
    playhead = seconds;
    if (subject.isNotEmpty())
    {
        repaint();
        stateChanged();
    }
}

juce::ValueTree MaskEditor::subjectClip() const { return context.project.findClip(subject); }

::Mask MaskEditor::mask() const { return TimingProject::clipMask(subjectClip()); }

MaskEditor::Mapping MaskEditor::mapping() const
{
    Mapping map;
    if (subject.isEmpty()) return map;
    const auto snapshot = context.processor.getSnapshot();
    for (const auto& layer : snapshot->layers)
    {
        if (layer.kind != LayerKind::subject) continue;
        const int index = layer.clipIndex(subject);
        if (index < 0) continue;
        const auto& clip = layer.clips[(size_t)index];
        const auto* media = snapshot->mediaOf(clip);
        if (media == nullptr || media->info.width <= 0 || media->info.height <= 0) return map;
        map.valid = true;
        map.clip = clip;
        map.mediaDuration = media->info.duration;
        map.onClip = playhead >= clip.start && playhead < clip.end;
        map.sourceTime = clip.sourceTimeAt(juce::jlimit(clip.start, clip.end, playhead), media->info.duration);
        map.toView = juce::AffineTransform::scale((float)media->info.width, (float)media->info.height)
                         .followedBy(TimingRender::placement(clip, media->info.width, media->info.height, juce::jmax(1, getWidth()),
                                                             juce::jmax(1, getHeight())));
        return map;
    }
    return map;
}

juce::Point<float> MaskEditor::toView(juce::Point<float> share, const Mapping& map) const
{
    return share.transformedBy(map.toView);
}

juce::Point<float> MaskEditor::toShare(juce::Point<float> view, const Mapping& map) const
{
    return view.transformedBy(map.toView.inverted());
}

std::vector<juce::Point<float>> MaskEditor::outlineNow(const Mapping& map) const
{
    return mask().outlineAt(map.sourceTime);
}

int MaskEditor::pointAt(juce::Point<float> view, const std::vector<juce::Point<float>>& outline, const Mapping& map) const
{
    int best = -1;
    float bestDistance = grabDistance;
    for (size_t i = 0; i < outline.size(); ++i)
        if (const float distance = toView(outline[i], map).getDistanceFrom(view); distance < bestDistance)
        {
            bestDistance = distance;
            best = (int)i;
        }
    return best;
}

MaskEditor::State MaskEditor::getState() const
{
    State state;
    const auto map = mapping();
    state.editing = map.valid;
    if (!map.valid) return state;
    state.onClip = map.onClip;
    const auto current = mask();
    state.hasOutline = !current.empty();
    state.drawing = !drawing.empty();
    state.sourceTime = map.sourceTime;
    state.clipStart = map.clip.start;
    state.clipEnd = map.clip.end;
    for (const auto& key : current.keys)
        if (key.points.size() >= 3)
        {
            ++state.keys;
            if (std::abs(key.time - map.sourceTime) < 0.01) state.keyHere = true;
        }
    return state;
}

void MaskEditor::setOutline(std::vector<juce::Point<float>> points, const juce::String& step)
{
    const auto map = mapping();
    if (!map.valid || points.size() < 3) return;
    auto current = mask();
    current.setKey(map.sourceTime, std::move(points));
    if (!gestureOpen) context.project.beginTransaction(step);
    context.project.setClipMask(subject, current);
}

void MaskEditor::endGesture()
{
    if (!gestureOpen) return;
    gestureOpen = false;
    context.project.endGesture();
}

// --- The panel's buttons ------------------------------------------------------------------------------------

void MaskEditor::addKeyHere()
{
    const auto map = mapping();
    const auto outline = outlineNow(map);
    if (!map.valid || !map.onClip || outline.size() < 3) return;
    setOutline(outline, "Add a key");
    context.notice("A key at " + TimingUI::clock(map.sourceTime) + " into the clip's file: move the outline here to follow the subject");
}

void MaskEditor::deleteKeyHere()
{
    const auto map = mapping();
    if (!map.valid) return;
    auto current = mask();
    const auto before = current.keys.size();
    current.keys.erase(std::remove_if(current.keys.begin(), current.keys.end(),
                                      [&map](const MaskKey& key) { return std::abs(key.time - map.sourceTime) < 0.01; }),
                       current.keys.end());
    if (current.keys.size() == before) return;
    context.project.beginTransaction("Delete a key");
    context.project.setClipMask(subject, current);
}

void MaskEditor::goToKey(int direction)
{
    const auto map = mapping();
    if (!map.valid) return;
    const auto current = mask();
    double target = -1.0;
    for (const auto& key : current.keys)
    {
        if (key.points.size() < 3) continue;
        if (direction > 0 && key.time > map.sourceTime + 0.011 && (target < 0.0 || key.time < target)) target = key.time;
        if (direction < 0 && key.time < map.sourceTime - 0.011 && (target < 0.0 || key.time > target)) target = key.time;
    }
    if (target < 0.0) return;
    // Back from the file's time to the timeline's.
    const double at = map.clip.start + (target - map.clip.in) / juce::jmax(0.01, map.clip.speed);
    context.seek(juce::jlimit(map.clip.start, juce::jmax(map.clip.start, map.clip.end - 1.0e-3), at + 1.0e-4));
}

void MaskEditor::clearOutline()
{
    drawing.clear();
    auto current = mask();
    if (current.keys.empty())
    {
        repaint();
        stateChanged();
        return;
    }
    current.keys.clear();
    context.project.beginTransaction("Clear the outline");
    context.project.setClipMask(subject, current);
}

void MaskEditor::finishDrawing()
{
    if (drawing.size() < 3)
    {
        context.notice("An outline needs three points or more");
        return;
    }
    auto points = std::move(drawing);
    drawing.clear();
    setOutline(points, "Draw the outline");
    context.notice("Outlined. Move the playhead on and drag the outline to follow the subject: each change keys it there");
    repaint();
    stateChanged();
}

void MaskEditor::cancelDrawing()
{
    if (drawing.empty()) return;
    drawing.clear();
    repaint();
    stateChanged();
}

void MaskEditor::goToClip()
{
    const auto map = mapping();
    if (map.valid) context.seek(map.clip.start + juce::jmin(0.05, (map.clip.end - map.clip.start) * 0.5));
}

// --- Painting ------------------------------------------------------------------------------------------------

void MaskEditor::paint(juce::Graphics& g)
{
    const auto map = mapping();
    if (!map.valid) return;
    const auto bounds = getLocalBounds().toFloat();
    const auto chip = [&](const juce::String& text, juce::Colour colour)
    {
        g.setFont(LyricTheme::Type::caption());
        const float width = juce::jmin(bounds.getWidth() - 16.0f, (float)juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), text) + 18.0f);
        const auto area = juce::Rectangle<float>(width, 22.0f).withPosition(8.0f, 8.0f);
        g.setColour(juce::Colours::black.withAlpha(0.66f));
        g.fillRoundedRectangle(area, 6.0f);
        g.setColour(colour);
        g.drawText(text, area.reduced(9.0f, 0.0f), juce::Justification::centredLeft, true);
    };
    if (!map.onClip)
    {
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(bounds);
        chip("The playhead is outside this clip (" + TimingUI::clock(map.clip.start) + " - " + TimingUI::clock(map.clip.end)
                 + "): Masking > Go to the clip", LyricTheme::warning);
        return;
    }
    const auto current = mask();
    const auto outline = current.outlineAt(map.sourceTime);
    bool keyHere = false;
    for (const auto& key : current.keys)
        if (key.points.size() >= 3 && std::abs(key.time - map.sourceTime) < 0.01) keyHere = true;

    if (outline.size() >= 3 && drawing.empty())
    {
        std::vector<juce::Point<float>> view;
        for (const auto& point : outline) view.push_back(toView(point, map));
        const auto path = maskPath(view, 1.0f, 1.0f, current.smooth);
        g.setColour(LyricTheme::accent.withAlpha(0.10f));
        g.fillPath(path);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.strokePath(path, juce::PathStrokeType(3.2f));
        g.setColour(keyHere ? LyricTheme::accent : LyricTheme::accent.withAlpha(0.8f));
        g.strokePath(path, juce::PathStrokeType(1.5f));
        for (size_t i = 0; i < view.size(); ++i)
        {
            const float radius = (int)i == hoverPoint || (int)i == dragPoint ? pointRadius + 2.0f : pointRadius;
            const auto dot = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(view[i]);
            g.setColour(keyHere ? LyricTheme::accent : LyricTheme::canvas);
            g.fillEllipse(dot);
            g.setColour(keyHere ? juce::Colours::white : LyricTheme::accent);
            g.drawEllipse(dot, 1.4f);
        }
        chip(keyHere ? "Key at " + TimingUI::clock(map.sourceTime) + "  /  drag points or the outline"
                     : "Between keys: a change here makes a key", keyHere ? LyricTheme::text : LyricTheme::muted);
        return;
    }
    if (!drawing.empty())
    {
        juce::Path line;
        line.startNewSubPath(toView(drawing.front(), map));
        for (size_t i = 1; i < drawing.size(); ++i) line.lineTo(toView(drawing[i], map));
        if (mouseInside) line.lineTo(mouse);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.strokePath(line, juce::PathStrokeType(3.0f));
        g.setColour(LyricTheme::accent);
        g.strokePath(line, juce::PathStrokeType(1.5f));
        for (size_t i = 0; i < drawing.size(); ++i)
        {
            const auto centre = toView(drawing[i], map);
            const bool closing = i == 0 && drawing.size() >= 3 && mouseInside && centre.getDistanceFrom(mouse) < grabDistance;
            const float radius = i == 0 ? pointRadius + (closing ? 3.0f : 1.0f) : pointRadius;
            g.setColour(i == 0 ? LyricTheme::accent : LyricTheme::canvas);
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
            g.setColour(LyricTheme::accent);
            g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre), 1.4f);
        }
        chip(drawing.size() < 3 ? "Click around the subject to add points"
                                : "Click the first point (or press Return) to close the outline", LyricTheme::text);
        return;
    }
    chip("Click around the subject, point by point, to outline it", LyricTheme::text);
}

// --- The mouse -----------------------------------------------------------------------------------------------

void MaskEditor::mouseMove(const juce::MouseEvent& e)
{
    mouse = e.position;
    mouseInside = true;
    const auto map = mapping();
    if (!map.valid || !map.onClip)
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    const auto outline = outlineNow(map);
    int over = -1;
    if (drawing.empty() && outline.size() >= 3) over = pointAt(e.position, outline, map);
    if (over != hoverPoint) hoverPoint = over;
    if (!drawing.empty() || outline.size() < 3) setMouseCursor(juce::MouseCursor::CrosshairCursor);
    else if (over >= 0) setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
    {
        std::vector<juce::Point<float>> view;
        for (const auto& point : outline) view.push_back(toView(point, map));
        setMouseCursor(maskPath(view, 1.0f, 1.0f, mask().smooth).contains(e.position) ? juce::MouseCursor::DraggingHandCursor
                                                                                      : juce::MouseCursor::NormalCursor);
    }
    setTooltip(over >= 0 ? "Drag to move this point; Option-click (Alt-click) removes it"
                         : outline.size() >= 3 ? "Drag inside the outline to move it all; double-click its edge to add a point" : juce::String());
    repaint();
}

void MaskEditor::mouseExit(const juce::MouseEvent&)
{
    mouseInside = false;
    hoverPoint = -1;
    repaint();
}

void MaskEditor::mouseDown(const juce::MouseEvent& e)
{
    const auto map = mapping();
    if (!map.valid || !map.onClip || e.mods.isPopupMenu()) return;
    auto outline = outlineNow(map);
    if (outline.size() < 3 || !drawing.empty())
    {
        // A first outline, a point at a time.
        if (drawing.size() >= 3 && toView(drawing.front(), map).getDistanceFrom(e.position) < grabDistance)
        {
            finishDrawing();
            return;
        }
        drawing.push_back(toShare(e.position, map));
        repaint();
        stateChanged();
        return;
    }
    const int point = pointAt(e.position, outline, map);
    if (point >= 0)
    {
        if (e.mods.isAltDown())
        {
            if (outline.size() > 3)
            {
                outline.erase(outline.begin() + point);
                setOutline(outline, "Remove a point");
            }
            else context.notice("An outline keeps three points at least");
            return;
        }
        dragPoint = point;
        dragOriginal = outline;
        dragFrom = e.position;
        return;
    }
    std::vector<juce::Point<float>> view;
    for (const auto& p : outline) view.push_back(toView(p, map));
    if (maskPath(view, 1.0f, 1.0f, mask().smooth).contains(e.position))
    {
        dragShape = true;
        dragOriginal = outline;
        dragFrom = e.position;
    }
}

void MaskEditor::mouseDrag(const juce::MouseEvent& e)
{
    mouse = e.position;
    if (dragPoint < 0 && !dragShape) return;
    const auto map = mapping();
    if (!map.valid) return;
    if (!gestureOpen)
    {
        context.project.beginGesture(dragShape ? "Move the outline" : "Move a point");
        gestureOpen = true;
    }
    auto points = dragOriginal;
    if (dragPoint >= 0 && dragPoint < (int)points.size())
        points[(size_t)dragPoint] = toShare(e.position, map);
    else
    {
        const auto delta = toShare(e.position, map) - toShare(dragFrom, map);
        for (auto& point : points) point += delta;
    }
    setOutline(points, "Move the outline");
}

void MaskEditor::mouseUp(const juce::MouseEvent&)
{
    endGesture();
    dragPoint = -1;
    dragShape = false;
    repaint();
}

void MaskEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto map = mapping();
    if (!map.valid || !map.onClip || !drawing.empty()) return;
    auto outline = outlineNow(map);
    if (outline.size() < 3) return;
    // A point on the nearest edge.
    int bestEdge = -1;
    float bestDistance = grabDistance;
    juce::Point<float> where;
    for (size_t i = 0; i < outline.size(); ++i)
    {
        juce::Point<float> nearest;
        const float distance = distanceToSegment(e.position, toView(outline[i], map), toView(outline[(i + 1) % outline.size()], map), &nearest);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestEdge = (int)i;
            where = nearest;
        }
    }
    if (bestEdge < 0) return;
    outline.insert(outline.begin() + bestEdge + 1, toShare(where, map));
    setOutline(outline, "Add a point");
}

bool MaskEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey && !drawing.empty())
    {
        finishDrawing();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && !drawing.empty())
    {
        cancelDrawing();
        return true;
    }
    if ((key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey) && !drawing.empty())
    {
        drawing.pop_back();
        repaint();
        stateChanged();
        return true;
    }
    if ((key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey) && hoverPoint >= 0)
    {
        const auto map = mapping();
        auto outline = outlineNow(map);
        if (outline.size() > 3 && hoverPoint < (int)outline.size())
        {
            outline.erase(outline.begin() + hoverPoint);
            hoverPoint = -1;
            setOutline(outline, "Remove a point");
        }
        return true;
    }
    return false;
}
