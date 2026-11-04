#include "MaskEditor.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"
#include "TimingRender.h"
#include <cmath>

using namespace TimingIds;

namespace
{
const juce::Colour paintInColour { 0xff5fd35f }, paintOutColour { 0xffff5a5a }, edgeColour { 0xffff4dff };
}

MaskEditor::MaskEditor(TimingContext& c) : context(c)
{
    setTitle("Roto Brush");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    context.project.addChangeListener(this);
}

MaskEditor::~MaskEditor() { context.project.removeChangeListener(this); }

void MaskEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (subject.isNotEmpty() && !subjectClip().isValid())
    {
        // Undone, or removed: nothing to paint.
        subject.clear();
        painting.clear();
    }
    repaint();
    stateChanged();
}

void MaskEditor::stateChanged()
{
    if (onStateChanged) onStateChanged();
}

void MaskEditor::trackingChanged()
{
    if (subject.isEmpty()) return;
    repaint();
    stateChanged();
}

void MaskEditor::edit(const juce::String& cutoutClipId)
{
    subject = cutoutClipId;
    painting.clear();
    sizing = false;
    shownFrame = -1;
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

void MaskEditor::setBrushSize(float pixels)
{
    brushSize = juce::jlimit(smallestBrush, largestBrush, pixels);
    repaint();
}

juce::ValueTree MaskEditor::subjectClip() const { return context.project.findClip(subject); }

MaskEditor::Mapping MaskEditor::mapping() const
{
    Mapping map;
    if (subject.isEmpty()) return map;
    const auto snapshot = context.processor.getSnapshot();
    for (const auto& layer : snapshot->layers)
    {
        const int index = layer.clipIndex(subject);
        if (index < 0) continue;
        const auto& clip = layer.clips[(size_t)index];
        const auto* media = snapshot->mediaOf(clip);
        if (media == nullptr || media->info.width <= 0 || media->info.height <= 0) return map;
        map.valid = true;
        map.clip = clip;
        map.onClip = playhead >= clip.start && playhead < clip.end;
        map.sourceTime = clip.sourceTimeAt(juce::jlimit(clip.start, clip.end, playhead), media->info.duration);
        map.fps = clip.roto != nullptr ? clip.roto->grid.fps : Roto::gridFor(media->info).fps;
        map.frame = Roto::frameAt(map.sourceTime, map.fps);
        map.keyTime = ((double)map.frame + 0.5) / map.fps;
        map.toView = juce::AffineTransform::scale((float)media->info.width, (float)media->info.height)
                         .followedBy(TimingRender::placement(clip, media->info.width, media->info.height, juce::jmax(1, getWidth()),
                                                             juce::jmax(1, getHeight())));
        const auto top = juce::Point<float>(0.0f, 0.0f).transformedBy(map.toView);
        const auto bottom = juce::Point<float>(0.0f, 1.0f).transformedBy(map.toView);
        map.frameHeight = juce::jmax(1.0f, top.getDistanceFrom(bottom));
        return map;
    }
    return map;
}

MaskEditor::State MaskEditor::getState() const
{
    State state;
    const auto map = mapping();
    state.editing = map.valid;
    if (!map.valid) return state;
    state.onClip = map.onClip;
    state.sourceTime = map.sourceTime;
    state.clipStart = map.clip.start;
    state.clipEnd = map.clip.end;
    const auto brush = TimingProject::clipBrush(subjectClip());
    state.painted = !brush.empty();
    state.keys = (int)brush.keys.size();
    state.keyHere = brush.keyNear(map.sourceTime, map.fps) != nullptr;
    state.baseHere = state.keyHere && brush.baseTime >= 0.0 && Roto::frameAt(brush.baseTime, map.fps) == map.frame;
    state.oldOutline = !state.painted && !map.clip.mask.empty();
    if (map.clip.roto != nullptr)
    {
        state.progress = tracker->progress(*map.clip.roto);
        state.tracking = tracker->isTracking(subject);
    }
    return state;
}

// --- Strokes -----------------------------------------------------------------------------------------------

void MaskEditor::commitStroke(const Mapping& map, std::vector<juce::Point<float>> points, bool keep)
{
    if (!map.valid || !map.onClip || points.empty()) return;
    Roto::Stroke stroke;
    stroke.keep = keep;
    stroke.radius = brushSize / map.frameHeight;
    stroke.points = std::move(points);
    context.project.beginTransaction(keep ? "Paint the subject" : "Paint out of the subject");
    context.project.addRotoStroke(subject, map.keyTime, stroke);
}

void MaskEditor::paintStroke(const std::vector<juce::Point<float>>& viewPoints, bool keep)
{
    const auto map = mapping();
    if (!map.valid) return;
    const auto toShare = map.toView.inverted();
    std::vector<juce::Point<float>> points;
    for (const auto& point : viewPoints) points.push_back(point.transformedBy(toShare));
    commitStroke(map, std::move(points), keep);
}

void MaskEditor::clearKeyHere()
{
    const auto map = mapping();
    const auto brush = TimingProject::clipBrush(subjectClip());
    if (const auto* key = brush.keyNear(map.sourceTime, map.fps); map.valid && key != nullptr)
    {
        context.project.beginTransaction("Clear this frame's strokes");
        context.project.clearRotoKey(subject, key->time);
    }
}

void MaskEditor::clearAll()
{
    if (TimingProject::clipBrush(subjectClip()).keys.empty()) return;
    context.project.beginTransaction("Clear the strokes");
    context.project.clearRoto(subject);
}

void MaskEditor::goToKey(int direction)
{
    const auto map = mapping();
    if (!map.valid) return;
    double target = -1.0;
    for (const auto& key : TimingProject::clipBrush(subjectClip()).keys)
    {
        const auto frame = Roto::frameAt(key.time, map.fps);
        if (direction > 0 && frame > map.frame && (target < 0.0 || key.time < target)) target = key.time;
        if (direction < 0 && frame < map.frame && (target < 0.0 || key.time > target)) target = key.time;
    }
    if (target < 0.0) return;
    // Back from the file's time to the timeline's.
    const double at = map.clip.start + (target - map.clip.in) / juce::jmax(0.01, map.clip.speed);
    context.seek(juce::jlimit(map.clip.start, juce::jmax(map.clip.start, map.clip.end - 1.0e-3), at));
}

void MaskEditor::goToClip()
{
    const auto map = mapping();
    if (map.valid) context.seek(map.clip.start + juce::jmin(0.05, (map.clip.end - map.clip.start) * 0.5));
}

// --- Painting ------------------------------------------------------------------------------------------------

void MaskEditor::updateCut(const Mapping& map)
{
    const auto planId = map.clip.roto != nullptr ? map.clip.roto->id : 0;
    if (planId == shownPlan && map.frame == shownFrame && (shownCut || planId == 0)) return;
    shownPlan = planId;
    shownFrame = map.frame;
    shownCut = false;
    dimmed = {};
    edge.clear();
    if (map.clip.roto == nullptr) return;
    const auto matte = tracker->matte(*map.clip.roto, map.frame);
    if (matte == nullptr) return;
    shownCut = true;
    const auto& grid = map.clip.roto->grid;
    const int w = grid.width, h = grid.height;
    dimmed = juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData pixels(dimmed, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if ((*matte)[(size_t)y * (size_t)w + (size_t)x] <= 127) pixels.setPixelColour(x, y, juce::Colours::black.withAlpha(0.55f));
    }
    // The edge: between each pixel in and its neighbour out.
    const auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && (*matte)[(size_t)y * (size_t)w + (size_t)x] > 127; };
    for (int y = 0; y <= h; ++y)
        for (int x = 0; x <= w; ++x)
        {
            if (in(x, y) != in(x - 1, y) && y < h) { edge.startNewSubPath((float)x, (float)y); edge.lineTo((float)x, (float)y + 1.0f); }
            if (in(x, y) != in(x, y - 1) && x < w) { edge.startNewSubPath((float)x, (float)y); edge.lineTo((float)x + 1.0f, (float)y); }
        }
}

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
    // The cut: the rest of the frame dimmed, the subject's edge in magenta.
    updateCut(map);
    if (map.clip.roto != nullptr && shownCut)
    {
        const auto& grid = map.clip.roto->grid;
        const auto gridToView = juce::AffineTransform::scale(1.0f / (float)grid.width, 1.0f / (float)grid.height).followedBy(map.toView);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImageTransformed(dimmed, gridToView);
        auto line = edge;
        line.applyTransform(gridToView);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.strokePath(line, juce::PathStrokeType(2.6f));
        g.setColour(edgeColour);
        g.strokePath(line, juce::PathStrokeType(1.3f));
    }
    // This frame's strokes, and the one being painted.
    const auto drawStroke = [&](const std::vector<juce::Point<float>>& points, float radius, bool keep, float alpha)
    {
        if (points.empty()) return;
        juce::Path line, shape;
        line.startNewSubPath(points.front().transformedBy(map.toView));
        for (size_t i = 1; i < points.size(); ++i) line.lineTo(points[i].transformedBy(map.toView));
        if (points.size() == 1)
            shape.addEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(points.front().transformedBy(map.toView)));
        else
            juce::PathStrokeType(radius * 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(shape, line);
        g.setColour((keep ? paintInColour : paintOutColour).withAlpha(alpha));
        g.fillPath(shape);
    };
    const auto brush = TimingProject::clipBrush(subjectClip());
    if (const auto* key = brush.keyNear(map.sourceTime, map.fps))
        for (const auto& stroke : key->strokes) drawStroke(stroke.points, stroke.radius * map.frameHeight, stroke.keep, 0.32f);
    drawStroke(painting, brushSize, paintingKeep, 0.5f);
    // The brush.
    if (mouseInside && !sizing)
    {
        const bool keep = !juce::ModifierKeys::currentModifiers.isAltDown();
        const auto circle = juce::Rectangle<float>(brushSize * 2.0f, brushSize * 2.0f).withCentre(mouse);
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.drawEllipse(circle, 2.4f);
        g.setColour(keep ? paintInColour : paintOutColour);
        g.drawEllipse(circle, 1.2f);
        g.drawLine(mouse.x - 3.0f, mouse.y, mouse.x + 3.0f, mouse.y, 1.0f);
        if (keep) g.drawLine(mouse.x, mouse.y - 3.0f, mouse.x, mouse.y + 3.0f, 1.0f);
    }
    if (sizing)
    {
        const auto circle = juce::Rectangle<float>(brushSize * 2.0f, brushSize * 2.0f).withCentre(mouse);
        g.setColour(juce::Colours::white);
        g.drawEllipse(circle, 1.5f);
    }
    // What to do now.
    const auto state = getState();
    if (!state.painted)
        chip(state.oldOutline ? "Painting replaces the outline drawn point by point: paint inside the subject"
                              : "Paint roughly inside the subject (Option: paint over what is not it). Command-drag or [ ] sizes the brush",
             LyricTheme::text);
    else if (!shownCut)
        chip(state.tracking ? "Tracking... " + juce::String(juce::roundToInt(state.progress * 100.0f)) + "%" : "Not tracked here yet",
             LyricTheme::muted);
    else if (state.tracking)
        chip("Tracking through the clip: " + juce::String(juce::roundToInt(state.progress * 100.0f)) + "%", LyricTheme::muted);
    else
        chip(state.keyHere ? (state.baseHere ? "Strokes here (tracking starts here)" : "Strokes here: they correct the cut on from this frame")
                           : "Tracked. Paint here to correct the cut (Option: take away)",
             LyricTheme::text);
}

// --- The mouse -----------------------------------------------------------------------------------------------

void MaskEditor::mouseMove(const juce::MouseEvent& e)
{
    mouse = e.position;
    mouseInside = true;
    setMouseCursor(mapping().onClip ? juce::MouseCursor::NoCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void MaskEditor::mouseExit(const juce::MouseEvent&)
{
    mouseInside = false;
    repaint();
}

void MaskEditor::modifierKeysChanged(const juce::ModifierKeys&) { repaint(); }

void MaskEditor::mouseDown(const juce::MouseEvent& e)
{
    mouse = e.position;
    const auto map = mapping();
    if (!map.valid || !map.onClip || e.mods.isPopupMenu()) return;
    if (e.mods.isCommandDown())
    {
        sizing = true;
        sizingFrom = brushSize;
        return;
    }
    paintingKeep = !e.mods.isAltDown();
    painting = { e.position.transformedBy(map.toView.inverted()) };
    repaint();
}

void MaskEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (sizing)
    {
        setBrushSize(sizingFrom + (float)e.getDistanceFromDragStartX() * 0.5f);
        return;
    }
    mouse = e.position;
    if (painting.empty()) return;
    const auto map = mapping();
    if (!map.valid) return;
    const auto last = painting.back().transformedBy(map.toView);
    if (last.getDistanceFrom(e.position) >= juce::jmax(1.5f, brushSize * 0.25f))
        painting.push_back(e.position.transformedBy(map.toView.inverted()));
    repaint();
}

void MaskEditor::mouseUp(const juce::MouseEvent&)
{
    if (sizing)
    {
        sizing = false;
        repaint();
        return;
    }
    auto points = std::move(painting);
    painting.clear();
    commitStroke(mapping(), std::move(points), paintingKeep);
    repaint();
}

bool MaskEditor::keyPressed(const juce::KeyPress& key)
{
    if (subject.isEmpty()) return false;
    if (key.getTextCharacter() == '[') { setBrushSize(brushSize / 1.25f); stateChanged(); return true; }
    if (key.getTextCharacter() == ']') { setBrushSize(brushSize * 1.25f); stateChanged(); return true; }
    if (key == juce::KeyPress::escapeKey && !painting.empty())
    {
        painting.clear();
        repaint();
        return true;
    }
    return false;
}
