// The masking brush on a video file, for tuning it: strokes on one frame, tracked on
// for a number of frames; a sheet of the frames cut (the subject bright, the
// rest dimmed, its edge in magenta) and how long each took.
//   TimingLabRotoProbe video.mp4 startSeconds frames "x,y x,y ..." radius out.png [step]
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include "../Source/SubjectTracker.h"
#include "../Source/VideoReader.h"
#include <iostream>

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 7)
    {
        std::cout << "TimingLabRotoProbe video start frames \"x,y x,y\" radius out.png [step]\n";
        return 1;
    }
    const juce::File file(argv[1]);
    const double start = juce::String(argv[2]).getDoubleValue();
    const int frames = juce::String(argv[3]).getIntValue();
    // Strokes split by "|" ("-" first: what is not the subject).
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
    const int step = argc > 7 ? juce::String(argv[7]).getIntValue() : juce::jmax(1, frames / 8);
    juce::String error;
    auto reader = VideoReader::open(file, error);
    if (reader == nullptr) { std::cout << error << "\n"; return 1; }
    const auto grid = Roto::gridFor(reader->getInfo());
    reader->setMaximumSize(grid.width, grid.height);
    const auto first = Roto::frameAt(start, grid.fps);
    const auto read = [&](juce::int64 f)
    {
        juce::Image image;
        reader->readFrame(((double)f + 0.25) / grid.fps, image);
        return Roto::Picture::fromImage(image, grid.width, grid.height);
    };
    std::vector<juce::Image> shots;
    auto picture = read(first);
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    const float spread = std::getenv("SPREAD") != nullptr ? (float)std::atof(std::getenv("SPREAD")) : 0.5f;
    auto matte = Roto::cutFromStrokes(picture, strokes, 3, spread);
    std::cout << "frame 0 cut from strokes: " << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - t0) << " ms\n";
    const auto shot = [&](const Roto::Picture& p, const Roto::Matte& m)
    {
        juce::Image image(juce::Image::ARGB, p.width, p.height, true, juce::SoftwareImageType());
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
            {
                const size_t i = (size_t)y * (size_t)p.width + (size_t)x;
                const bool in = m[i] > 127;
                bool edge = false;
                if (x > 0 && (m[i - 1] > 127) != in) edge = true;
                if (y > 0 && (m[i - (size_t)p.width] > 127) != in) edge = true;
                float k = in ? 1.0f : 0.35f;
                auto c = juce::Colour::fromRGB((juce::uint8)(p.rgb[i * 3] * k), (juce::uint8)(p.rgb[i * 3 + 1] * k), (juce::uint8)(p.rgb[i * 3 + 2] * k));
                if (edge) c = juce::Colour(0xffff40ff);
                image.setPixelAt(x, y, c);
            }
        return image;
    };
    shots.push_back(shot(picture, matte));
    {
        // The strokes over the first frame (cores bright).
        std::vector<juce::uint8> keep, remove;
        Roto::rasterise(strokes, picture.width, picture.height, keep, remove);
        auto painted = shot(picture, Roto::Matte(matte.size(), 255));
        for (int y = 0; y < picture.height; ++y)
            for (int x = 0; x < picture.width; ++x)
            {
                const size_t i = (size_t)y * (size_t)picture.width + (size_t)x;
                if (keep[i] != 0) painted.setPixelAt(x, y, painted.getPixelAt(x, y).interpolatedWith(juce::Colours::lime, keep[i] == 2 ? 0.7f : 0.35f));
                if (remove[i] != 0) painted.setPixelAt(x, y, painted.getPixelAt(x, y).interpolatedWith(juce::Colours::red, 0.6f));
            }
        shots.insert(shots.begin(), painted);
    }
    const auto reference = Roto::subjectColours(picture, matte);
    double total = 0.0;
    for (int i = 1; i < frames; ++i)
    {
        auto next = read(first + i);
        t0 = juce::Time::getMillisecondCounterHiRes();
        auto nextMatte = Roto::cutFromPrevious(picture, matte, next, nullptr, std::getenv("NO_REFERENCE") ? nullptr : &reference);
        total += juce::Time::getMillisecondCounterHiRes() - t0;
        if (i < 6 || i % step == 0)
        {
            int area = 0;
            for (auto v : nextMatte) area += v > 127 ? 1 : 0;
            std::cout << "frame " << i << ": " << area << " px\n";
        }
        picture = std::move(next);
        matte = std::move(nextMatte);
        if (i % step == 0 || i == frames - 1) shots.push_back(shot(picture, matte));
    }
    std::cout << "tracked " << frames - 1 << " frames: " << juce::roundToInt(total / juce::jmax(1, frames - 1)) << " ms a frame (grid "
              << grid.width << " x " << grid.height << ")\n";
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
    return 0;
}
