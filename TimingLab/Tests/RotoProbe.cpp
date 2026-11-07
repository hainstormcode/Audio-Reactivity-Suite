// The masking brush on a video file, for tuning it: strokes on one frame,
// tracked by the tracker the app uses (with its model, SAM 2, when it is
// installed; CLASSIC=1: without) for a stretch of the file; a sheet of the
// frames cut (the subject bright, the rest dimmed, its edge in magenta, the
// strokes on the first) and how long it took. SPREAD=0..1 sets the spread.
//   TimingLabRotoProbe video.mp4 startSeconds seconds "x,y x,y ..." radius out.png [shots]
// Strokes are split by "|" ("-" first: what is not the subject).
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include "../Source/SubjectModel.h"
#include "../Source/SubjectTracker.h"
#include "../Source/VideoReader.h"
#include <iostream>

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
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
