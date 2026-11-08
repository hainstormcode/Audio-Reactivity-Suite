// Random looks, frame sizes, scripts and audio through the renderer: nothing a
// project, a preset file or a host can ask for may crash it. Built with the
// sanitizers this finds reads and writes outside a frame's buffers; in the
// ordinary test run it is a short smoke check.
//
//   LyricVSTRenderFuzz [frames] [seed] [only this frame]
//   RENDER_FUZZ_VERBOSE=1 names each frame before it is rendered.
#include "../Source/FontLibrary.h"
#include "../Source/FrameRenderer.h"
#include "../Source/PresetBlend.h"
#include "../Source/LookControls.h"
#include "../Source/AudioVisual.h"
#include "../Source/ColourLut.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <iostream>
#include <limits>

namespace
{
// A control at an end of its range, at its default or anywhere between. A
// menu or checkbox is not always a whole number: a look file can say 2.7.
float randomValue(const LookControl& control, juce::Random& random)
{
    const int kind = random.nextInt(10);
    if (kind == 0) return control.minimum;
    if (kind == 1) return control.maximum;
    if (kind < 5) return control.defaultValue;
    const float value = control.minimum + (control.maximum - control.minimum) * random.nextFloat();
    return control.stepped() && random.nextInt(4) != 0 ? std::round(value) : value;
}

LookParams randomLook(juce::Random& random)
{
    LookParams look;
    // Most controls stay at their defaults, so that the rare paths of each
    // effect are reached alone as well as together.
    const int changed = random.nextInt(4) == 0 ? (int)lookControls.size() : 1 + random.nextInt(24);
    for (int i = 0; i < changed; ++i)
    {
        const auto& control = lookControls[(size_t)random.nextInt((int)lookControls.size())];
        control.ref(look) = randomValue(control, random);
    }
    look.fontChoice = random.nextInt(FontLibrary::choiceCount + 1); // (One past the library: clamped.)
    return look;
}

juce::String randomText(juce::Random& random)
{
    static const char* const lines[] {
        "", " ", "a", "Words in motion", "A much longer line of lyrics that has to wrap across the frame somewhere",
        "one\ntwo\nthree", "\n\n", "UPPER lower 12345 !?&", "tab\tseparated\twords", "trailing space ",
        "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x81\xae\xe6\xad\x8c\xe8\xa9\x9e",       // Japanese
        "caf\xc3\xa9 na\xc3\xafve \xf0\x9f\x8e\xb5 \xf0\x9f\x8e\xa4",                       // Accents, emoji
        "\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xd8\xa8\xd8\xa7\xd9\x84\xd8\xb9\xd8\xa7\xd9\x84\xd9\x85", // Arabic
        "Supercalifragilisticexpialidociousandthensomemorelettersthatneverbreak" };
    auto text = juce::String::fromUTF8(lines[random.nextInt((int)std::size(lines))]);
    if (random.nextInt(12) == 0) text = juce::String::repeatedString(text + " ", 40);
    return text;
}

std::shared_ptr<const AudioVisualFrame> randomAudio(juce::Random& random)
{
    const int kind = random.nextInt(5);
    if (kind == 0) return nullptr;
    if (kind == 1) return AudioVisual::demoFrame();
    if (kind == 2) return std::make_shared<AudioVisualFrame>(); // Nothing heard yet.
    AudioVisualFeed feed;
    const double rate = kind == 3 ? 8000.0 : 192000.0;
    feed.prepare(rate);
    std::vector<float> left((size_t)random.nextInt(juce::Range<int>(1, 60000))), right(left.size());
    const float gain = random.nextInt(3) == 0 ? 8.0f : 0.5f; // Sometimes far over full scale.
    for (size_t i = 0; i < left.size(); ++i)
    {
        left[i] = gain * (random.nextFloat() * 2.0f - 1.0f);
        right[i] = random.nextBool() ? -left[i] : gain * (random.nextFloat() * 2.0f - 1.0f);
    }
    feed.process(left.data(), right.data(), (int)left.size());
    return feed.snapshot();
}

std::shared_ptr<const ColourLut> randomLut(juce::Random& random)
{
    if (random.nextInt(4) != 0) return nullptr;
    juce::String text, error;
    const bool cube = random.nextBool();
    const int size = 2 + random.nextInt(4);
    text << (cube ? "LUT_3D_SIZE " : "LUT_1D_SIZE ") << size << "\n";
    for (int i = 0; i < (cube ? size * size * size : size); ++i)
        text << random.nextFloat() * 1.5f - 0.25f << " " << random.nextFloat() << " " << random.nextFloat() << "\n";
    return ColourLut::parse(text, error);
}

LyricRenderContext randomContext(juce::Random& random)
{
    LyricRenderContext context;
    context.timed = random.nextBool();
    context.cueIndex = random.nextInt(50);
    context.elapsed = random.nextInt(6) == 0 ? 0.0 : random.nextDouble() * 12.0;
    context.timelineTime = random.nextDouble() * 400.0;
    context.duration = random.nextInt(4) == 0 ? 0.0 : random.nextDouble() * 8.0;
    context.previousText = randomText(random);
    context.previousCueIndex = random.nextInt(50) - 1;
    context.previousDuration = random.nextDouble() * 6.0;
    context.repeatIndex = random.nextInt(6);
    context.wordCount = random.nextInt(12);
    context.beat = random.nextDouble() * 800.0 - 8.0;
    context.beatValid = random.nextBool();
    context.audio = randomAudio(random);
    context.section = random.nextBool() ? "Chorus" : "";
    context.marks = random.nextInt(3) == 0 ? "0e,1h,2x,40e" : "";
    context.previousMarks = random.nextInt(4) == 0 ? "1x,0h" : "";
    context.sinceDrop = random.nextInt(3) == 0 ? random.nextDouble() * 2.0 : -1.0;
    context.dropKind = random.nextInt(6) - 1;
    context.opaque = random.nextInt(4) == 0;
    return context;
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const int frames = argc > 1 ? juce::String(argv[1]).getIntValue() : 60;
    const int seed = argc > 2 ? juce::String(argv[2]).getIntValue() : 1;
    const int only = argc > 3 ? juce::String(argv[3]).getIntValue() : -1; // That frame alone.
    // Frame sizes down to a preview a pixel wide, and shapes far from 16:9.
    const int sizes[][2] { { 1, 1 }, { 2, 2 }, { 3, 64 }, { 64, 3 }, { 17, 9 }, { 64, 64 }, { 97, 131 },
                           { 160, 90 }, { 320, 180 }, { 180, 320 }, { 426, 240 }, { 640, 360 } };

    for (int frame = 0; frame < frames; ++frame)
    {
        // Each frame from its own seed (well mixed: neighbouring seeds give
        // this generator neighbouring first numbers), so one frame can be
        // rendered again alone.
        auto mixed = (juce::uint64)seed * 0x9e3779b97f4a7c15ULL + (juce::uint64)frame * 0xbf58476d1ce4e5b9ULL;
        mixed ^= mixed >> 31; mixed *= 0x94d049bb133111ebULL; mixed ^= mixed >> 29;
        juce::Random random((juce::int64)mixed);
        if (only >= 0 && frame != only) continue;
        const auto& size = sizes[random.nextInt((int)std::size(sizes))];
        auto look = randomLook(random);
        look.lut = randomLut(random);
        if (random.nextInt(3) == 0)
        {
            // Snapshots and a transition between two of them.
            auto bank = std::make_shared<PresetBlendBank>();
            bank->slots.resize((size_t)(1 + random.nextInt(4)));
            for (auto& slot : bank->slots)
            {
                slot.look = randomLook(random);
                slot.transition = (PresetTransition)random.nextInt(lastTransition + 1);
                slot.transitionAmount = random.nextFloat();
            }
            bank->activeSlot = random.nextInt((int)bank->slots.size());
            look.blendBank = bank;
            look.blendPosition = random.nextInt(5) == 0 ? (float)random.nextInt(2) : random.nextFloat();
        }
        auto context = randomContext(random);
        const auto text = randomText(random);
        double time = random.nextDouble() * 500.0;
        float bass = random.nextFloat() * 1.5f, mid = random.nextFloat(), treble = random.nextFloat();
        if (random.nextInt(8) == 0)
        {
            // A host whose transport, tempo or audio is not a number.
            const double bad[] { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                                 -std::numeric_limits<double>::infinity(), 1.0e300, -1.0e300 };
            const auto pick = [&] { return bad[random.nextInt((int)std::size(bad))]; };
            if (random.nextBool()) time = pick();
            if (random.nextBool()) context.elapsed = pick();
            if (random.nextBool()) context.timelineTime = pick();
            if (random.nextBool()) context.duration = pick();
            if (random.nextBool()) context.previousDuration = pick();
            if (random.nextBool()) context.beat = pick();
            if (random.nextBool()) context.sinceDrop = pick();
            if (random.nextBool()) bass = (float)pick();
            if (random.nextBool()) mid = (float)pick();
            if (random.nextBool()) treble = (float)pick();
            look.blendPosition = random.nextBool() ? look.blendPosition : (float)pick();
        }
        const float quality = random.nextBool() ? 1.0f : 0.2f + random.nextFloat() * 0.8f;
        const int threads = 1 + random.nextInt(4);
        if (juce::SystemStats::getEnvironmentVariable("RENDER_FUZZ_VERBOSE", {}).isNotEmpty())
            std::cerr << "frame " << frame << ": " << size[0] << "x" << size[1] << std::endl;

        juce::Image image(juce::Image::ARGB, size[0], size[1], true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            FrameRenderer::render(g, size[0], size[1], time, text, look, bass, mid, treble, quality, threads,
                                  random.nextBool(), context);
        }
    }
    std::cout << "Rendered " << frames << " random frames (seed " << seed << ")\n";
    return 0;
}
