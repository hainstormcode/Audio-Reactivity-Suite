// Timing Lab's window as a picture, for reviewing it (not a test).
//
//   TimingLabEditorSnapshot out.png [width] [height] [scenario]
//
// Scenarios: editor (as it opens), effects, text, transitions (and
// transitions-list: its back arrow pressed), design,
// masking, lyric, media, export, looks.
// SNAPSHOT_PROJECT=<.timinglab>: that project. SNAPSHOT_VIDEOS=<a.mp4,b.mov>:
// a new project with those clips in the media script, timed one after
// another. SNAPSHOT_SONG=<audio>: with that song. SNAPSHOT_LYRICS=<a|b|c>:
// lyric lines, timed two seconds apart. SNAPSHOT_TIME=<seconds>: the playhead.
// SNAPSHOT_KEY=<RRGGBB>: the video clips keyed with that colour.
#include "../Source/TimingEditor.h"
#include "../Source/TimingRender.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"

#include <iostream>

namespace
{
int dimension(const char* value, int fallback)
{
    return value == nullptr ? fallback : juce::jmax(320, juce::String(value).getIntValue());
}

void dispatch(int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil(milliseconds);
}

juce::File fromHere(const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile(path); }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    const auto output = argc > 1 ? fromHere(juce::String::fromUTF8(argv[1])) : juce::File("/private/tmp/TimingLab.png");
    const int width = dimension(argc > 2 ? argv[2] : nullptr, 1440);
    const int height = dimension(argc > 3 ? argv[3] : nullptr, 900);
    const juce::String scenario = argc > 4 ? juce::String::fromUTF8(argv[4]) : "editor";
    if (!output.getParentDirectory().createDirectory())
    {
        std::cerr << "Could not make " << output.getParentDirectory().getFullPathName() << "\n";
        return 1;
    }

    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    const auto get = [](const char* name) { return juce::SystemStats::getEnvironmentVariable(name, {}); };
    if (const auto project = get("SNAPSHOT_PROJECT"); project.isNotEmpty())
    {
        juce::File missing;
        const auto result = AppProject::load(fromHere(project), *processor, engine, missing);
        std::cout << (result.wasOk() ? "Opened " + project : "Could not open " + project + ": " + result.getErrorMessage()) << "\n";
    }
    if (const auto song = get("SNAPSHOT_SONG"); song.isNotEmpty())
        std::cout << (engine.loadAudioFile(fromHere(song)) ? "Loaded " : "Could not load ") << song << "\n";

    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto& editor = dynamic_cast<TimingEditor&>(*owner);
    editor.setSize(width, height);
    auto& context = editor.getContext();
    auto& timing = processor->getProject();

    if (const auto videos = get("SNAPSHOT_VIDEOS"); videos.isNotEmpty())
    {
        juce::Array<juce::File> files;
        for (const auto& path : juce::StringArray::fromTokens(videos, ",", "")) files.add(fromHere(path.trim()));
        editor.importVideos(files, context.getMediaLayer(), -1, 0.0);
    }
    if (const auto lines = get("SNAPSHOT_LYRICS"); lines.isNotEmpty())
    {
        auto& lyrics = processor->getLyricManager();
        int index = -1;
        for (const auto& line : juce::StringArray::fromTokens(lines, "|", "")) lyrics.addEvent(index++, line.trim());
        for (int i = 0; i < lyrics.getNumEvents(); ++i) lyrics.updateTiming(i, 0.5 + 2.0 * i);
    }
    dispatch(200);
    if (const auto time = get("SNAPSHOT_TIME"); time.isNotEmpty()) engine.setPlayPosition(time.getDoubleValue());

    // The first clip of a kind (video, text), on the timeline.
    const auto firstClip = [&timing](LayerKind kind)
    {
        for (const auto& layer : timing.getLayers())
            if (TimingProject::kindOf(layer) == kind)
                for (const auto& clip : layer)
                    if ((double)clip[TimingIds::start] >= 0.0) return clip[TimingIds::id].toString();
        return juce::String();
    };
    const auto video = firstClip(LayerKind::video);
    if (const auto colour = get("SNAPSHOT_KEY"); colour.isNotEmpty())
        for (const auto& layer : timing.getLayers())
            if (TimingProject::kindOf(layer) == LayerKind::video)
                for (const auto& clip : layer)
                {
                    ChromaKeySettings key;
                    key.on = true;
                    key.colour = juce::Colour((juce::uint32)(0xff000000u | (juce::uint32)colour.getHexValue32()));
                    timing.setClipChromaKey(clip[TimingIds::id].toString(), key);
                }
    if (scenario == "effects" && video.isNotEmpty()) context.selectClips({ video });
    else if (scenario == "text") context.selectClips({ firstClip(LayerKind::text) });
    else if (scenario == "transitions" || scenario == "transitions-list")
    {
        const auto layer = timing.findClip(video).getParent();
        if (layer.getNumChildren() >= 2)
        {
            const auto transition = timing.addTransition(layer[TimingIds::id].toString(), layer.getChild(0)[TimingIds::id].toString(),
                                                         layer.getChild(1)[TimingIds::id].toString(), TransitionKind::watercolor, 0.8);
            context.selectTransition(transition);
        }
        editor.showInspector(2);
        if (scenario == "transitions-list")
        {
            // Its back arrow pressed: the list of transitions.
            dispatch(200);
            std::function<juce::Button*(juce::Component&)> find = [&find](juce::Component& parent) -> juce::Button*
            {
                for (auto* child : parent.getChildren())
                {
                    if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getTitle() == "All transitions")
                        return button;
                    if (auto* found = find(*child)) return found;
                }
                return nullptr;
            };
            if (auto* back = find(editor); back != nullptr && back->onClick) back->onClick();
        }
    }
    else if (scenario == "design") editor.showInspector(3);
    else if (scenario == "quickstart") editor.setQuickStartOpen(true);
    else if (scenario == "masking" && video.isNotEmpty())
    {
        // A cut-out of the first clip, painted at the playhead (SNAPSHOT_STROKES:
        // "x,y x,y|x,y ..." as shares of the frame, "-" first: not the subject;
        // SNAPSHOT_RADIUS: their radius, a share of its height), tracked.
        // SNAPSHOT_CUTOUT=1: the cut-out as it shows, its clip's track hidden.
        context.maskClip(video);
        dispatch(200);
        auto& brush = editor.getProjectWindow().getMaskEditor();
        const auto subject = brush.getSubject();
        const auto strokes = get("SNAPSHOT_STROKES").isNotEmpty() ? get("SNAPSHOT_STROKES") : juce::String("0.5,0.3 0.5,0.7|0.4,0.5 0.6,0.5");
        const float radius = get("SNAPSHOT_RADIUS").isNotEmpty() ? get("SNAPSHOT_RADIUS").getFloatValue() : 0.03f;
        const auto snapshot = processor->getSnapshot();
        double keyTime = 0.0;
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(subject); index >= 0)
                if (const auto* media = snapshot->mediaOf(layer.clips[(size_t)index]))
                {
                    const auto& clip = layer.clips[(size_t)index];
                    const auto fps = Roto::gridFor(media->info).fps;
                    keyTime = ((double)Roto::frameAt(clip.sourceTimeAt(engine.getPlayPosition(), media->info.duration), fps) + 0.5) / fps;
                }
        if (get("SNAPSHOT_LIVE") == "1")
        {
            // Mid-stroke: the first stroke dragged with the mouse, not let go (the live cut shows).
            editor.getProjectWindow().getMaskEditor();
            auto& overlay = brush;
            dispatch(300);
            const auto snapshotNow = processor->getSnapshot();
            juce::AffineTransform toView;
            for (const auto& layer : snapshotNow->layers)
                if (const int index = layer.clipIndex(subject); index >= 0)
                    if (const auto* media = snapshotNow->mediaOf(layer.clips[(size_t)index]))
                        toView = juce::AffineTransform::scale((float)media->info.width, (float)media->info.height)
                                     .followedBy(TimingRender::placement(layer.clips[(size_t)index], media->info.width, media->info.height,
                                                                         overlay.getWidth(), overlay.getHeight()));
            auto points = Roto::Brush::strokeFromString(strokes.upToFirstOccurrenceOf("|", false, false)).points;
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const auto at = [&](juce::Point<float> share) { return share.transformedBy(toView); };
            const auto event = [&](juce::Point<float> p, bool dragged)
            {
                return juce::MouseEvent(source, p, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &overlay, &overlay, now,
                                        at(points.front()), now, 1, dragged);
            };
            if (const auto size = get("SNAPSHOT_BRUSH"); size.isNotEmpty()) overlay.setBrushSize(size.getFloatValue());
            overlay.mouseDown(event(at(points.front()), false));
            for (size_t i = 1; i < points.size(); ++i)
                for (int k = 1; k <= 8; ++k)
                {
                    overlay.mouseDrag(event(at(points[i - 1] + (points[i] - points[i - 1]) * ((float)k / 8.0f)), true));
                    dispatch(30);
                }
            dispatch(1500);
        }
        else
        for (auto part : juce::StringArray::fromTokens(strokes, "|", ""))
        {
            part = part.trim();
            auto stroke = Roto::Brush::strokeFromString(part.startsWith("-") ? part.substring(1) : part);
            stroke.keep = !part.startsWith("-");
            stroke.radius = radius;
            timing.beginTransaction("Paint");
            timing.addRotoStroke(subject, keyTime, stroke);
        }
        dispatch(200);
        juce::SharedResourcePointer<Roto::Tracker> tracker;
        tracker->waitUntilIdle(300000);
        if (get("SNAPSHOT_CUTOUT") == "1")
        {
            brush.edit({});
            timing.setLayerVisible(timing.findClip(video).getParent()[TimingIds::id].toString(), false);
        }
    }
    else if (scenario == "lyric") editor.getScripts().showTab(ScriptPanel::lyricTab);
    else if (scenario == "media") editor.getScripts().showTab(ScriptPanel::mediaTab);
    else if (scenario == "export") editor.openExportPanel();
    else if (scenario == "looks")
    {
        if (video.isNotEmpty()) context.selectClips({ video });
        if (context.openLooks) context.openLooks(false);
    }
    // The preview's frame and the stills come from threads of their own, and
    // the stills are asked for as the window paints (off screen, only here):
    // paint, wait, paint again.
    juce::Image picture(juce::Image::ARGB, width, height, true);
    for (int pass = 0; pass < 3; ++pass)
    {
        for (int i = 0; i < 12; ++i) dispatch(100);
        picture.clear(picture.getBounds());
        juce::Graphics g(picture);
        editor.paintEntireComponent(g, true);
    }
    output.deleteFile();
    juce::FileOutputStream out(output);
    if (out.failedToOpen() || !juce::PNGImageFormat().writeImageToStream(picture, out))
    {
        std::cerr << "Could not write " << output.getFullPathName() << "\n";
        return 1;
    }
    std::cout << "Wrote " << output.getFullPathName() << "\n";
    owner.reset();
    return 0;
}
