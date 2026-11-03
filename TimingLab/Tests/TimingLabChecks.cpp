// Timing Lab's checks: the app's identity and projects, and (as Timing Lab
// grows) its media, layers, rendering and window. Throws on the first
// failure; prints one line per part that passed.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/Edition.h"
#include "../Source/VideoReader.h"
#include "../Source/CutDetection.h"
#include "../Source/MediaService.h"
#include <iostream>
#include <stdexcept>
#include <tuple>

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

// A folder of this run's own (removed at the end).
juce::File scratchFolder()
{
    static const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                   .getChildFile("TimingLabChecks-" + juce::String(juce::Time::getCurrentTime().toMilliseconds()));
    folder.createDirectory();
    return folder;
}

void checkIdentity()
{
    require(juce::String(Edition::productName) == "Timing Lab", "the product is Timing Lab");
    require(juce::String(Edition::title) == "TL", "its short title is TL");
    require(AppProject::fileExtension() == ".timinglab", "its projects are .timinglab files");
    require(juce::String(JucePlugin_Name) == "Timing Lab", "the app is built as Timing Lab");
    std::cout << "Passed: Timing Lab's name, title and project files\n";
}

void checkProjects()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    processor->setAppHost(&engine);
    processor->getLyricManager().addEvent(-1, "First line");
    processor->getLyricManager().addEvent(0, "Second line");

    const auto file = scratchFolder().getChildFile("Check" + AppProject::fileExtension());
    require(AppProject::save(file, *processor, engine).wasOk() && file.existsAsFile(), "a project saves");
    auto xml = juce::XmlDocument::parse(file);
    require(xml != nullptr && xml->getStringAttribute("product") == "Timing Lab", "the project says it is Timing Lab's");

    auto reopened = LyricVSTAudioProcessor::createForApp();
    AppEngine reopenedEngine(*reopened);
    reopened->setAppHost(&reopenedEngine);
    juce::File missing;
    require(AppProject::load(file, *reopened, reopenedEngine, missing).wasOk(), "the project opens again");
    require(reopened->getLyricManager().getNumEvents() == 2
                && reopened->getLyricManager().getEvents()[1].text == "Second line",
            "the reopened project has its script");

    // A Lyric Video Maker project opens too (Timing Lab grew out of it).
    xml->setAttribute("product", "Lyric Video Maker");
    const auto lyricProject = scratchFolder().getChildFile("FromLyricVideoMaker.lyricvideo");
    require(xml->writeTo(lyricProject), "a Lyric Video Maker project is written");
    auto converted = LyricVSTAudioProcessor::createForApp();
    AppEngine convertedEngine(*converted);
    converted->setAppHost(&convertedEngine);
    require(AppProject::load(lyricProject, *converted, convertedEngine, missing).wasOk()
                && converted->getLyricManager().getNumEvents() == 2,
            "a Lyric Video Maker project opens in Timing Lab");

    // Audio Playground's projects are refused.
    xml->setAttribute("product", "Audio Playground");
    const auto other = scratchFolder().getChildFile("Other.audioplayground");
    require(xml->writeTo(other), "an Audio Playground project is written");
    auto refused = LyricVSTAudioProcessor::createForApp();
    AppEngine refusedEngine(*refused);
    refused->setAppHost(&refusedEngine);
    require(AppProject::load(other, *refused, refusedEngine, missing).failed(), "an Audio Playground project is refused");
    std::cout << "Passed: projects save and open, Lyric Video Maker's open too, Audio Playground's are refused\n";
}

// --- Test videos (made with the ffmpeg installed on this machine) ------------------

juce::File findFfmpeg()
{
    for (const auto* path : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" })
        if (juce::File(path).existsAsFile()) return juce::File(path);
    juce::ChildProcess which;
    if (which.start(juce::StringArray { "/usr/bin/which", "ffmpeg" }))
        if (const auto found = which.readAllProcessOutput().trim(); found.isNotEmpty() && juce::File(found).existsAsFile())
            return juce::File(found);
    return {};
}

bool runFfmpeg(const juce::File& ffmpeg, juce::StringArray arguments)
{
    arguments.insert(0, ffmpeg.getFullPathName());
    arguments.insert(1, "-hide_banner");
    arguments.insert(2, "-loglevel");
    arguments.insert(3, "error");
    juce::ChildProcess process;
    if (!process.start(arguments)) return false;
    const auto output = process.readAllProcessOutput();
    process.waitForProcessToFinish(60000);
    if (process.getExitCode() != 0) std::cerr << output << "\n";
    return process.getExitCode() == 0;
}

// Three shots of a second each at 30 frames a second, 160 x 90: a gradient
// sliding sideways, a red field with a white square crossing it, and a
// scrolling checkerboard. Every frame carries its number in binary along
// the bottom (seven blocks, white for a one), so a decoded frame says which
// frame it is.
constexpr int testWidth = 160, testHeight = 90, testFps = 30, testFrames = 90;

void paintTestFrame(int index, uint8_t* bgra)
{
    const auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b)
    {
        auto* p = bgra + ((size_t)y * testWidth + (size_t)x) * 4;
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    };
    for (int y = 0; y < testHeight; ++y)
        for (int x = 0; x < testWidth; ++x)
        {
            if (index < 30)
            {
                const int shade = (x * 2 + index * 2) % 160;
                put(x, y, (uint8_t)(40 + shade / 2), (uint8_t)20, (uint8_t)(90 + shade / 2));
            }
            else if (index < 60)
            {
                const int left = 10 + (index - 30) * 3;
                const bool square = x >= left && x < left + 24 && y >= 20 && y < 44;
                if (square) put(x, y, 255, 255, 255);
                else put(x, y, 200, 40, 40);
            }
            else
            {
                const bool cell = (((x + index) / 10) + (y / 10)) % 2 == 0;
                if (cell) put(x, y, 240, 220, 40);
                else put(x, y, 30, 60, 200);
            }
        }
    for (int bit = 0; bit < 7; ++bit)
    {
        const uint8_t level = (index >> bit) & 1 ? 255 : 0;
        for (int y = 70; y < 82; ++y)
            for (int x = 6 + bit * 16; x < 18 + bit * 16; ++x) put(x, y, level, level, level);
    }
}

// The frame number a decoded frame carries (stored orientation: the bits run
// along the bottom); `at` maps a stored point to where it shows.
int frameNumberIn(const juce::Image& frame, const std::function<juce::Point<int>(int, int)>& at)
{
    int number = 0;
    for (int bit = 0; bit < 7; ++bit)
    {
        const auto point = at(12 + bit * 16, 76);
        if (frame.getPixelAt(point.x, point.y).getBrightness() > 0.5f) number |= 1 << bit;
    }
    return number;
}

juce::File makeTestVideo(const juce::File& ffmpeg, const juce::File& folder)
{
    const auto raw = folder.getChildFile("shots.raw");
    {
        juce::FileOutputStream out(raw);
        std::vector<uint8_t> frame((size_t)testWidth * testHeight * 4);
        for (int i = 0; i < testFrames; ++i)
        {
            paintTestFrame(i, frame.data());
            out.write(frame.data(), frame.size());
        }
    }
    const auto video = folder.getChildFile("shots.mp4");
    // A keyframe every 15 frames, so reading at a time seeks to one and decodes on.
    require(runFfmpeg(ffmpeg, { "-y", "-f", "rawvideo", "-pix_fmt", "bgra", "-s", juce::String(testWidth) + "x" + juce::String(testHeight),
                                "-r", juce::String(testFps), "-i", raw.getFullPathName(), "-c:v", "libx264", "-crf", "8",
                                "-pix_fmt", "yuv420p", "-g", "15", video.getFullPathName() }),
            "ffmpeg makes the test video");
    return video;
}

void checkVideoFiles()
{
    const auto ffmpeg = findFfmpeg();
    if (ffmpeg == juce::File())
    {
        std::cout << "Skipped: video files (no ffmpeg on this machine to make test videos)\n";
        return;
    }
    const auto video = makeTestVideo(ffmpeg, scratchFolder());
    require(VideoReader::isVideoFile(video) && !VideoReader::isVideoFile(scratchFolder().getChildFile("song.wav")),
            "video files are told by their extension");
    juce::String error;
    auto reader = VideoReader::open(video, error);
    require(reader != nullptr, "the test video opens: " + error);
    const auto& info = reader->getInfo();
    require(std::abs(info.duration - 3.0) < 0.05 && info.width == testWidth && info.height == testHeight
                && std::abs(info.frameRate - 30.0) < 0.01 && info.rotation == 0 && info.codec == "H.264" && !info.hasAudio,
            "the video's facts are read (" + juce::String(info.duration, 3) + " s, " + juce::String(info.width) + " x "
                + juce::String(info.height) + ", " + juce::String(info.frameRate, 2) + " fps, " + info.codec + ")");
    const auto upright = [](int x, int y) { return juce::Point<int>(x, y); };
    juce::Image frame;
    // Out of order: each read is the frame on show at that moment, after a
    // seek back, a step forward or a jump over keyframes.
    for (const int index : { 45, 3, 88, 30, 31, 29, 60, 0, 89, 59, 14, 15, 16 })
    {
        for (const double into : { 0.0, 0.5 })
        {
            const double time = (index + into) / (double)testFps;
            require(reader->readFrame(time, frame) && frame.getWidth() == testWidth && frame.getHeight() == testHeight,
                    "frame " + juce::String(index) + " decodes");
            const int number = frameNumberIn(frame, upright);
            require(number == index, "the frame on show at " + juce::String(time, 4) + " s is frame " + juce::String(index)
                                         + " (got " + juce::String(number) + ")");
        }
    }
    // Every frame in turn, as the preview and export read them.
    for (int index = 0; index < testFrames; ++index)
    {
        require(reader->readFrame(index / (double)testFps, frame) && frameNumberIn(frame, upright) == index,
                "frame " + juce::String(index) + " in turn");
    }
    // Before the start and after the end: the first and the last frames.
    require(reader->readFrame(-1.0, frame) && frameNumberIn(frame, upright) == 0, "before the start shows the first frame");
    require(reader->readFrame(10.0, frame) && frameNumberIn(frame, upright) == testFrames - 1, "after the end shows the last frame");
    // Smaller frames, as the preview and thumbnails want them.
    reader->setMaximumSize(80, 80);
    require(reader->readFrame(1.5, frame) && frame.getWidth() == 80 && frame.getHeight() == 46,
            "frames come smaller when asked (" + juce::String(frame.getWidth()) + " x " + juce::String(frame.getHeight()) + ")");
    std::cout << "Passed: a video's facts, and the frame on show at any moment (seeking back and on, every frame in turn, smaller)\n";

    // A phone video, stored on its side: turned upright.
    const auto rotated = scratchFolder().getChildFile("rotated.mov");
    require(runFfmpeg(ffmpeg, { "-y", "-display_rotation", "90", "-i", video.getFullPathName(), "-c", "copy", rotated.getFullPathName() }),
            "ffmpeg makes a rotated test video");
    auto turned = VideoReader::open(rotated, error);
    require(turned != nullptr, "the rotated video opens: " + error);
    // Shown turned 90 degrees counter-clockwise: 270 clockwise.
    require(turned->getInfo().rotation == 270 && turned->getInfo().width == testHeight && turned->getInfo().height == testWidth,
            "a video stored on its side is upright (rotation " + juce::String(turned->getInfo().rotation) + ", "
                + juce::String(turned->getInfo().width) + " x " + juce::String(turned->getInfo().height) + ")");
    // Counter-clockwise: a stored point (x, y) shows at (y, width - 1 - x).
    const auto counterClockwise = [](int x, int y) { return juce::Point<int>(y, testWidth - 1 - x); };
    for (const int index : { 7, 52, 81 })
        require(turned->readFrame((index + 0.5) / testFps, frame) && frame.getWidth() == testHeight
                    && frameNumberIn(frame, counterClockwise) == index,
                "the rotated video's frame " + juce::String(index) + " is turned the right way");
    std::cout << "Passed: a video stored on its side is turned upright\n";

    // The other codecs a Mac user brings: HEVC and ProRes.
    for (const auto& [codec, encoder, name] : { std::tuple<const char*, const char*, const char*> { "HEVC", "hevc_videotoolbox", "hevc.mp4" },
                                                 std::tuple<const char*, const char*, const char*> { "ProRes 422", "prores", "prores.mov" } })
    {
        const auto other = scratchFolder().getChildFile(name);
        juce::StringArray arguments { "-y", "-i", video.getFullPathName(), "-c:v", encoder };
        if (juce::String(encoder) == "hevc_videotoolbox") arguments.addArray({ "-q:v", "80", "-tag:v", "hvc1" });
        arguments.add(other.getFullPathName());
        if (!runFfmpeg(ffmpeg, arguments))
        {
            std::cout << "Skipped: " << codec << " (this machine's ffmpeg cannot make one)\n";
            continue;
        }
        auto otherReader = VideoReader::open(other, error);
        require(otherReader != nullptr && otherReader->getInfo().codec.startsWith(codec),
                juce::String(codec) + " opens (" + error + (otherReader != nullptr ? otherReader->getInfo().codec : juce::String()) + ")");
        for (const int index : { 5, 44, 77 })
            require(otherReader->readFrame((index + 0.5) / testFps, frame) && frameNumberIn(frame, upright) == index,
                    juce::String(codec) + " frame " + juce::String(index));
    }
    std::cout << "Passed: HEVC and ProRes videos read too\n";

    // Subdivide > Auto: the two hard cuts, and nothing within the shots.
    CutDetection::Options options;
    float lastProgress = -1.0f;
    const auto found = CutDetection::findCuts(video, options, [&](float progress)
    {
        require(progress >= lastProgress, "the cut finder's progress only goes forward");
        lastProgress = progress;
        return true;
    });
    require(found.error.isEmpty() && !found.cancelled, "the cut finder reads the video: " + found.error);
    if (juce::SystemStats::getEnvironmentVariable("CUT_DUMP", {}).isNotEmpty())
        for (size_t i = 0; i < found.likeness.size(); ++i)
            std::cout << "  frame " << std::lround(found.frameTimes[i] * testFps) << " " << found.likeness[i] << "\n";
    juce::String cutList;
    for (const auto cut : found.cuts) cutList << juce::String(cut, 3) << " ";
    require(found.cuts.size() == 2 && std::abs(found.cuts[0] - 1.0) < 0.5 / testFps && std::abs(found.cuts[1] - 2.0) < 0.5 / testFps,
            "the cuts are found at 1 s and 2 s (found: " + cutList + ")");
    // The two calm shots' frames are alike; the scrolling checkerboard's are
    // less so, every frame (a busy shot), and it is still not cut.
    float leastWithin = 1.0f;
    for (size_t i = 0; i < found.likeness.size(); ++i)
    {
        const int index = (int)std::lround(found.frameTimes[i] * testFps);
        if (index != 30 && index < 60) leastWithin = juce::jmin(leastWithin, found.likeness[i]);
    }
    require(leastWithin > options.similarity + 0.1f, "frames within a calm shot are alike (least " + juce::String(leastWithin, 3) + ")");
    // A part of the video, and a stop part way.
    CutDetection::Options part;
    part.from = 1.5;
    part.to = 3.0;
    const auto partly = CutDetection::findCuts(video, part);
    require(partly.cuts.size() == 1 && std::abs(partly.cuts[0] - 2.0) < 0.5 / testFps, "a part of a video has only its own cuts");
    const auto stopped = CutDetection::findCuts(video, options, [](float) { return false; });
    require(stopped.cancelled, "the cut finder stops when asked");
    std::cout << "Passed: Subdivide's cut finder finds the hard cuts and nothing within the shots (least alike "
              << juce::String(leastWithin, 3) << ")\n";

    // The window's service: facts and thumbnails, made in the background.
    {
        MediaService service;
        require(!service.factsOf(video).known, "a file's facts are not known before they are read");
        require(!service.thumbnail(video, 1.25, 45).isValid(), "a thumbnail is made in the background");
        service.waitUntilIdle();
        const auto facts = service.factsOf(video);
        require(facts.known && facts.readable && facts.info.width == testWidth && std::abs(facts.info.duration - 3.0) < 0.05,
                "the service reads a file's facts");
        const auto picture = service.thumbnail(video, 1.25, 45);
        require(picture.isValid() && picture.getHeight() == 46 && picture.getWidth() == 80,
                "the service makes a thumbnail (" + juce::String(picture.getWidth()) + " x " + juce::String(picture.getHeight()) + ")");
        // The frame on show at 1.25 s: frame 37 (red, with the bits saying 37).
        require(frameNumberIn(picture.rescaled(testWidth, testHeight, juce::Graphics::highResamplingQuality),
                              [](int x, int y) { return juce::Point<int>(x, y); }) == 37,
                "the thumbnail is the frame on show then");
        service.forget(video);
        require(!service.factsOf(video).known, "a forgotten file is read again");
        service.waitUntilIdle();
        require(service.factsOf(video).readable, "and its facts come back");
        const auto missing = scratchFolder().getChildFile("missing.mp4");
        service.factsOf(missing);
        service.waitUntilIdle();
        require(service.factsOf(missing).known && !service.factsOf(missing).readable && service.factsOf(missing).error.isNotEmpty()
                    && !service.thumbnail(missing, 0.0, 45).isValid(),
                "a missing file is known to be unreadable, with no pictures");
    }
    std::cout << "Passed: the media service reads facts and makes thumbnails in the background\n";

    // Not a video.
    const auto text = scratchFolder().getChildFile("notes.mov");
    text.replaceWithText("not a video");
    require(VideoReader::open(text, error) == nullptr && error.isNotEmpty(), "a file that is not a video is refused, saying why");
    std::cout << "Passed: a file that is not a video is refused (" << error << ")\n";
}

void checkEditor()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    processor->setAppHost(&engine);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
        require(editor != nullptr, "the window's editor opens");
        editor->setSize(1280, 820);
        juce::Image picture(juce::Image::ARGB, 1280, 820, true);
        juce::Graphics g(picture);
        editor->paintEntireComponent(g, true);
    }
    std::cout << "Passed: the editor opens and paints\n";
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(0);
    int result = 0;
    try
    {
        checkIdentity();
        checkProjects();
        checkVideoFiles();
        checkEditor();
        std::cout << "Timing Lab checks passed\n";
    }
    catch (const std::exception& failure)
    {
        std::cerr << "FAILED: " << failure.what() << "\n";
        result = 1;
    }
    scratchFolder().deleteRecursively();
    return result;
}
