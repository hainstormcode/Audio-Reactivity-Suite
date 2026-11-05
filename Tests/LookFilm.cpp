// A cue's arrival in one look, frame by frame, for visual review:
//   LyricVSTLookFilm <look.xml> <output directory> [text] [seconds] [fps] [font] [width] [height]
// Writes frame-NNN.png from the cue's start (time 0) for `seconds` (default
// 4) at `fps` (default 12), with the demo music for the visualizers and a
// previous cue, as in a song. Not a test: it only writes PNGs.
#include "../Source/FrameRenderer.h"
#include "../Source/PresetManager.h"
#include "../Source/PresetBlend.h"
#include "../Source/AudioVisual.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc < 3)
    {
        std::cerr << "LyricVSTLookFilm <look.xml> <output directory> [text] [seconds] [fps] [font] [width] [height]\n";
        return 1;
    }
    const auto xml = juce::XmlDocument::parse(juce::File(juce::String::fromUTF8(argv[1])));
    if (xml == nullptr || !xml->hasTagName("VisualPreset"))
    {
        std::cerr << "Not a look file: " << argv[1] << '\n';
        return 1;
    }
    const juce::File output(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])));
    output.createDirectory();
    const juce::String text = argc > 3 ? juce::String::fromUTF8(argv[3]) : juce::String("oo Lord");
    const double seconds = argc > 4 ? juce::String(argv[4]).getDoubleValue() : 4.0;
    const double fps = argc > 5 ? juce::String(argv[5]).getDoubleValue() : 12.0;
    const int font = argc > 6 ? juce::String(argv[6]).getIntValue() : 1;
    const int width = argc > 7 ? juce::String(argv[7]).getIntValue() : 1000;
    const int height = argc > 8 ? juce::String(argv[8]).getIntValue() : 500;

    auto look = PresetBlend::fromPreset(PresetManager::fromXml(*xml), font);
    const std::vector<LyricEvent> events { { "Before this", 0.0, 2.0, 0 }, { text, 2.0, seconds + 2.0, 1 } };
    double renderMs = 0.0; // (Rendering alone: writing the PNGs takes a while too.)
    for (int frame = 0; frame <= juce::roundToInt(seconds * fps); ++frame)
    {
        const double time = 2.0 + frame / fps;
        auto context = LyricRenderContext::atTime(events, time, 1);
        context.audio = AudioVisual::demoFrame();
        juce::Image image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        const auto started = juce::Time::getMillisecondCounterHiRes();
        {
            juce::Graphics g(image);
            FrameRenderer::render(g, width, height, time, text, look, 0.45f, 0.3f, 0.2f, 1.0f, 0, false, context);
        }
        renderMs += juce::Time::getMillisecondCounterHiRes() - started;
        const auto file = output.getChildFile("frame-" + juce::String(frame).paddedLeft('0', 3) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }
    const int frames = juce::roundToInt(seconds * fps) + 1;
    std::cout << "Wrote " << frames << " frames to " << output.getFullPathName() << " (rendered in "
              << juce::roundToInt(renderMs / frames) << " ms each)\n";
    return 0;
}
