// Renders every pair of Creative Effects into contact sheets for visual review:
//   LyricVSTEffectGallery <output directory> [effect id]
// One sheet per effect and moment: that effect combined with each other one.
// Not a test: it only writes PNGs. See also CreativeEffectsChecks.
#include "../Source/PluginProcessor.h"
#include "../Source/FrameRenderer.h"
#include "../Source/LyricPreview.h"
#include "../Source/LyricText.h"
#include "../Source/PresetBlend.h"
#include "../Source/PresetManager.h"
#include "../Source/LookModifiers.h"
#include "../Source/AudioVisual.h"
#include <cmath>
#include <functional>
#include <iostream>

namespace
{
struct Effect
{
    const char* id;
    const char* name;
    std::function<void(LookParams&)> apply;
};

int targetIndex(const char* id)
{
    const auto& list = LookModifiers::targets();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].id == id) return (int)i;
    return 0;
}

std::vector<Effect> effects()
{
    return {
        { "none", "(alone)", [](LookParams&) {} },
        { "crt", "CRT texture", [](LookParams& p) { p.scanlines = 0.6f; p.warp = 0.6f; p.noise = 0.08f; p.crtStatic = 0.2f; p.chromatic = 0.3f; } },
        { "water", "Watercolor", [](LookParams& p) { p.effects.inkAmount = 1.0f; } },
        { "paper", "Cut-Paper", [](LookParams& p) { p.effects.cutAmount = 1.0f; } },
        { "prism", "Prism & echo", [](LookParams& p) { p.effects.prismAmount = 0.5f; p.effects.echoAmount = 0.5f; } },
        { "mix", "Paper 40%", [](LookParams& p) { p.effects.cutAmount = juce::jmax(p.effects.cutAmount, 0.4f); } },
        { "rep", "Repetition", [](LookParams& p) { p.effects.repAmount = 1.0f; } },
        { "mel", "Melisma", [](LookParams& p) { p.effects.melAmount = 1.0f; p.effects.melOnset = 0.2f; } },
        { "beat", "Beat", [](LookParams& p)
          {
              p.effects.beat1Target = (float)targetIndex("text_size"); p.effects.beat1Depth = 0.15f;
              p.effects.beat2Target = (float)targetIndex("glow"); p.effects.beat2Depth = 0.3f;
          } },
        { "dec", "Decode", [](LookParams& p) { p.effects.decAmount = 1.0f; p.effects.decTime = 1.2f; } },
        { "ran", "Ransom", [](LookParams& p) { p.effects.ranChaos = 0.8f; } },
        { "fsp", "Font spam", [](LookParams& p) { p.effects.fspAmount = 1.0f; } },
        { "liv", "Living Letters", [](LookParams& p) { p.effects.livAmount = 1.0f; p.effects.livTime = 1.4f; } },
        { "hotglow", "Strong glow", [](LookParams& p) { p.glow = 1.6f; p.bloom = 0.5f; p.sensitivity = 1.5f; } },
        { "small", "Small text", [](LookParams& p) { p.textSize = 40.0f; } },
        { "nowrap", "Auto wrap off", [](LookParams& p) { p.effects.autoWrap = 0.0f; } },
        { "grad", "Gradient", [](LookParams& p) { p.effects.gradientAmount = 0.8f; p.effects.gradientHue = 200.0f; } },
        { "viz", "Audio viz", [](LookParams& p) { p.effects.scAmount = 0.8f; p.effects.wfAmount = 0.8f; } },
        { "meters", "Level meters", [](LookParams& p) { p.effects.vmAmount = 1.0f; } },
        { "metergrad", "Meters: gradient", [](LookParams& p) { p.effects.vmAmount = 1.0f; p.effects.vmStyle = 1.0f; } },
        { "meterbg", "Meters: background", [](LookParams& p) { p.effects.vmAmount = 1.0f; p.effects.vmStyle = 2.0f; } },
        { "loudness", "Loudness sun", [](LookParams& p) { p.effects.luAmount = 1.0f; } },
        { "moon", "Loudness moon", [](LookParams& p) { p.effects.luAmount = 1.0f; p.effects.luStyle = 1.0f; } },
        { "skyline", "Loudness skyline", [](LookParams& p) { p.effects.skAmount = 1.0f; p.effects.skSeconds = 10.0f; p.effects.luTarget = -20.0f; } },
        { "skycolours", "Skyline window colours", [](LookParams& p) { p.effects.skAmount = 1.0f; p.effects.skSeconds = 10.0f; p.effects.luTarget = -20.0f; p.effects.skDiverse = 1.0f; } },
        { "aurora", "Aurora", [](LookParams& p) { p.effects.auAmount = 1.0f; } },
        { "spectrum", "Spectrum", [](LookParams& p) { p.effects.spAmount = 1.0f; } },
        { "stereo", "Stereometer", [](LookParams& p) { p.effects.stAmount = 1.0f; p.effects.stX = -0.6f; } },
        { "lightbg", "Light background", [](LookParams& p) { p.effects.backgroundValue = 0.95f; p.effects.backgroundHue = 40.0f;
                                                             p.effects.backgroundSaturation = 0.1f; p.effects.foregroundValue = 0.08f; } },
        { "lissajous", "Stereometer XY", [](LookParams& p) { p.effects.stAmount = 1.0f; p.effects.stMode = 1.0f; p.effects.stX = -0.6f; } },
    };
}

std::shared_ptr<const AudioVisualFrame> audioFrame()
{
    AudioVisualFeed feed;
    constexpr double rate = 48000.0;
    feed.prepare(rate);
    std::vector<float> left(48000 * 4), right(left.size());
    for (size_t i = 0; i < left.size(); ++i)
    {
        const double t = (double)i / rate;
        const double beat = std::fmod(t, 0.5);
        const double kick = std::exp(-beat * 18.0) * std::sin(2.0 * juce::MathConstants<double>::pi * (55.0 + 90.0 * std::exp(-beat * 30.0)) * beat);
        const double pad = 0.12 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                         + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 331.0 * t);
        left[i] = (float)(0.5 * kick + pad);
        right[i] = (float)(0.5 * kick + pad * 0.7 + 0.05 * std::sin(2.0 * juce::MathConstants<double>::pi * 660.0 * t));
    }
    feed.process(left.data(), right.data(), (int)left.size());
    return feed.snapshot();
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc < 2) { std::cerr << "usage: LyricVSTEffectGallery <dir> [effect id] [base: default|minimal]\n"; return 1; }
    const juce::File directory(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    directory.createDirectory();
    const juce::String only = argc > 2 ? juce::String(argv[2]) : juce::String();
    const juce::String baseName = argc > 3 ? juce::String(argv[3]) : juce::String("default");

    LyricVSTAudioProcessor processor;
    LookParams base = processor.getRawLook();
    if (baseName != "default")
    {
        // "minimal" (CRT 1) or any factory preset name.
        const auto wanted = baseName == "minimal" ? juce::String("CRT 1") : baseName;
        PresetManager presets;
        for (const auto& preset : presets.getPresets())
            if (preset.name == wanted) base = PresetBlend::fromPreset(preset, base.fontChoice);
    }
    base.blendBank.reset();

    const auto audio = audioFrame();
    const auto list = effects();
    const auto contextAt = [&](double elapsed)
    {
        LyricRenderContext context;
        context.timed = true;
        context.cueIndex = 3;
        context.elapsed = elapsed;
        context.timelineTime = 10.0 + elapsed;
        context.duration = 3.0;
        context.previousText = "under city lights";
        context.previousCueIndex = 2;
        context.previousDuration = 2.5;
        context.repeatIndex = 3;
        context.wordCount = 3;
        context.beat = (10.0 + elapsed) * 2.0;
        context.beatValid = true;
        context.audio = audio;
        return context;
    };
    // "transition:N:amount[:from:to]": CRT 1 (or `from`) to Watercolor 1
    // (or `to`) through transition N.
    if (only.startsWith("transition:"))
    {
        const auto parts = juce::StringArray::fromTokens(only, ":", "");
        PresetManager presets;
        PresetBlendBank bank;
        bank.slots.resize(2);
        for (const auto& preset : presets.getPresets())
        {
            if (preset.name == (parts.size() > 3 ? parts[3] : "CRT 1")) bank.slots[0].look = PresetBlend::fromPreset(preset, base.fontChoice);
            if (preset.name == (parts.size() > 4 ? parts[4] : "Watercolor 1")) bank.slots[1].look = PresetBlend::fromPreset(preset, base.fontChoice);
        }
        bank.slots[0].transition = (PresetTransition)parts[1].getIntValue();
        bank.slots[0].transitionAmount = parts.size() > 2 ? parts[2].getFloatValue() : 1.0f;
        bank.activeSlot = 0;
        for (const float position : { 0.3f, 0.45f, 0.55f, 0.7f })
        {
            auto look = bank.slots[0].look;
            look.blendBank = std::make_shared<const PresetBlendBank>(bank);
            look.blendPosition = position;
            juce::Image frame(juce::Image::ARGB, 1280, 720, true);
            {
                juce::Graphics g(frame);
                FrameRenderer::render(g, 1280, 720, 11.0, "hold the night", look,
                                                 0.5f, 0.4f, 0.3f, 1.0f, 0, false, contextAt(1.0));
            }
            const auto file = directory.getChildFile("transition" + parts[1] + "_" + (parts.size() > 2 ? parts[2] : "1")
                                                     + "-" + juce::String(position, 2) + ".png");
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                juce::PNGImageFormat().writeImageToStream(frame, *stream);
        }
        return 0;
    }
    // "time:a+b": seconds per 1080p frame of that combination (export cost).
    if (only.startsWith("time:"))
    {
        auto look = base;
        for (const auto& id : juce::StringArray::fromTokens(only.fromFirstOccurrenceOf("time:", false, false), "+", ""))
            for (const auto& effect : list)
                if (id == effect.id) effect.apply(look);
        juce::Image frame(juce::Image::ARGB, 1920, 1080, true);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        constexpr int frames = 12;
        for (int i = 0; i < frames; ++i)
        {
            juce::Graphics g(frame);
            const double elapsed = 0.2 + i * 0.1;
            FrameRenderer::render(g, 1920, 1080, 10.0 + elapsed, "hold the night", look,
                                             0.7f, 0.45f, 0.35f, 1.0f, 0, false, contextAt(elapsed));
        }
        std::cout << only << ": " << (juce::Time::getMillisecondCounterHiRes() - start) / frames << " ms/frame\n";
        return 0;
    }
    // "a+b": one pair at full size, at several moments.
    if (only.contains("+"))
    {
        auto look = base;
        for (const auto& id : juce::StringArray::fromTokens(only, "+", ""))
            for (const auto& effect : list)
                if (id == effect.id) effect.apply(look);
        for (const double elapsed : { 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.45, 0.9, 1.7, 2.3, 2.6, 2.8 })
        {
            juce::Image frame(juce::Image::ARGB, 1280, 720, true);
            {
                juce::Graphics g(frame);
                FrameRenderer::render(g, 1280, 720, 10.0 + elapsed, "hold the night", look,
                                                 0.7f, 0.45f, 0.35f, 1.0f, 0, false, contextAt(elapsed));
            }
            const auto file = directory.getChildFile(only.replace("+", "_") + "-" + juce::String(elapsed, 2) + ".png");
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                juce::PNGImageFormat().writeImageToStream(frame, *stream);
            std::cout << file.getFullPathName() << '\n';
        }
        return 0;
    }
    constexpr int cellW = 400, cellH = 225, columns = 4;
    const double moments[] { 0.45, 1.7 };
    for (const auto& a : list)
    {
        if (only.isNotEmpty() && only != a.id) continue;
        for (const double elapsed : moments)
        {
            const int rows = ((int)list.size() + columns - 1) / columns;
            juce::Image sheet(juce::Image::RGB, cellW * columns, cellH * rows, true);
            juce::Graphics sg(sheet);
            sg.fillAll(juce::Colours::darkgrey);
            for (size_t i = 0; i < list.size(); ++i)
            {
                auto look = base;
                a.apply(look);
                list[i].apply(look);
                const auto context = contextAt(elapsed);
                juce::Image cell(juce::Image::ARGB, cellW, cellH, true);
                {
                    juce::Graphics g(cell);
                    FrameRenderer::render(g, cellW, cellH, 10.0 + elapsed, "hold the night", look,
                                                     0.7f, 0.45f, 0.35f, 1.0f, 0, false, context);
                }
                const int x = (int)(i % columns) * cellW, y = (int)(i / columns) * cellH;
                sg.drawImageAt(cell, x, y);
                sg.setColour(juce::Colours::black.withAlpha(0.6f));
                sg.fillRect(x, y, cellW, 18);
                sg.setColour(juce::Colours::yellow);
                sg.setFont(13.0f);
                sg.drawText(juce::String(a.name) + " + " + list[i].name, x + 4, y, cellW - 8, 18,
                            juce::Justification::centredLeft);
                sg.setColour(juce::Colours::black);
                sg.drawRect(x, y, cellW, cellH);
            }
            const auto file = directory.getChildFile(juce::String(a.id) + (elapsed < 1.0 ? "-arrive" : "-held") + ".png");
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                juce::PNGImageFormat().writeImageToStream(sheet, *stream);
            std::cout << file.getFullPathName() << '\n';
        }
    }
    return 0;
}
