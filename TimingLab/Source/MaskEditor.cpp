#include "MaskEditor.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"
#include "SubjectModel.h"
#include "TimingRender.h"
#include <cmath>

using namespace TimingIds;

namespace
{
const juce::Colour paintInColour { 0xff5fd35f }, paintOutColour { 0xffff5a5a }, edgeColour { 0xffff4dff };
}

// The live cut: the frame cut again from the strokes so far, on a thread
// of its own (the newest asked for; those asked while it works are skipped).
class MaskEditor::LiveCut final : public juce::Thread
{
public:
    struct Job
    {
        juce::File media;
        Roto::Grid grid;
        juce::int64 frame = 0, before = -1;
        std::vector<Roto::Stroke> strokes;
        std::shared_ptr<const Roto::Matte> beforeMatte; // A neighbour's cut (or this frame's own) to correct; else from the strokes alone.
        float spread = 0.5f;
        int serial = 0;
        // Cut by the model (as the tracking is): the cut tracked to this frame
        // (else a neighbour's) for it to refine, or none.
        bool model = false;
        std::shared_ptr<const Roto::Matte> arrived;
    };

    explicit LiveCut(MaskEditor& editor) : juce::Thread("Masking brush live cut"), owner(&editor) { startThread(); }
    ~LiveCut() override
    {
        signalThreadShouldExit();
        notify();
        stopThread(5000);
    }

    void ask(Job job)
    {
        {
            const std::lock_guard<std::mutex> guard(lock);
            pending = std::move(job);
            waiting = true;
        }
        notify();
    }

    void run() override
    {
        while (!threadShouldExit())
        {
            Job job;
            {
                std::unique_lock<std::mutex> guard(lock);
                if (!waiting)
                {
                    guard.unlock();
                    wait(-1);
                    continue;
                }
                job = std::move(pending);
                waiting = false;
            }
            if (job.media != file || reader == nullptr)
            {
                juce::String error;
                reader = VideoReader::open(job.media, error);
                file = job.media;
                pictures.clear();
                encoded = nullptr;
                readSize = {};
            }
            if (reader == nullptr) continue;
            std::shared_ptr<const Roto::Matte> result;
            if (job.model)
            {
                // The frame encoded once (the slow part), cut again as strokes come.
                const auto size = Roto::readSizeFor(job.grid, true);
                if (size != readSize)
                {
                    reader->setMaximumSize(size.x, size.y);
                    readSize = size;
                    pictures.clear();
                    encoded = nullptr;
                }
                if (encoded == nullptr || encodedFrame != job.frame || encodedGrid.width != job.grid.width || encodedGrid.height != job.grid.height)
                {
                    juce::Image image;
                    reader->readFrame(Roto::readTime(job.frame, job.grid.fps), image);
                    encoded = Roto::encodeForModel(image);
                    encodedPicture = Roto::Picture::fromImage(image, job.grid.width, job.grid.height);
                    encodedFrame = job.frame;
                    encodedGrid = job.grid;
                }
                if (encoded != nullptr)
                    result = std::make_shared<const Roto::Matte>(Roto::modelCut(*encoded, encodedPicture, job.strokes, job.arrived.get(), job.spread));
            }
            if (result == nullptr)
            {
                const juce::Point<int> size { job.grid.width, job.grid.height };
                if (size != readSize)
                {
                    reader->setMaximumSize(size.x, size.y);
                    readSize = size;
                    pictures.clear();
                }
                const auto read = [&](juce::int64 frame) -> const Roto::Picture&
                {
                    if (const auto found = pictures.find(frame); found != pictures.end()) return found->second;
                    if (pictures.size() > 3) pictures.clear();
                    juce::Image image;
                    reader->readFrame(Roto::readTime(frame, job.grid.fps), image);
                    return pictures[frame] = Roto::Picture::fromImage(image, job.grid.width, job.grid.height);
                };
                const auto picture = read(job.frame);
                auto matte = job.beforeMatte != nullptr
                                 ? Roto::cutFromPrevious(read(job.before), *job.beforeMatte, picture, &job.strokes, nullptr, job.spread)
                                 : Roto::cutFromStrokes(picture, job.strokes, 2, job.spread);
                result = std::make_shared<const Roto::Matte>(std::move(matte));
            }
            juce::MessageManager::callAsync([safe = owner, frame = job.frame, grid = job.grid, result, strokes = job.strokes]
            {
                if (safe == nullptr) return;
                safe->liveMatte = result;
                safe->liveStrokes = strokes;
                safe->liveFrame = frame;
                safe->liveGrid = grid;
                safe->shownFrame = -1; // Shown again.
                safe->repaint();
            });
        }
    }

private:
    juce::Component::SafePointer<MaskEditor> owner;
    std::mutex lock;
    Job pending;
    bool waiting = false;
    juce::File file;
    std::unique_ptr<VideoReader> reader;
    juce::Point<int> readSize;
    std::map<juce::int64, Roto::Picture> pictures;
    // The frame the model has encoded.
    std::shared_ptr<const Roto::ModelFrame> encoded;
    Roto::Picture encodedPicture;
    juce::int64 encodedFrame = -1;
    Roto::Grid encodedGrid;
};

MaskEditor::MaskEditor(TimingContext& c) : context(c)
{
    live = std::make_unique<LiveCut>(*this);
    setTitle("Masking brush");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    context.project.addChangeListener(this);
}

MaskEditor::~MaskEditor()
{
    live.reset();
    context.project.removeChangeListener(this);
}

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
    liveMatte = nullptr;
    liveFrame = -1;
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
        const auto clip = layer.clips[(size_t)index].keyedAt(playhead); // (Its placement keyframed: where it is now.)
        const auto* media = snapshot->mediaOf(clip);
        if (media == nullptr || media->info.width <= 0 || media->info.height <= 0) return map;
        map.valid = true;
        map.shown = layer.visible;
        map.clip = clip;
        map.onClip = playhead >= clip.start && playhead < clip.end;
        map.sourceTime = clip.sourceTimeAt(juce::jlimit(clip.start, clip.end, playhead), media->info.duration);
        map.fps = clip.roto != nullptr ? clip.roto->grid.fps : Roto::gridFor(media->info).fps;
        map.frame = Roto::frameAt(map.sourceTime, map.fps);
        // The frame the preview shows (as the tracker numbers them), once it
        // has drawn this moment: strokes go on the picture painted on.
        if (juce::int64 shown = 0; context.shownFrameOf && context.shownFrameOf(subject, playhead, shown)) map.frame = shown;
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
    state.hidden = !map.shown;
    state.sourceTime = map.sourceTime;
    state.clipStart = map.clip.start;
    state.clipEnd = map.clip.end;
    const auto brush = TimingProject::clipBrush(subjectClip());
    state.painted = !brush.empty();
    state.keys = (int)brush.keys.size();
    state.keyHere = keyAt(brush, map) != nullptr;
    state.baseHere = state.keyHere && brush.baseTime >= 0.0 && Roto::frameAt(brush.baseTime, map.fps) == map.frame;
    state.oldOutline = !state.painted && !map.clip.mask.empty();
    state.smart = Roto::Model::usable() && (map.clip.roto == nullptr || map.clip.roto->model);
    // (Installed but not running: why, for the brush's hint. Quick: it does not load the model.)
    if (!state.smart && Roto::Model::installed()) state.modelProblem = Roto::Model::problem();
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
    if (const auto* key = keyAt(brush, map); map.valid && key != nullptr)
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

void MaskEditor::showMatte(const Roto::Matte& matte, const Roto::Grid& grid)
{
    shownCut = true;
    const int w = grid.width, h = grid.height;
    dimmed = juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData pixels(dimmed, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (matte[(size_t)y * (size_t)w + (size_t)x] <= 127) pixels.setPixelColour(x, y, juce::Colours::black.withAlpha(0.55f));
    }
    // The edge: between each pixel in and its neighbour out.
    edge.clear();
    const auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && matte[(size_t)y * (size_t)w + (size_t)x] > 127; };
    for (int y = 0; y <= h; ++y)
        for (int x = 0; x <= w; ++x)
        {
            if (in(x, y) != in(x - 1, y) && y < h) { edge.startNewSubPath((float)x, (float)y); edge.lineTo((float)x, (float)y + 1.0f); }
            if (in(x, y) != in(x, y - 1) && x < w) { edge.startNewSubPath((float)x, (float)y); edge.lineTo((float)x + 1.0f, (float)y); }
        }
}

namespace
{
// The stretch a frame's cut came from (that of the frame before it, towards the base), or 0.
juce::uint64 stretchOf(const Roto::Plan& plan, juce::int64 frame)
{
    if (plan.base < 0) return 0;
    const auto baseFrame = plan.keyFrames[(size_t)plan.base];
    if (frame == baseFrame) return 0;
    const int index = plan.spanOf(frame + (frame > baseFrame ? -1 : 1));
    return index >= 0 ? plan.spans[(size_t)index].hash : 0;
}
}

void MaskEditor::updateCut(const Mapping& map)
{
    const auto planId = map.clip.roto != nullptr ? map.clip.roto->id : 0;
    // The live cut while painting, and after, until tracking has this frame
    // for the strokes as they are now.
    const auto tracked = map.clip.roto != nullptr ? tracker->matte(*map.clip.roto, map.frame) : nullptr;
    // The live cut is shown only for the strokes it was cut from: undone (or
    // another stroke added), this frame is cut again from what is there now.
    const auto brush = TimingProject::clipBrush(subjectClip());
    const auto* here = keyAt(brush, map);
    if (tracked != nullptr && here == nullptr)
    {
        heldMatte = tracked;
        heldFrame = map.frame;
        heldHash = stretchOf(*map.clip.roto, map.frame);
    }
    const bool liveCurrent = !painting.empty() || (here != nullptr ? here->strokes == liveStrokes : liveStrokes.empty());
    const bool useLive = liveMatte != nullptr && liveFrame == map.frame && liveCurrent
                      && (!painting.empty() || planId == livePlan || tracked == nullptr);
    // The cut shown for this frame's strokes, once painting stops: kept with
    // them, so tracking uses it as it is and the frame always comes back as
    // it looked here (it is never cut again differently on the way back).
    if (useLive && painting.empty() && here != nullptr && here->cut == nullptr && here->strokes == liveStrokes
        && liveMatte->size() == (size_t)liveGrid.width * (size_t)liveGrid.height)
    {
        juce::Component::SafePointer<MaskEditor> safe(this);
        juce::MessageManager::callAsync([safe, clip = subject, time = here->time, matte = liveMatte, grid = liveGrid, strokes = liveStrokes]
        {
            if (safe == nullptr || safe->subject != clip) return;
            // (Still those strokes: not undone or added to meanwhile.)
            const auto brush = TimingProject::clipBrush(safe->subjectClip());
            for (const auto& key : brush.keys)
                if (std::abs(key.time - time) < 1.0e-3 && key.cut == nullptr && key.strokes == strokes)
                    safe->context.project.setRotoCut(clip, time, *matte, grid.width, grid.height);
        });
    }
    if (!useLive && tracked == nullptr && here != nullptr && painting.empty() && (askedPlan != planId || askedFrame != map.frame))
        askCutHere(map);
    const auto key = useLive ? ~(juce::uint64)liveSerial : planId;
    if (key == shownPlan && map.frame == shownFrame && (shownCut || (!useLive && tracked == nullptr && planId == 0))) return;
    shownPlan = key;
    shownFrame = map.frame;
    shownCut = false;
    dimmed = {};
    edge.clear();
    if (useLive) showMatte(*liveMatte, liveGrid);
    else if (tracked != nullptr) showMatte(*tracked, map.clip.roto->grid);
    if (!useLive && liveFrame != map.frame) liveMatte = nullptr;
}

void MaskEditor::askLiveCut(const Mapping& map)
{
    if (!map.valid || painting.empty()) return;
    const auto snapshot = context.processor.getSnapshot();
    const auto* media = snapshot->mediaOf(map.clip);
    if (media == nullptr) return;
    LiveCut::Job job;
    job.media = media->file;
    job.grid = map.clip.roto != nullptr ? map.clip.roto->grid : Roto::gridFor(media->info);
    job.frame = map.frame;
    const auto brush = TimingProject::clipBrush(subjectClip());
    job.spread = brush.spread;
    if (const auto* key = keyAt(brush, map)) job.strokes = key->strokes;
    Roto::Stroke stroke;
    stroke.keep = paintingKeep;
    stroke.radius = brushSize / map.frameHeight;
    stroke.points = painting;
    job.strokes.push_back(stroke);
    // A correction (a frame other than the base): the cut there (that
    // arrived from the frame before it, towards the base) with the strokes.
    if (const auto& plan = map.clip.roto; plan != nullptr && plan->base >= 0 && plan->keyFrames[(size_t)plan->base] != map.frame)
    {
        const int toward = map.frame > plan->keyFrames[(size_t)plan->base] ? -1 : 1;
        if (auto before = tracker->matte(*plan, map.frame + toward); before != nullptr)
        {
            job.before = map.frame + toward;
            job.beforeMatte = before;
        }
        else if (auto own = tracker->matte(*plan, map.frame); own != nullptr)
        {
            job.before = map.frame;
            job.beforeMatte = own;
        }
    }
    // With the model (as the tracking is): a correction refines the cut
    // tracked to this frame (else the one before it, towards the base).
    job.model = Roto::Model::usable() && (map.clip.roto == nullptr || map.clip.roto->model);
    if (job.model && job.beforeMatte != nullptr)
    {
        job.arrived = arrivedAt(map);
        if (job.arrived == nullptr) job.arrived = job.beforeMatte;
    }
    job.serial = ++liveSerial;
    livePlan = map.clip.roto != nullptr ? map.clip.roto->id : 0;
    live->ask(std::move(job));
}



std::shared_ptr<const Roto::Matte> MaskEditor::arrivedAt(const Mapping& map)
{
    const auto& plan = map.clip.roto;
    if (plan == nullptr) return nullptr;
    if (auto own = tracker->matte(*plan, map.frame)) return own;
    const auto hash = stretchOf(*plan, map.frame);
    if (heldMatte != nullptr && heldFrame == map.frame && hash != 0 && hash == heldHash) return heldMatte;
    return nullptr;
}

const Roto::Key* MaskEditor::keyAt(const Roto::Brush& brush, const Mapping& map)
{
    for (const auto& key : brush.keys)
        if (Roto::frameAt(key.time, map.fps) == map.frame) return &key;
    return nullptr;
}

void MaskEditor::askCutHere(const Mapping& map)
{
    const auto snapshot = context.processor.getSnapshot();
    const auto* media = snapshot->mediaOf(map.clip);
    const auto brush = TimingProject::clipBrush(subjectClip());
    const auto* key = keyAt(brush, map);
    if (media == nullptr || key == nullptr) return;
    askedPlan = map.clip.roto != nullptr ? map.clip.roto->id : 0;
    askedFrame = map.frame;
    LiveCut::Job job;
    job.media = media->file;
    job.grid = map.clip.roto != nullptr ? map.clip.roto->grid : Roto::gridFor(media->info);
    job.frame = map.frame;
    job.spread = brush.spread;
    job.strokes = key->strokes;
    if (const auto& plan = map.clip.roto; plan != nullptr && plan->base >= 0 && plan->keyFrames[(size_t)plan->base] != map.frame)
    {
        const int toward = map.frame > plan->keyFrames[(size_t)plan->base] ? -1 : 1;
        if (auto before = tracker->matte(*plan, map.frame + toward); before != nullptr)
        {
            job.before = map.frame + toward;
            job.beforeMatte = before;
        }
    }
    // With the model (as the tracking is): a correction refines the cut
    // tracked to this frame (else the one before it, towards the base).
    job.model = Roto::Model::usable() && (map.clip.roto == nullptr || map.clip.roto->model);
    if (job.model && job.beforeMatte != nullptr)
    {
        job.arrived = arrivedAt(map);
        if (job.arrived == nullptr) job.arrived = job.beforeMatte;
    }
    job.serial = ++liveSerial;
    livePlan = askedPlan;
    live->ask(std::move(job));
}

bool MaskEditor::showsCutNow()
{
    const auto map = mapping();
    if (!map.valid || !map.onClip) return false;
    updateCut(map);
    return shownCut && dimmed.isValid();
}

void MaskEditor::paint(juce::Graphics& g)
{
    const auto map = mapping();
    // Its track hidden: nothing over the preview (the clip under it shows, for reference).
    if (!map.valid || !map.shown) return;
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
    if (shownCut && dimmed.isValid())
    {
        const struct { int width, height; } grid { dimmed.getWidth(), dimmed.getHeight() };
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
    // This frame's strokes, and the one being painted: thin lines where they
    // went (the selection itself shows what they took in).
    const auto drawStroke = [&](const std::vector<juce::Point<float>>& points, bool keep, float alpha)
    {
        if (points.empty()) return;
        juce::Path line;
        line.startNewSubPath(points.front().transformedBy(map.toView));
        for (size_t i = 1; i < points.size(); ++i) line.lineTo(points[i].transformedBy(map.toView));
        if (points.size() == 1) line.lineTo(points.front().transformedBy(map.toView).translated(0.5f, 0.0f));
        g.setColour(juce::Colours::black.withAlpha(alpha * 0.6f));
        g.strokePath(line, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour((keep ? paintInColour : paintOutColour).withAlpha(alpha));
        g.strokePath(line, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    const auto brush = TimingProject::clipBrush(subjectClip());
    if (const auto* key = keyAt(brush, map))
        for (const auto& stroke : key->strokes) drawStroke(stroke.points, stroke.keep, 0.7f);
    drawStroke(painting, paintingKeep, 1.0f);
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
    // What to do now (and how it is cut: by the model, or by colours alone).
    const auto state = getState();
    const juce::String how = state.smart ? "  |  Smart masking (SAM 2)"
                           : state.modelProblem.isNotEmpty() ? "  |  Basic masking (the smart model could not start: " + state.modelProblem + ")"
                                                             : "  |  Basic masking (the smart model isn't installed)";
    if (!painting.empty())
        chip(paintingKeep ? "Drag over the subject: the selection grows as you go" : "Drag over what is not the subject: the selection shrinks",
             LyricTheme::text);
    else if (!state.painted)
        chip(state.oldOutline ? "Painting replaces the outline drawn point by point: paint inside the subject"
                              : "Drag inside the subject: the selection grows as you go (Option: over what is not it). Command-drag or [ ] sizes the brush" + how,
             LyricTheme::text);
    else if (!shownCut)
        chip(state.tracking ? "Tracking... " + juce::String(juce::roundToInt(state.progress * 100.0f)) + "%" : "Not tracked here yet",
             LyricTheme::muted);
    else if (state.tracking)
        chip("Tracking through the clip: " + juce::String(juce::roundToInt(state.progress * 100.0f)) + "%", LyricTheme::muted);
    else
        chip((state.keyHere ? (state.baseHere ? "Strokes here (tracking starts here)" : "Strokes here: they correct the cut on from this frame")
                            : "Tracked. Paint here to correct the cut (Option: take away)") + how,
             LyricTheme::text);
}

// --- The mouse -----------------------------------------------------------------------------------------------

void MaskEditor::mouseMove(const juce::MouseEvent& e)
{
    mouse = e.position;
    mouseInside = true;
    const auto map = mapping();
    setMouseCursor(map.onClip && map.shown ? juce::MouseCursor::NoCursor : juce::MouseCursor::NormalCursor);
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
    if (!map.valid || !map.onClip || !map.shown || e.mods.isPopupMenu()) return;
    if (e.mods.isCommandDown())
    {
        sizing = true;
        sizingFrom = brushSize;
        return;
    }
    paintingKeep = !e.mods.isAltDown();
    painting = { e.position.transformedBy(map.toView.inverted()) };
    askLiveCut(map);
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
    {
        painting.push_back(e.position.transformedBy(map.toView.inverted()));
        askLiveCut(map);
    }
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
