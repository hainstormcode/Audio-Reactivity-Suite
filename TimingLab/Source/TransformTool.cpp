#include "TransformTool.h"
#include "PluginProcessor.h"
#include "SubjectTracker.h"
#include "TimingPreview.h"
#include <cmath>

namespace MoveTool
{
Values Values::of(const ClipView& clip)
{
    return { clip.x, clip.y, clip.scale, clip.stretchX, clip.stretchY, clip.angle };
}

void Values::applyTo(ClipView& clip) const
{
    clip.setPlacement("x", x);
    clip.setPlacement("y", y);
    clip.setPlacement("scale", scale);
    clip.setPlacement("stretchX", stretchX);
    clip.setPlacement("stretchY", stretchY);
    clip.setPlacement("angle", angle);
}

juce::AffineTransform Geometry::toFrame() const { return TimingRender::placement(clip, sourceWidth, sourceHeight, width, height); }

juce::Point<float> Geometry::at(float u, float v) const
{
    return juce::Point<float>(box.getX() + box.getWidth() * u, box.getY() + box.getHeight() * v).transformedBy(toFrame());
}

std::array<juce::Point<float>, 4> Geometry::corners() const { return { at(0.0f, 0.0f), at(1.0f, 0.0f), at(1.0f, 1.0f), at(0.0f, 1.0f) }; }

bool Geometry::contains(juce::Point<float> framePoint) const
{
    const auto transform = toFrame();
    if (std::abs(transform.getDeterminant()) < 1.0e-9f) return false;
    return box.contains(framePoint.transformedBy(transform.inverted()));
}

namespace
{
juce::Point<float> turned(juce::Point<float> v, float radians)
{
    const float c = std::cos(radians), s = std::sin(radians);
    return { v.x * c - v.y * s, v.x * s + v.y * c };
}

// A handle's point on the box, across and down (0, 0.5 or 1).
juce::Point<float> handlePoint(Handle handle)
{
    switch (handle)
    {
        case Handle::left: return { 0.0f, 0.5f };
        case Handle::right: return { 1.0f, 0.5f };
        case Handle::top: return { 0.5f, 0.0f };
        case Handle::bottom: return { 0.5f, 1.0f };
        case Handle::topLeft: return { 0.0f, 0.0f };
        case Handle::topRight: return { 1.0f, 0.0f };
        case Handle::bottomLeft: return { 0.0f, 1.0f };
        case Handle::bottomRight: return { 1.0f, 1.0f };
        default: return { 0.5f, 0.5f };
    }
}

bool isCorner(Handle h) { return h == Handle::topLeft || h == Handle::topRight || h == Handle::bottomLeft || h == Handle::bottomRight; }
}

Values drag(const Geometry& start, Handle handle, juce::Point<float> from, juce::Point<float> to, const juce::ModifierKeys& mods,
            float snapDistance, Snaps* snaps)
{
    auto values = Values::of(start.clip);
    if (snaps != nullptr) *snaps = {};
    const float W = (float)juce::jmax(1, start.width), H = (float)juce::jmax(1, start.height);
    const float sw = (float)juce::jmax(1, start.sourceWidth), sh = (float)juce::jmax(1, start.sourceHeight);
    const juce::Point<float> centre(sw * 0.5f, sh * 0.5f);
    const auto fitted = TimingRender::fitScale(start.clip.fit, start.sourceWidth, start.sourceHeight, start.width, start.height);
    // The picture's pixels to the frame: k (scaled, stretched, flipped), turned by theta, placed at P.
    const auto factors = [&](const Values& v)
    {
        return juce::Point<float>(fitted.x * v.scale * v.stretchX * (start.clip.flipX ? -1.0f : 1.0f),
                                  fitted.y * v.scale * v.stretchY * (start.clip.flipY ? -1.0f : 1.0f));
    };
    const float theta = juce::degreesToRadians(values.angle);
    const juce::Point<float> placedAt(W * (0.5f + values.x), H * (0.5f + values.y));
    const auto boxPoint = [&](juce::Point<float> uv)
    {
        return juce::Point<float>(start.box.getX() + start.box.getWidth() * uv.x, start.box.getY() + start.box.getHeight() * uv.y);
    };
    const auto world = [&](juce::Point<float> source, const Values& v, juce::Point<float> at, float angle)
    {
        const auto k = factors(v);
        return at + turned({ k.x * (source.x - centre.x), k.y * (source.y - centre.y) }, angle);
    };
    // Where the picture goes so that `source` lands on `target`.
    const auto placeSo = [&](Values& v, juce::Point<float> source, juce::Point<float> target, float angle)
    {
        const auto k = factors(v);
        const auto at = target - turned({ k.x * (source.x - centre.x), k.y * (source.y - centre.y) }, angle);
        v.x = Placement::limit("x", at.x / W - 0.5f);
        v.y = Placement::limit("y", at.y / H - 0.5f);
    };
    const auto boxCentre = boxPoint({ 0.5f, 0.5f });

    if (handle == Handle::body)
    {
        auto delta = to - from;
        if (mods.isShiftDown()) (std::abs(delta.x) >= std::abs(delta.y) ? delta.y : delta.x) = 0.0f; // Along one axis.
        auto movedCentre = world(boxCentre, values, placedAt, theta) + delta;
        // The box's centre to the frame's middle.
        if (snapDistance > 0.0f && !mods.isAltDown())
        {
            if (std::abs(movedCentre.x - W * 0.5f) < snapDistance) { movedCentre.x = W * 0.5f; if (snaps != nullptr) snaps->across = true; }
            if (std::abs(movedCentre.y - H * 0.5f) < snapDistance) { movedCentre.y = H * 0.5f; if (snaps != nullptr) snaps->down = true; }
        }
        placeSo(values, boxCentre, movedCentre, theta);
        return values;
    }
    if (handle == Handle::rotate)
    {
        // About the box's centre.
        const auto pivot = world(boxCentre, values, placedAt, theta);
        const float turn = std::atan2(to.y - pivot.y, to.x - pivot.x) - std::atan2(from.y - pivot.y, from.x - pivot.x);
        float degrees = values.angle + juce::radiansToDegrees(turn);
        degrees = std::remainder(degrees, 360.0f);
        if (mods.isShiftDown()) degrees = std::round(degrees / 15.0f) * 15.0f;
        values.angle = degrees;
        placeSo(values, boxCentre, pivot, juce::degreesToRadians(degrees));
        return values;
    }
    if (handle == Handle::none) return values;

    // Scaling or stretching: the opposite corner or side stays where it is (Alt: the centre).
    const auto grabbed = handlePoint(handle);
    const juce::Point<float> anchorUV = mods.isAltDown() ? juce::Point<float>(0.5f, 0.5f) : juce::Point<float>(1.0f - grabbed.x, 1.0f - grabbed.y);
    const auto sH = boxPoint(grabbed), sA = boxPoint(anchorUV);
    const auto anchorAt = world(sA, values, placedAt, theta);
    const auto wanted = turned(to - anchorAt, -theta); // Where the handle should be from the anchor, unturned.
    const auto k = factors(values);
    const juce::Point<float> was(k.x * (sH.x - sA.x), k.y * (sH.y - sA.y));
    const auto ratio = [](float want, float had) { return std::abs(had) < 1.0e-4f ? 1.0f : juce::jmax(0.02f, want / had); };
    if (isCorner(handle) && !mods.isShiftDown())
    {
        // Its shape kept: as far as the pointer has gone along the diagonal.
        const float length = was.x * was.x + was.y * was.y;
        const float f = length > 1.0e-6f ? juce::jmax(0.02f, (wanted.x * was.x + wanted.y * was.y) / length) : 1.0f;
        values.scale = Placement::limit("scale", values.scale * f);
    }
    else
    {
        if (grabbed.x != 0.5f) values.stretchX = Placement::limit("stretchX", values.stretchX * ratio(wanted.x, was.x));
        if (grabbed.y != 0.5f) values.stretchY = Placement::limit("stretchY", values.stretchY * ratio(wanted.y, was.y));
    }
    placeSo(values, sA, anchorAt, theta);
    return values;
}
}

// --- The tool -------------------------------------------------------------------------------------------------

namespace
{
constexpr float handleSize = 9.0f, knobRadius = 6.0f, knobReach = 26.0f, grabReach = 7.0f;
}

TransformTool::TransformTool(TimingContext& c) : context(c)
{
    setTitle("Move tool");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    context.addChangeListener(this);
    context.project.addChangeListener(this);
}

TransformTool::~TransformTool()
{
    context.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

void TransformTool::setTime(double seconds)
{
    if (seconds == time) return;
    time = seconds;
    geometryWanted = true;
    if (dragging == MoveTool::Handle::none) repaint();
}

void TransformTool::changeListenerCallback(juce::ChangeBroadcaster*)
{
    geometryWanted = true;
    if (dragging == MoveTool::Handle::none) repaint();
}

void TransformTool::refreshSnapshot()
{
    auto now = context.processor.getSnapshot();
    if (now != snapshot)
    {
        snapshot = now;
        geometryWanted = true;
    }
    if (!geometryWanted || dragging != MoveTool::Handle::none) return;
    geometryWanted = false;
    haveSelected = selectedGeometry(selected);
}

juce::Rectangle<int> TransformTool::frameArea() const
{
    if (const auto* preview = dynamic_cast<const TimingPreview*>(getParentComponent()); preview != nullptr && getBounds() == preview->getLocalBounds())
        return preview->getFrameArea();
    return getLocalBounds();
}

juce::Point<float> TransformTool::knobPoint(juce::Point<float>* upOut) const
{
    const auto top = selected.at(0.5f, 0.0f), middle = selected.at(0.5f, 0.5f);
    auto up = top - middle;
    up = up.getDistanceFromOrigin() > 1.0e-3f ? up / up.getDistanceFromOrigin() : juce::Point<float>(0.0f, -1.0f);
    // (No room above, in the tool: inside the box, below its top.)
    const auto bounds = getLocalBounds().toFloat().reduced(knobRadius + 2.0f) - frameArea().getPosition().toFloat();
    if (!bounds.contains(top + up * knobReach)) up = -up;
    if (upOut != nullptr) *upOut = up;
    return top + up * knobReach;
}

bool TransformTool::geometryOf(const LayerView& layer, const ClipView& unkeyed, MoveTool::Geometry& out, std::vector<juce::uint8>* matte,
                               int* matteWidth, int* matteHeight)
{
    const auto frame = frameArea();
    if (snapshot == nullptr || frame.getWidth() <= 0 || frame.getHeight() <= 0) return false;
    auto clip = unkeyed.keys.empty() ? unkeyed : unkeyed.keyedAt(time);
    out.clip = clip;
    out.width = frame.getWidth();
    out.height = frame.getHeight();
    if (layer.kind == LayerKind::video)
    {
        const auto* media = snapshot->mediaOf(clip);
        if (media == nullptr || media->info.width <= 0 || media->info.height <= 0) return false;
        out.sourceWidth = media->info.width;
        out.sourceHeight = media->info.height;
        out.box = { 0.0f, 0.0f, (float)out.sourceWidth, (float)out.sourceHeight };
        // A cut-out: its subject's bounds (as tracked at this frame).
        if (clip.cutout && clip.roto != nullptr && !clip.mask.invert)
        {
            juce::SharedResourcePointer<Roto::Tracker> tracker;
            const auto frameIndex = Roto::frameAt(clip.sourceTimeAt(time, media->info.duration), clip.roto->grid.fps);
            if (const auto cut = tracker->matte(*clip.roto, frameIndex); cut != nullptr)
            {
                const int gw = clip.roto->grid.width, gh = clip.roto->grid.height;
                int x1 = gw, y1 = gh, x2 = -1, y2 = -1;
                for (int y = 0; y < gh; ++y)
                    for (int x = 0; x < gw; ++x)
                        if ((*cut)[(size_t)y * (size_t)gw + (size_t)x] > 127)
                        {
                            x1 = juce::jmin(x1, x);
                            x2 = juce::jmax(x2, x);
                            y1 = juce::jmin(y1, y);
                            y2 = juce::jmax(y2, y);
                        }
                if (x2 < 0) return false; // Nothing of the subject here.
                const float kx = (float)out.sourceWidth / (float)gw, ky = (float)out.sourceHeight / (float)gh;
                out.box = { (float)x1 * kx, (float)y1 * ky, (float)(x2 - x1 + 1) * kx, (float)(y2 - y1 + 1) * ky };
                if (matte != nullptr)
                {
                    *matte = *cut;
                    *matteWidth = gw;
                    *matteHeight = gh;
                }
            }
        }
    }
    else if (layer.kind == LayerKind::text)
    {
        // Its words: its line rendered small, as it is before its placement.
        out.sourceWidth = out.width;
        out.sourceHeight = out.height;
        if (wordsSnapshot != snapshot.get() || std::abs(wordsTime - time) > 1.0e-4)
        {
            wordsBounds.clear();
            wordsSnapshot = snapshot.get();
            wordsTime = time;
        }
        auto found = wordsBounds.find(clip.id);
        if (found == wordsBounds.end())
        {
            auto plain = clip;
            for (const auto& setting : Placement::settings()) plain.setPlacement(setting.id, setting.neutral);
            plain.flipX = plain.flipY = false;
            plain.fadeIn = plain.fadeOut = 0.0;
            plain.keys.clear(); // (Already at its values now.)
            TimingRender::FrameRequest request;
            request.time = time;
            request.width = juce::jmax(64, out.width / 3);
            request.height = juce::jmax(36, out.height / 3);
            request.quality = 0.4f;
            request.threads = 2;
            const auto image = renderer.renderClip(*snapshot, layer, plain, request);
            juce::Rectangle<float> bounds;
            if (image.isValid())
            {
                const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
                int x1 = image.getWidth(), y1 = image.getHeight(), x2 = -1, y2 = -1;
                for (int y = 0; y < image.getHeight(); ++y)
                    for (int x = 0; x < image.getWidth(); ++x)
                        if (pixels.getPixelColour(x, y).getAlpha() > 12)
                        {
                            x1 = juce::jmin(x1, x);
                            x2 = juce::jmax(x2, x);
                            y1 = juce::jmin(y1, y);
                            y2 = juce::jmax(y2, y);
                        }
                if (x2 >= 0)
                {
                    const float kx = (float)out.width / (float)image.getWidth(), ky = (float)out.height / (float)image.getHeight();
                    bounds = juce::Rectangle<float>((float)x1 * kx, (float)y1 * ky, (float)(x2 - x1 + 1) * kx, (float)(y2 - y1 + 1) * ky)
                                 .expanded(3.0f);
                }
            }
            found = wordsBounds.emplace(clip.id, bounds).first;
        }
        if (found->second.isEmpty()) return false;
        out.box = found->second;
    }
    else if (layer.kind == LayerKind::visualizer)
    {
        // The whole frame it is drawn in (its visualizers move with the
        // music: their own bounds would jump from frame to frame).
        out.sourceWidth = out.width;
        out.sourceHeight = out.height;
        out.box = { 0.0f, 0.0f, (float)out.width, (float)out.height };
    }
    else
        return false;
    // Only its crop.
    out.box = out.box.getIntersection(TimingRender::cropOf(clip, out.sourceWidth, out.sourceHeight));
    return !out.box.isEmpty();
}

bool TransformTool::selectedGeometry(MoveTool::Geometry& out)
{
    if (dragging == MoveTool::Handle::none) snapshot = context.processor.getSnapshot(); // (The project as it is now.)
    const auto primary = context.getPrimaryClip();
    if (primary.isEmpty() || snapshot == nullptr) return false;
    for (const auto& layer : snapshot->layers)
    {
        const int index = layer.clipIndex(primary);
        if (index < 0) continue;
        const auto& clip = layer.clips[(size_t)index];
        if (time < clip.start || time >= clip.end || !layer.visible) return false; // (Not on show now.)
        if (layer.locked) return false; // (Its track is locked: not the tool's.)
        return geometryOf(layer, clip, out);
    }
    return false;
}

juce::String TransformTool::clipAt(juce::Point<float> point)
{
    if (dragging == MoveTool::Handle::none) snapshot = context.processor.getSnapshot();
    if (snapshot == nullptr) return {};
    const bool visualSolo = snapshot->visualSolo();
    // A visualizer covers the whole frame (mostly see-through): a click
    // there takes it only when nothing under it is there.
    juce::String visualizer;
    // From the top layer down.
    for (auto layer = snapshot->layers.rbegin(); layer != snapshot->layers.rend(); ++layer)
    {
        if (!layer->visible || layer->opacity <= 0.0f || layer->kind == LayerKind::audio) continue;
        if (layer->locked) continue; // (Locked: clicks go through it to what is under it.)
        if (visualSolo && !layer->solo) continue;
        const int index = layer->clipAt(time);
        if (index < 0) continue;
        const auto& clip = layer->clips[(size_t)index];
        MoveTool::Geometry geometry;
        std::vector<juce::uint8> matte;
        int mw = 0, mh = 0;
        if (!geometryOf(*layer, clip, geometry, &matte, &mw, &mh) || geometry.clip.alpha <= 0.01f || !geometry.contains(point)) continue;
        if (!matte.empty())
        {
            // A subject: only where it is (a few pixels' grace).
            const auto source = point.transformedBy(geometry.toFrame().inverted());
            const int gx = (int)(source.x / (float)geometry.sourceWidth * (float)mw), gy = (int)(source.y / (float)geometry.sourceHeight * (float)mh);
            bool on = false;
            for (int v = -3; v <= 3 && !on; ++v)
                for (int u = -3; u <= 3 && !on; ++u)
                {
                    const int x = gx + u, y = gy + v;
                    on = x >= 0 && y >= 0 && x < mw && y < mh && matte[(size_t)y * (size_t)mw + (size_t)x] > 127;
                }
            if (!on) continue;
        }
        if (layer->kind == LayerKind::visualizer)
        {
            if (visualizer.isEmpty()) visualizer = clip.id;
            continue;
        }
        return clip.id;
    }
    return visualizer;
}

MoveTool::Handle TransformTool::handleAt(juce::Point<float> point) const
{
    using MoveTool::Handle;
    if (!haveSelected) return Handle::none;
    const auto& g = selected;
    if (point.getDistanceFrom(knobPoint()) <= knobRadius + 4.0f) return Handle::rotate;
    const struct { Handle handle; float u, v; } handles[] {
        { Handle::topLeft, 0, 0 }, { Handle::topRight, 1, 0 }, { Handle::bottomRight, 1, 1 }, { Handle::bottomLeft, 0, 1 },
        { Handle::top, 0.5f, 0 }, { Handle::right, 1, 0.5f }, { Handle::bottom, 0.5f, 1 }, { Handle::left, 0, 0.5f } };
    for (const auto& h : handles)
        if (point.getDistanceFrom(g.at(h.u, h.v)) <= grabReach) return h.handle;
    return g.contains(point) ? Handle::body : Handle::none;
}

void TransformTool::paint(juce::Graphics& g)
{
    refreshSnapshot();
    const auto frame = frameArea();
    g.addTransform(juce::AffineTransform::translation((float)frame.getX(), (float)frame.getY()));
    const auto accent = LyricTheme::accent;
    // The clip under the pointer (not the selected one): a faint outline.
    if (hovered.isNotEmpty() && hovered != context.getPrimaryClip() && dragging == MoveTool::Handle::none && snapshot != nullptr)
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(hovered); index >= 0)
            {
                MoveTool::Geometry geometry;
                if (geometryOf(layer, layer.clips[(size_t)index], geometry))
                {
                    const auto c = geometry.corners();
                    juce::Path outline;
                    outline.addQuadrilateral(c[0].x, c[0].y, c[1].x, c[1].y, c[2].x, c[2].y, c[3].x, c[3].y);
                    g.setColour(accent.withAlpha(0.55f));
                    g.strokePath(outline, juce::PathStrokeType(1.0f));
                }
            }
    // Snapped to the frame's middle.
    if (dragging == MoveTool::Handle::body)
    {
        g.setColour(juce::Colour(0xffff4fd8).withAlpha(0.9f));
        const float dashes[] { 5.0f, 4.0f };
        const float w = (float)frame.getWidth(), h = (float)frame.getHeight();
        if (snaps.across) g.drawDashedLine(juce::Line<float>(w * 0.5f, 0.0f, w * 0.5f, h), dashes, 2, 1.0f);
        if (snaps.down) g.drawDashedLine(juce::Line<float>(0.0f, h * 0.5f, w, h * 0.5f), dashes, 2, 1.0f);
    }
    if (!haveSelected) return;
    const auto c = selected.corners();
    juce::Path outline;
    outline.addQuadrilateral(c[0].x, c[0].y, c[1].x, c[1].y, c[2].x, c[2].y, c[3].x, c[3].y);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.strokePath(outline, juce::PathStrokeType(3.0f));
    g.setColour(accent);
    g.strokePath(outline, juce::PathStrokeType(1.5f));
    // The circle to turn it, above its top.
    const auto top = selected.at(0.5f, 0.0f);
    juce::Point<float> up;
    const auto knob = knobPoint(&up);
    g.setColour(accent);
    g.drawLine(juce::Line<float>(top, knob - up * knobRadius), 1.5f);
    const auto knobArea = juce::Rectangle<float>(knobRadius * 2.0f, knobRadius * 2.0f).withCentre(knob);
    g.setColour(hoverHandle == MoveTool::Handle::rotate || dragging == MoveTool::Handle::rotate ? accent : juce::Colours::white);
    g.fillEllipse(knobArea);
    g.setColour(accent);
    g.drawEllipse(knobArea, 1.5f);
    // Its corners and sides.
    const struct { MoveTool::Handle handle; float u, v; } handles[] {
        { MoveTool::Handle::topLeft, 0, 0 }, { MoveTool::Handle::topRight, 1, 0 }, { MoveTool::Handle::bottomRight, 1, 1 },
        { MoveTool::Handle::bottomLeft, 0, 1 }, { MoveTool::Handle::top, 0.5f, 0 }, { MoveTool::Handle::right, 1, 0.5f },
        { MoveTool::Handle::bottom, 0.5f, 1 }, { MoveTool::Handle::left, 0, 0.5f } };
    const float angle = std::atan2(c[1].y - c[0].y, c[1].x - c[0].x);
    for (const auto& h : handles)
    {
        const auto at = selected.at(h.u, h.v);
        juce::Path square;
        square.addRectangle(-handleSize * 0.5f, -handleSize * 0.5f, handleSize, handleSize);
        square.applyTransform(juce::AffineTransform::rotation(angle).translated(at));
        const bool lit = hoverHandle == h.handle || dragging == h.handle;
        g.setColour(lit ? accent : juce::Colours::white);
        g.fillPath(square);
        g.setColour(accent);
        g.strokePath(square, juce::PathStrokeType(1.3f));
    }
    // While dragging: what it is now.
    if (readout.isNotEmpty())
    {
        g.setFont(LyricTheme::Type::caption());
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), readout) + 14;
        auto area = juce::Rectangle<int>(w, 20).withCentre((knob + up * 22.0f).toInt()).constrainedWithin(getLocalBounds() - frame.getPosition());
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.fillRoundedRectangle(area.toFloat(), 4.0f);
        g.setColour(juce::Colours::white);
        g.drawText(readout, area, juce::Justification::centred, false);
    }
}

void TransformTool::mouseMove(const juce::MouseEvent& e)
{
    refreshSnapshot();
    const auto point = inFrame(e);
    const auto handle = handleAt(point);
    const auto under = handle == MoveTool::Handle::none ? clipAt(point) : juce::String();
    if (handle != hoverHandle || under != hovered)
    {
        hoverHandle = handle;
        hovered = under;
        repaint();
    }
    using MoveTool::Handle;
    auto cursor = juce::MouseCursor::NormalCursor;
    if (handle == Handle::body) cursor = juce::MouseCursor::UpDownLeftRightResizeCursor;
    else if (handle == Handle::rotate) cursor = juce::MouseCursor::CrosshairCursor;
    else if (handle != Handle::none)
    {
        // Resizing: the cursor the way the handle goes from the centre.
        const auto middle = selected.at(0.5f, 0.5f);
        const auto direction = point - middle;
        float degrees = std::fmod(juce::radiansToDegrees(std::atan2(direction.y, direction.x)) + 360.0f, 180.0f);
        cursor = degrees < 22.5f || degrees >= 157.5f ? juce::MouseCursor::LeftRightResizeCursor
               : degrees < 67.5f ? juce::MouseCursor::TopLeftCornerResizeCursor
               : degrees < 112.5f ? juce::MouseCursor::UpDownResizeCursor
                                  : juce::MouseCursor::TopRightCornerResizeCursor;
    }
    else if (under.isNotEmpty())
        cursor = juce::MouseCursor::PointingHandCursor;
    setMouseCursor(cursor);
}

void TransformTool::mouseExit(const juce::MouseEvent&)
{
    if (hovered.isNotEmpty() || hoverHandle != MoveTool::Handle::none)
    {
        hovered.clear();
        hoverHandle = MoveTool::Handle::none;
        repaint();
    }
}

void TransformTool::mouseDown(const juce::MouseEvent& e)
{
    refreshSnapshot();
    if (e.mods.isPopupMenu()) return;
    const auto point = inFrame(e);
    auto handle = handleAt(point);
    const auto under = handle == MoveTool::Handle::body || handle == MoveTool::Handle::none ? clipAt(point) : juce::String();
    if (handle == MoveTool::Handle::none || (handle == MoveTool::Handle::body && under != context.getPrimaryClip() && under.isNotEmpty()))
    {
        // Another clip (or none): select it, and move it from here.
        if (under.isEmpty())
        {
            if (handle == MoveTool::Handle::none)
            {
                context.selectClips({});
                haveSelected = false;
                repaint();
                return;
            }
        }
        else
        {
            context.selectClips({ under });
            haveSelected = selectedGeometry(selected);
            if (!haveSelected) return;
            handle = MoveTool::Handle::body;
        }
    }
    if (!haveSelected) return;
    // What it moves: the clip, and those linked to it with a picture (a
    // cut-out and the clip it came from), unless Command was held.
    targets.clear();
    const auto primary = context.getPrimaryClip();
    juce::StringArray ids { primary };
    if (!e.mods.isCommandDown())
        for (const auto& other : context.project.linkedClips(primary))
            if (TimingProject::kindOf(context.project.findClip(other).getParent()) != LayerKind::audio) ids.addIfNotAlreadyThere(other);
    for (const auto& clipId : ids)
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(clipId); index >= 0 && !layer.locked) // (A linked clip on a locked track stays.)
            {
                const auto& clip = layer.clips[(size_t)index];
                targets.push_back({ clipId, MoveTool::Values::of(clip.keys.empty() ? clip : clip.keyedAt(time)) });
            }
    if (targets.empty()) return;
    dragging = handle;
    dragStart = selected;
    dragFrom = point;
    snaps = {};
    readout.clear();
    context.project.beginGesture(handle == MoveTool::Handle::body ? "Move clip" : handle == MoveTool::Handle::rotate ? "Rotate clip" : "Resize clip");
}

void TransformTool::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging == MoveTool::Handle::none) return;
    const auto values = MoveTool::drag(dragStart, dragging, dragFrom, inFrame(e), e.mods, 6.0f, &snaps);
    apply(values, {});
    values.applyTo(selected.clip);
    const auto& start = MoveTool::Values::of(dragStart.clip);
    if (dragging == MoveTool::Handle::rotate)
        readout = juce::String(values.angle, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + juce::String::fromUTF8("\xc2\xb0");
    else if (dragging == MoveTool::Handle::body)
        readout = "X " + juce::String(juce::roundToInt(values.x * 100.0f)) + "%  Y " + juce::String(juce::roundToInt(values.y * 100.0f)) + "%";
    else if (values.scale != start.scale)
        readout = juce::String(juce::roundToInt(values.scale * 100.0f)) + "%";
    else
        readout = "W " + juce::String(juce::roundToInt(values.stretchX * 100.0f)) + "%  H " + juce::String(juce::roundToInt(values.stretchY * 100.0f)) + "%";
    repaint();
}

void TransformTool::mouseUp(const juce::MouseEvent&)
{
    if (dragging == MoveTool::Handle::none) return;
    dragging = MoveTool::Handle::none;
    context.project.endGesture();
    readout.clear();
    snaps = {};
    geometryWanted = true;
    repaint();
}

void TransformTool::apply(const MoveTool::Values& values, const juce::String& step)
{
    if (targets.empty()) return;
    if (step.isNotEmpty()) context.project.beginTransaction(step);
    const auto& first = targets.front().start;
    const auto ratio = [](float now, float was) { return std::abs(was) < 1.0e-6f ? 1.0f : now / was; };
    for (const auto& target : targets)
    {
        // The others as much as the first (each from where it was).
        MoveTool::Values next = target.start;
        next.x = target.start.x + (values.x - first.x);
        next.y = target.start.y + (values.y - first.y);
        next.angle = target.start.angle + (values.angle - first.angle);
        next.scale = target.start.scale * ratio(values.scale, first.scale);
        next.stretchX = target.start.stretchX * ratio(values.stretchX, first.stretchX);
        next.stretchY = target.start.stretchY * ratio(values.stretchY, first.stretchY);
        const std::pair<const char*, std::pair<float, float>> settings[] {
            { "x", { next.x, target.start.x } }, { "y", { next.y, target.start.y } }, { "angle", { next.angle, target.start.angle } },
            { "scale", { next.scale, target.start.scale } }, { "stretchX", { next.stretchX, target.start.stretchX } },
            { "stretchY", { next.stretchY, target.start.stretchY } } };
        for (const auto& [param, change] : settings)
        {
            const float value = Placement::limit(param, change.first);
            const bool changed = std::abs(value - change.second) > 1.0e-6f;
            // (A drag back to where it was puts that setting back too.)
            const bool stale = dragging != MoveTool::Handle::none
                            && std::abs(context.project.keyedPlacement(context.project.findClip(target.id), param, time) - value) > 1.0e-6f;
            if (changed || stale) context.processor.setPlacement(target.id, param, value);
        }
    }
}

bool TransformTool::keyPressed(const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    if (keysTaken && keysTaken()) return false;
    if (code != juce::KeyPress::leftKey && code != juce::KeyPress::rightKey && code != juce::KeyPress::upKey && code != juce::KeyPress::downKey)
        return false;
    refreshSnapshot();
    const auto frame = frameArea();
    if (!haveSelected || frame.getWidth() <= 0 || frame.getHeight() <= 0) return false;
    const float step = key.getModifiers().isShiftDown() ? 10.0f : 1.0f;
    const float dx = code == juce::KeyPress::leftKey ? -step : code == juce::KeyPress::rightKey ? step : 0.0f;
    const float dy = code == juce::KeyPress::upKey ? -step : code == juce::KeyPress::downKey ? step : 0.0f;
    // Moved as a drag of the body would (the linked clips with it).
    targets.clear();
    const auto primary = context.getPrimaryClip();
    juce::StringArray ids { primary };
    for (const auto& other : context.project.linkedClips(primary))
        if (TimingProject::kindOf(context.project.findClip(other).getParent()) != LayerKind::audio) ids.addIfNotAlreadyThere(other);
    for (const auto& clipId : ids)
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(clipId); index >= 0 && !layer.locked) // (A linked clip on a locked track stays.)
            {
                const auto& clip = layer.clips[(size_t)index];
                targets.push_back({ clipId, MoveTool::Values::of(clip.keys.empty() ? clip : clip.keyedAt(time)) });
            }
    auto values = MoveTool::Values::of(selected.clip);
    values.x += dx / (float)frame.getWidth();
    values.y += dy / (float)frame.getHeight();
    apply(values, "Nudge clip");
    targets.clear();
    geometryWanted = true;
    repaint();
    return true;
}
