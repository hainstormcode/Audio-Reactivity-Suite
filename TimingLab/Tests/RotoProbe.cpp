// The masking brush on a video file, for tuning it: strokes on one frame,
// tracked by the tracker the app uses (with its model, SAM 2, when it is
// installed; CLASSIC=1: without) for a stretch of the file; a sheet of the
// frames cut (the subject bright, the rest dimmed, its edge in magenta, the
// strokes on the first) and how long it took. SPREAD=0..1 sets the spread.
//   TimingLabRotoProbe video.mp4 startSeconds seconds "x,y x,y ..." radius out.png [shots]
// Strokes are split by "|" ("-" first: what is not the subject).
// A clip's strokes as saved (a project's state, as XML), each painted frame
// cut as while painting and as tracked, side by side, with how much of each
// stroke's middle each took in (strokes the cut left out are named):
//   TimingLabRotoProbe --clip state.xml clipId outFolder
// A correction (the painted frame at keyTime) replayed: the cut before it,
// while painting, and tracked after, and how far each moved:
//   TimingLabRotoProbe --edit state.xml clipId keyTime outFolder
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include "../Source/SubjectModel.h"
#include "../Source/SubjectTracker.h"
#include "../Source/TimingProject.h"
#include "../Source/VideoReader.h"
#include <iostream>

namespace
{
// A matte (and strokes) over the picture: the subject bright, the rest dimmed, its edge magenta.
juce::Image sheetOf(const Roto::Picture& p, const Roto::Matte& m, const std::vector<Roto::Stroke>& strokes)
{
    std::vector<juce::uint8> keep, remove;
    Roto::rasterise(strokes, p.width, p.height, keep, remove);
    juce::Image image(juce::Image::ARGB, p.width, p.height, true, juce::SoftwareImageType());
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
        {
            const size_t i = (size_t)y * (size_t)p.width + (size_t)x;
            const bool in = m[i] > 127;
            const bool edge = (x > 0 && (m[i - 1] > 127) != in) || (y > 0 && (m[i - (size_t)p.width] > 127) != in);
            const float k = in ? 1.0f : 0.35f;
            auto c = juce::Colour::fromRGB((juce::uint8)(p.rgb[i * 3] * k), (juce::uint8)(p.rgb[i * 3 + 1] * k), (juce::uint8)(p.rgb[i * 3 + 2] * k));
            if (keep[i] == 2) c = c.interpolatedWith(juce::Colours::lime, 0.6f);
            if (remove[i] == 2) c = c.interpolatedWith(juce::Colours::red, 0.6f);
            if (edge) c = juce::Colour(0xffff40ff);
            image.setPixelAt(x, y, c);
        }
    return image;
}

int replayClip(const juce::File& stateFile, const juce::String& clipId, const juce::File& outFolder)
{
    const auto state = juce::XmlDocument::parse(stateFile);
    if (state == nullptr) { std::cout << "can't read " << stateFile.getFullPathName() << "\n"; return 1; }
    const juce::XmlElement* clipXml = nullptr;
    const juce::XmlElement* mediaXml = nullptr;
    std::function<void(const juce::XmlElement&)> find = [&](const juce::XmlElement& e)
    {
        if (e.hasTagName("Clip") && e.getStringAttribute("id") == clipId) clipXml = &e;
        for (auto* child : e.getChildIterator()) find(*child);
    };
    find(*state);
    if (clipXml == nullptr) { std::cout << "no clip " << clipId << "\n"; return 1; }
    std::function<void(const juce::XmlElement&)> findMedia = [&](const juce::XmlElement& e)
    {
        if (e.hasTagName("Item") && e.getStringAttribute("id") == clipXml->getStringAttribute("media")) mediaXml = &e;
        for (auto* child : e.getChildIterator()) findMedia(*child);
    };
    findMedia(*state);
    if (mediaXml == nullptr) { std::cout << "no media for the clip\n"; return 1; }
    const juce::File file(mediaXml->getStringAttribute("path"));
    const auto clip = juce::ValueTree::fromXml(*clipXml);
    const auto brush = TimingProject::clipBrush(clip);
    const double in = clipXml->getDoubleAttribute("in"), length = clipXml->getDoubleAttribute("end") - clipXml->getDoubleAttribute("start");
    const double speed = clipXml->getDoubleAttribute("speed", 1.0);
    juce::String error;
    auto reader = VideoReader::open(file, error);
    if (reader == nullptr) { std::cout << error << "\n"; return 1; }
    const auto plan = Roto::makePlan(file, reader->getInfo(), brush, in, in + length * speed + 0.05);
    if (plan == nullptr) { std::cout << "no plan\n"; return 1; }
    std::cout << (plan->model ? "with the model" : "without the model (" + Roto::Model::problem() + ")") << ", grid " << plan->grid.width << " x "
              << plan->grid.height << ", " << plan->keys.size() << " painted frames, spread " << plan->spread << "\n";
    juce::SharedResourcePointer<Roto::Tracker> tracker;
#if JUCE_MAC
    // (Core ML prepares in the background: waited for, so its speed is what is measured.)
    if (plan->model && std::getenv("TIMINGLAB_MODEL_CPU") == nullptr)
    {
        Roto::Model::available();
        const auto waiting = juce::Time::getMillisecondCounterHiRes();
        while (!Roto::Model::accelerated() && juce::Time::getMillisecondCounterHiRes() - waiting < 300000.0) juce::Thread::sleep(100);
        std::cout << (Roto::Model::accelerated() ? "Core ML ready after " : "no Core ML after ")
                  << juce::String((juce::Time::getMillisecondCounterHiRes() - waiting) / 1000.0, 1) << " s\n";
    }
#endif
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    tracker->track(plan, "probe");
    tracker->waitUntilIdle(3600000);
    const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    std::cout << "tracked in " << juce::String(took, 1) << " s (" << juce::String(took * 1000.0 / juce::jmax<double>(1, (double)plan->frameCount()), 0)
              << " ms a frame)\n";
    {
        // The live cut's speed: a frame encoded, then a stroke answered.
        juce::Image image;
        reader->setMaximumSize(Roto::readSizeFor(plan->grid, true).x, Roto::readSizeFor(plan->grid, true).y);
        reader->readFrame(Roto::readTime(plan->keyFrames[0], plan->grid.fps), image);
        const auto e0 = juce::Time::getMillisecondCounterHiRes();
        const auto encoded = Roto::encodeForModel(image);
        const auto e1 = juce::Time::getMillisecondCounterHiRes();
        if (encoded != nullptr)
            Roto::modelCut(*encoded, Roto::Picture::fromImage(image, plan->grid.width, plan->grid.height), plan->keys[0].strokes, nullptr, plan->spread);
        const auto e2 = juce::Time::getMillisecondCounterHiRes();
        std::cout << "while painting: a frame encoded in " << juce::String(e1 - e0, 0) << " ms, its strokes cut in " << juce::String(e2 - e1, 0) << " ms\n";
    }
    const auto& grid = plan->grid;
    outFolder.createDirectory();
    const auto size = Roto::readSizeFor(grid, plan->model);
    reader->setMaximumSize(size.x, size.y);
    const auto baseFrame = plan->keyFrames[(size_t)plan->base];
    int lostLive = 0, lostTracked = 0, strokesAll = 0, lostOn = 0, carried = 0;
    for (size_t k = 0; k < plan->keys.size(); ++k)
    {
        const auto frame = plan->keyFrames[k];
        const auto& strokes = plan->keys[k].strokes;
        juce::Image image;
        reader->readFrame(Roto::readTime(frame, grid.fps), image);
        const auto picture = Roto::Picture::fromImage(image, grid.width, grid.height);
        // As while painting: the base from its strokes; a correction refines what the frame before (towards the base) had.
        std::shared_ptr<const Roto::Matte> arrived;
        if (frame != baseFrame) arrived = tracker->matte(*plan, frame + (frame > baseFrame ? -1 : 1));
        Roto::Matte live;
        if (plan->model)
        {
            const auto encoded = Roto::encodeForModel(image);
            if (encoded != nullptr) live = Roto::modelCut(*encoded, picture, strokes, arrived.get(), plan->spread);
        }
        // Two frames on (away from the base): what the strokes took, carried there (if it is not painted too).
        const auto onFrame = frame + (frame >= baseFrame ? 2 : -2);
        const bool onPainted = std::find(plan->keyFrames.begin(), plan->keyFrames.end(), onFrame) != plan->keyFrames.end()
                            || std::find(plan->keyFrames.begin(), plan->keyFrames.end(), onFrame - (frame >= baseFrame ? 1 : -1)) != plan->keyFrames.end();
        const auto onPtr = onPainted ? nullptr : tracker->matte(*plan, onFrame);
        const auto trackedPtr = tracker->matte(*plan, frame);
        const Roto::Matte tracked = trackedPtr != nullptr ? *trackedPtr : Roto::Matte((size_t)grid.width * grid.height, 0);
        if (live.empty()) live = tracked;
        juce::String report;
        // (What each stroke says as painted: later strokes over earlier ones.)
        std::vector<juce::uint8> allKeep, allRemove;
        Roto::rasterise(strokes, grid.width, grid.height, allKeep, allRemove);
        for (size_t s = 0; s < strokes.size(); ++s)
        {
            if (!strokes[s].keep) continue;
            std::vector<juce::uint8> keep, remove;
            Roto::rasterise({ strokes[s] }, grid.width, grid.height, keep, remove);
            int core = 0, inLive = 0, inTracked = 0, inOn = 0;
            for (size_t i = 0; i < keep.size(); ++i)
                if (keep[i] == 2 && allKeep[i] == 2)
                {
                    ++core;
                    inLive += live[i] > 127 ? 1 : 0;
                    inTracked += tracked[i] > 127 ? 1 : 0;
                    // (Near: within a few pixels, as things move a little.)
                    if (onPtr != nullptr)
                    {
                        const int x = (int)(i % (size_t)grid.width), y = (int)(i / (size_t)grid.width);
                        bool near = false;
                        for (int dy = -4; dy <= 4 && !near; ++dy)
                            for (int dx = -4; dx <= 4 && !near; ++dx)
                            {
                                const int nx = x + dx, ny = y + dy;
                                near = nx >= 0 && ny >= 0 && nx < grid.width && ny < grid.height && (*onPtr)[(size_t)ny * (size_t)grid.width + (size_t)nx] > 127;
                            }
                        inOn += near ? 1 : 0;
                    }
                }
            if (core == 0) continue;
            ++strokesAll;
            const double a = (double)inLive / core, b = (double)inTracked / core;
            lostLive += a < 0.5 ? 1 : 0;
            lostTracked += b < 0.5 ? 1 : 0;
            const double c = onPtr != nullptr ? (double)inOn / core : 1.0;
            carried += onPtr != nullptr ? 1 : 0;
            lostOn += c < 0.5 ? 1 : 0;
            if (c < 0.5)
                report << "  stroke " << (int)s << " at " << juce::String(strokes[s].points[0].x, 3) << "," << juce::String(strokes[s].points[0].y, 3)
                       << ": gone two frames on (" << juce::String(c, 2) << ")\n";
            if (a < 0.5 || b < 0.5)
                report << "  stroke " << (int)s << " at " << juce::String(strokes[s].points[0].x, 3) << "," << juce::String(strokes[s].points[0].y, 3)
                       << ": painting " << juce::String(a, 2) << ", tracked " << juce::String(b, 2) << "\n";
        }
        std::cout << "frame " << frame << (frame == baseFrame ? " (base)" : "") << ": " << strokes.size() << " strokes\n" << report;
        // While painting | tracked | two frames on (if not painted).
        juce::Image pair(juce::Image::ARGB, grid.width * 3 + 8, grid.height, true, juce::SoftwareImageType());
        {
            juce::Graphics g(pair);
            g.drawImageAt(sheetOf(picture, live, strokes), 0, 0);
            g.drawImageAt(sheetOf(picture, tracked, strokes), grid.width + 4, 0);
            if (onPtr != nullptr)
            {
                juce::Image onImage;
                reader->readFrame(Roto::readTime(onFrame, grid.fps), onImage);
                g.drawImageAt(sheetOf(Roto::Picture::fromImage(onImage, grid.width, grid.height), *onPtr, {}), grid.width * 2 + 8, 0);
            }
        }
        const auto out = outFolder.getChildFile("frame" + juce::String(frame) + ".png");
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(pair, stream);
    }
    std::cout << "strokes left out: while painting " << lostLive << ", tracked " << lostTracked << " of " << strokesAll << "; two frames on, "
              << lostOn << " of " << carried << "\n";
    return 0;
}

// A correction replayed: a painted frame (at keyTime) left out, then painted
// as in the app; the cut there before, while painting, and tracked after,
// with how far each moved from the cut before (its middle, in grid pixels).
int replayEdit(const juce::File& stateFile, const juce::String& clipId, double keyTime, const juce::File& outFolder)
{
    const auto state = juce::XmlDocument::parse(stateFile);
    if (state == nullptr) return 1;
    const juce::XmlElement* clipXml = nullptr;
    const juce::XmlElement* mediaXml = nullptr;
    std::function<void(const juce::XmlElement&)> find = [&](const juce::XmlElement& e)
    {
        if (e.hasTagName("Clip") && e.getStringAttribute("id") == clipId) clipXml = &e;
        for (auto* child : e.getChildIterator()) find(*child);
    };
    find(*state);
    if (clipXml == nullptr) return 1;
    std::function<void(const juce::XmlElement&)> findMedia = [&](const juce::XmlElement& e)
    {
        if (e.hasTagName("Item") && e.getStringAttribute("id") == clipXml->getStringAttribute("media")) mediaXml = &e;
        for (auto* child : e.getChildIterator()) findMedia(*child);
    };
    findMedia(*state);
    if (mediaXml == nullptr) return 1;
    const juce::File file(mediaXml->getStringAttribute("path"));
    const auto clip = juce::ValueTree::fromXml(*clipXml);
    const auto brush = TimingProject::clipBrush(clip);
    const double in = clipXml->getDoubleAttribute("in"), length = clipXml->getDoubleAttribute("end") - clipXml->getDoubleAttribute("start");
    const double speed = clipXml->getDoubleAttribute("speed", 1.0);
    juce::String error;
    auto reader = VideoReader::open(file, error);
    if (reader == nullptr) return 1;
    auto before = brush;
    Roto::Key edit;
    for (auto it = before.keys.begin(); it != before.keys.end(); ++it)
        if (std::abs(it->time - keyTime) < 1.0e-4) { edit = *it; before.keys.erase(it); break; }
    if (edit.strokes.empty()) { std::cout << "no key at " << keyTime << "\n"; return 1; }
    const auto planA = Roto::makePlan(file, reader->getInfo(), before, in, in + length * speed + 0.05);
    const auto planB = Roto::makePlan(file, reader->getInfo(), brush, in, in + length * speed + 0.05);
    juce::SharedResourcePointer<Roto::Tracker> tracker;
    tracker->track(planA, "a");
    tracker->waitUntilIdle(3600000);
    const auto& grid = planA->grid;
    const auto frame = Roto::frameAt(keyTime, grid.fps);
    const auto baseFrame = planA->keyFrames[(size_t)planA->base];
    const auto beforeCut = tracker->matte(*planA, frame);
    if (beforeCut == nullptr) return 1;
    reader->setMaximumSize(Roto::readSizeFor(grid, true).x, Roto::readSizeFor(grid, true).y);
    juce::Image image;
    reader->readFrame(Roto::readTime(frame, grid.fps), image);
    const auto picture = Roto::Picture::fromImage(image, grid.width, grid.height);
    const auto encoded = Roto::encodeForModel(image);
    if (encoded == nullptr) return 1;
    // While painting (the frame's own cut arrived), and as the editor asks
    // again once the stroke is in (the frame not tracked yet: the one before).
    const auto live = Roto::modelCut(*encoded, picture, edit.strokes, beforeCut.get(), planA->spread);
    const auto neighbour = tracker->matte(*planA, frame + (frame > baseFrame ? -1 : 1));
    const auto again = neighbour != nullptr ? Roto::modelCut(*encoded, picture, edit.strokes, neighbour.get(), planA->spread) : live;
    tracker->track(planB, "b");
    tracker->waitUntilIdle(3600000);
    const auto afterPtr = tracker->matte(*planB, frame);
    const auto after = afterPtr != nullptr ? *afterPtr : Roto::Matte(live.size(), 0);
    const auto middle = [&](const Roto::Matte& m)
    {
        double sx = 0, sy = 0, c = 0;
        for (int y = 0; y < grid.height; ++y)
            for (int x = 0; x < grid.width; ++x)
                if (m[(size_t)y * (size_t)grid.width + (size_t)x] > 127) { sx += x; sy += y; ++c; }
        return juce::Point<double>(sx / juce::jmax(1.0, c), sy / juce::jmax(1.0, c));
    };
    const auto iou = [&](const Roto::Matte& a, const Roto::Matte& b)
    {
        double i = 0, u = 0;
        for (size_t k = 0; k < a.size(); ++k) { i += (a[k] > 127 && b[k] > 127); u += (a[k] > 127 || b[k] > 127); }
        return u > 0 ? i / u : 1.0;
    };
    const auto m0 = middle(*beforeCut);
    const auto say = [&](const char* name, const Roto::Matte& m)
    {
        const auto d = middle(m) - m0;
        std::cout << "  " << name << ": moved " << juce::String(d.x, 1) << "," << juce::String(d.y, 1) << " px, IoU with before " << juce::String(iou(m, *beforeCut), 3) << "\n";
    };
    std::cout << "frame " << frame << " (grid " << grid.width << " x " << grid.height << ")\n";
    say("while painting", live);
    say("if the frame before arrived instead", again);
    say("tracked after", after);
    juce::Image sheet(juce::Image::ARGB, grid.width * 4 + 12, grid.height, true, juce::SoftwareImageType());
    {
        juce::Graphics g(sheet);
        g.drawImageAt(sheetOf(picture, *beforeCut, {}), 0, 0);
        g.drawImageAt(sheetOf(picture, live, edit.strokes), grid.width + 4, 0);
        g.drawImageAt(sheetOf(picture, again, edit.strokes), grid.width * 2 + 8, 0);
        g.drawImageAt(sheetOf(picture, after, edit.strokes), grid.width * 3 + 12, 0);
    }
    outFolder.createDirectory();
    const auto out = outFolder.getChildFile("edit" + juce::String(frame) + ".png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    juce::PNGImageFormat().writeImageToStream(sheet, stream);
    return 0;
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 5 && juce::String(argv[1]) == "--clip")
    {
        Roto::Tracker::setCacheFolderForTesting(juce::File::createTempFile("roto-probe"));
        const int result = replayClip(juce::File(argv[2]), argv[3], juce::File(argv[4]));
        Roto::Tracker::cacheFolder().deleteRecursively();
        return result;
    }
    if (argc == 6 && juce::String(argv[1]) == "--edit")
    {
        Roto::Tracker::setCacheFolderForTesting(juce::File::createTempFile("roto-probe"));
        const int result = replayEdit(juce::File(argv[2]), argv[3], juce::String(argv[4]).getDoubleValue(), juce::File(argv[5]));
        Roto::Tracker::cacheFolder().deleteRecursively();
        return result;
    }
    if (argc < 7)
    {
        std::cout << "TimingLabRotoProbe video start seconds \"x,y x,y\" radius out.png [shots]\n";
        return 1;
    }
    const juce::File file(argv[1]);
    const double start = juce::String(argv[2]).getDoubleValue();
    const double seconds = juce::String(argv[3]).getDoubleValue();
    std::vector<Roto::Stroke> strokes;
    for (auto part : juce::StringArray::fromTokens(argv[4], "|", ""))
    {
        part = part.trim();
        const bool remove = part.startsWith("-");
        auto stroke = Roto::Brush::strokeFromString(remove ? part.substring(1) : part);
        stroke.keep = !remove;
        stroke.radius = juce::String(argv[5]).getFloatValue();
        strokes.push_back(stroke);
    }
    const juce::File out(argv[6]);
    const int shotsWanted = argc > 7 ? juce::String(argv[7]).getIntValue() : 9;
    if (std::getenv("CLASSIC") != nullptr) Roto::Model::setEnabled(false);
    Roto::Tracker::setCacheFolderForTesting(juce::File::createTempFile("roto-probe"));
    juce::String error;
    auto reader = VideoReader::open(file, error);
    if (reader == nullptr) { std::cout << error << "\n"; return 1; }
    Roto::Brush brush;
    Roto::Key key;
    key.time = start;
    key.strokes = strokes;
    brush.keys = { key };
    brush.baseTime = start;
    brush.spread = std::getenv("SPREAD") != nullptr ? (float)std::atof(std::getenv("SPREAD")) : 0.5f;
    const auto plan = Roto::makePlan(file, reader->getInfo(), brush, start, start + seconds);
    if (plan == nullptr) { std::cout << "no plan (no strokes?)\n"; return 1; }
    std::cout << (plan->model ? "with the model (SAM 2)" : "without the model (" + Roto::Model::problem() + ")") << ", grid "
              << plan->grid.width << " x " << plan->grid.height << ", " << plan->frameCount() << " slots\n";
    juce::SharedResourcePointer<Roto::Tracker> tracker;
#if JUCE_MAC
    // (Core ML prepares in the background: waited for, so its speed is what is measured.)
    if (plan->model && std::getenv("TIMINGLAB_MODEL_CPU") == nullptr)
    {
        const auto waiting = juce::Time::getMillisecondCounterHiRes();
        Roto::Model::available();
        while (!Roto::Model::accelerated() && juce::Time::getMillisecondCounterHiRes() - waiting < 120000.0) juce::Thread::sleep(100);
        std::cout << (Roto::Model::accelerated() ? "Core ML ready after " : "no Core ML after ")
                  << juce::String((juce::Time::getMillisecondCounterHiRes() - waiting) / 1000.0, 1) << " s\n";
    }
#endif
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    tracker->track(plan, "probe");
    tracker->waitUntilIdle(3600000);
    const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    std::cout << "tracked in " << juce::String(took, 1) << " s (" << juce::String(took / juce::jmax(1.0, seconds * plan->fileFps) * 1000.0, 0)
              << " ms a frame of the file)\n";

    const auto& grid = plan->grid;
    reader->setMaximumSize(grid.width, grid.height);
    const auto shot = [&](juce::int64 frame)
    {
        juce::Image picture;
        reader->readFrame(Roto::readTime(frame, grid.fps), picture);
        const auto p = Roto::Picture::fromImage(picture, grid.width, grid.height);
        const auto matte = tracker->matte(*plan, frame);
        Roto::Matte m = matte != nullptr ? *matte : Roto::Matte((size_t)grid.width * grid.height, 0);
        juce::Image image(juce::Image::ARGB, p.width, p.height, true, juce::SoftwareImageType());
        int area = 0;
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
            {
                const size_t i = (size_t)y * (size_t)p.width + (size_t)x;
                const bool in = m[i] > 127;
                area += in ? 1 : 0;
                bool edge = false;
                if (x > 0 && (m[i - 1] > 127) != in) edge = true;
                if (y > 0 && (m[i - (size_t)p.width] > 127) != in) edge = true;
                const float k = in ? 1.0f : 0.35f;
                auto c = juce::Colour::fromRGB((juce::uint8)(p.rgb[i * 3] * k), (juce::uint8)(p.rgb[i * 3 + 1] * k), (juce::uint8)(p.rgb[i * 3 + 2] * k));
                if (edge) c = juce::Colour(0xffff40ff);
                image.setPixelAt(x, y, c);
            }
        std::cout << "frame at " << juce::String(Roto::readTime(frame, grid.fps), 3) << " s: " << area << " px\n";
        return image;
    };
    std::vector<juce::Image> shots;
    const auto first = plan->keyFrames[0];
    {
        // The painted frame, its strokes over it (cores bright).
        auto painted = shot(first);
        std::vector<juce::uint8> keep, remove;
        Roto::rasterise(strokes, grid.width, grid.height, keep, remove);
        for (int y = 0; y < grid.height; ++y)
            for (int x = 0; x < grid.width; ++x)
            {
                const size_t i = (size_t)y * (size_t)grid.width + (size_t)x;
                if (keep[i] != 0) painted.setPixelAt(x, y, painted.getPixelAt(x, y).interpolatedWith(juce::Colours::lime, keep[i] == 2 ? 0.7f : 0.35f));
                if (remove[i] != 0) painted.setPixelAt(x, y, painted.getPixelAt(x, y).interpolatedWith(juce::Colours::red, remove[i] == 2 ? 0.7f : 0.35f));
            }
        shots.push_back(painted);
    }
    for (int k = 1; k < shotsWanted; ++k)
        shots.push_back(shot(plan->firstFrame + (plan->lastFrame - plan->firstFrame) * k / juce::jmax(1, shotsWanted - 1)));
    const int columns = 3, rows = ((int)shots.size() + columns - 1) / columns;
    juce::Image sheet(juce::Image::ARGB, grid.width * columns, grid.height * rows, true, juce::SoftwareImageType());
    {
        juce::Graphics g(sheet);
        for (size_t i = 0; i < shots.size(); ++i)
            g.drawImageAt(shots[i], (int)(i % columns) * grid.width, (int)(i / columns) * grid.height);
    }
    out.deleteFile();
    juce::FileOutputStream stream(out);
    juce::PNGImageFormat().writeImageToStream(sheet, stream);
    Roto::Tracker::cacheFolder().deleteRecursively();
    return 0;
}
