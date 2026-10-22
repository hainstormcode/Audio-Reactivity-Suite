// Checks for Audio Playground, the audio visualizer edition (built from the same code
// with LYRICVST_AUDIOLAB=1): no lyric features, parameters or wording; its own
// factory looks and library folder; visualizers that render and export.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/FrameRenderer.h"
#include "../Source/TemplateManager.h"
#include "../Source/LyricLineEditor.h"
#include "../Source/TimelineComponent.h"
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

static_assert(Edition::audioLab, "AudioLabChecks must be built against the Audio Playground target");

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

bool mentionsWords(const juce::String& text)
{
    const auto lower = text.toLowerCase().replace("letterbox", "frame bars");
    return lower.contains("lyric") || lower.contains(" word") || lower.contains("letter") || lower.contains("script");
}

template <typename Type>
Type* find(juce::Component& root)
{
    if (auto* found = dynamic_cast<Type*>(&root)) return found;
    for (auto* child : root.getChildren())
        if (auto* found = find<Type>(*child)) return found;
    return nullptr;
}

// Visible within the editor (it is not on screen, so isShowing is false).
bool visibleIn(const juce::Component& component, const juce::Component& root)
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
    {
        if (!c->isVisible()) return false;
        if (c == &root) return true;
    }
    return false;
}

void collectText(juce::Component& component, const juce::Component& root, juce::StringArray& out)
{
    if (!visibleIn(component, root)) return;
    if (auto* button = dynamic_cast<juce::Button*>(&component)) out.add(button->getButtonText());
    if (auto* label = dynamic_cast<juce::Label*>(&component)) out.add(label->getText());
    if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&component)) out.add(tip->getTooltip());
    for (auto* child : component.getChildren()) collectText(*child, root, out);
}

std::shared_ptr<const AudioVisualFrame> toneFrame()
{
    AudioVisualFeed feed;
    feed.prepare(48000.0);
    std::vector<float> left(48000 * 3), right(left.size());
    for (size_t i = 0; i < left.size(); ++i)
    {
        const double t = (double)i / 48000.0;
        const float bass = 0.3f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 80.0 * t);
        const float mid = 0.15f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * t);
        const float high = 0.05f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 6000.0 * t);
        left[i] = bass + mid + high;
        right[i] = bass + 0.7f * mid - high;
    }
    feed.process(left.data(), right.data(), (int)left.size());
    return feed.snapshot();
}

juce::Image render(const LookParams& look, const std::shared_ptr<const AudioVisualFrame>& audio)
{
    juce::Image image(juce::Image::ARGB, 320, 180, true);
    juce::Graphics g(image);
    LyricRenderContext context;
    context.audio = audio;
    FrameRenderer::render(g, 320, 180, 1.0, "", look, 0.4f, 0.3f, 0.2f, 1.0f, 2, false, context);
    return image;
}

int differentPixels(const juce::Image& a, const juce::Image& b)
{
    int count = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            count += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return count;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("Audio Playground-checks-" + juce::Uuid().toString().substring(0, 8)); // Each run's own.
    scratch.deleteRecursively();
    PresetManager::setLibraryDirectoryForTesting(scratch);
    try
    {
        // Controls, pages and stages: only the visualizers and the look around them.
        const std::set<juce::String> gone { "text_size", "font_size", "mel_amount", "dec_amount", "ran_chaos", "liv_amount",
                                            "ink_amount", "cut_amount", "rep_amount", "macro_energy", "contrast_guard",
                                            "shadow_brightness", "echo_amount", "drop_amount", "emph_size" };
        for (const auto& control : lookControls)
        {
            require(gone.count(control.id) == 0, juce::String("Audio Playground has no ") + control.id);
            require(!mentionsWords(control.name) && !mentionsWords(control.tooltip) && !mentionsWords(control.section),
                    juce::String("Audio Playground's wording never mentions words or lyrics: ") + control.id + ": " + control.tooltip);
        }
        for (const auto* id : { "sc_amount", "wf_amount", "vm_amount", "lu_amount", "sk_amount", "au_amount", "sp_amount",
                                "st_amount", "glow", "scanlines", "prism_amount", "grade_exposure", "beat1_target", "background_hue" })
            require(findControl(id) != nullptr, juce::String("Audio Playground keeps ") + id);
        for (const auto& info : lookPages)
        {
            require(info.page != LookPage::type && info.page != LookPage::watercolor && info.page != LookPage::repetition
                        && info.page != LookPage::quick, juce::String("Audio Playground has no ") + info.name + " page");
            require(!mentionsWords(info.name) && !mentionsWords(info.blurb), juce::String("page wording: ") + info.blurb);
        }
        for (const auto& stage : lookStages)
        {
            require(stage.stage != LookStage::words && stage.stage != LookStage::medium && stage.stage != LookStage::quick,
                    juce::String("Audio Playground has no ") + stage.name + " stage");
            require(!mentionsWords(stage.purpose), juce::String("stage wording: ") + stage.purpose);
        }

        // Host parameters follow the controls.
        LyricVSTAudioProcessor processor;
        processor.prepareToPlay(48000.0, 512);
        for (auto* parameter : processor.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter))
                require(gone.count(withId->paramID) == 0, "no lyric host parameter: " + withId->paramID);
        require(processor.getName() == "Audio Playground", "the plug-in is called Audio Playground");

        // Its own library and factory looks; no Lyric Video Maker demo template.
        require(PresetManager::getLibraryDirectory() == scratch, "tests use a scratch library");
        PresetManager presets;
        require(presets.getPresets().size() >= 9 && presets.getPresets().front().name == "Neon Scope",
                "Audio Playground ships its own factory looks");
        for (const auto& preset : presets.getPresets())
            require(preset.name != "Spectrum Line", "Spectrum Line is gone");
        TemplateManager templates(presets);
        for (const auto& entry : templates.getTemplates())
            require(entry.name != TemplateManager::newcomerDemoName, "no Newcomer Demo template in Audio Playground");
        {
            // A preset bank from Lyric Video Maker (here an older one, which does not
            // name its product): its looks do nothing in Audio Playground, so they go
            // to Lyric Video Maker's library and Audio Playground's stays as it was.
            juce::XmlElement bank("LyricVSTBank");
            auto* look = bank.createNewChildElement("Presets")->createNewChildElement("VisualPreset");
            look->setAttribute("name", "Big Words");
            look->setAttribute("text_size", 140.0);
            look->setAttribute("glow", 0.4);
            auto* set = bank.createNewChildElement("Templates")->createNewChildElement("LyricVSTTemplate");
            set->setAttribute("name", "Words set");
            auto* slot = set->createNewChildElement("PresetBlend")->createNewChildElement("Slot");
            slot->setAttribute("name", "Big Words");
            slot->setAttribute("preset", "Big Words");
            slot->setAttribute("preset_factory", false);
            scratch.createDirectory(); // Nothing has been saved to the library yet.
            const auto bankFile = scratch.getChildFile("from-lyricvst.lyricbank");
            {
                juce::MemoryOutputStream text;
                bank.writeTo(text);
                juce::FileOutputStream out(bankFile);
                out.write("LYRICVSTBANK", 12);
                out.writeInt(1);
                juce::GZIPCompressorOutputStream compressed(out, 9);
                compressed.write(text.getData(), text.getDataSize());
                compressed.flush();
            }
            const auto looksBefore = presets.getPresets().size();
            const auto templatesBefore = templates.getTemplates().size();
            const auto summary = templates.importBank(bankFile);
            const auto lyricLibrary = PresetManager::getLibraryDirectory(false);
            require(summary.contains("0 presets and 0 templates for Audio Playground") && summary.contains("1 preset and 1 template for Lyric Video Maker"),
                    "a Lyric Video Maker bank imports nothing into Audio Playground: " + summary);
            require(presets.getPresets().size() == looksBefore && templates.getTemplates().size() == templatesBefore
                        && !scratch.getChildFile("Presets").getChildFile("Big Words.xml").existsAsFile(),
                    "Audio Playground's library is unchanged by a Lyric Video Maker bank");
            require(lyricLibrary.isAChildOf(scratch) && lyricLibrary.getChildFile("Presets").getChildFile("Big Words.xml").existsAsFile()
                        && lyricLibrary.getChildFile("Templates").getChildFile("Words set.lyrictemplate").existsAsFile(),
                    "the Lyric Video Maker looks and templates go to Lyric Video Maker's library");
            // Exported from Audio Playground, the bank carries both libraries.
            const auto exported = scratch.getChildFile("from-audiolab.lyricbank");
            VisualPreset own = presets.getPresets().front();
            own.name = "My Scope"; own.isFactory = false;
            presets.savePreset(own);
            require(templates.exportBank(exported), "Audio Playground exports a bank");
            juce::FileInputStream in(exported);
            in.setPosition(16);
            juce::GZIPDecompressorInputStream decompressed(&in, false);
            const auto text = decompressed.readEntireStreamAsString();
            require(text.contains("My Scope") && text.contains("Big Words") && text.contains("Words set"),
                    "a bank exported from Audio Playground includes Lyric Video Maker's looks and templates");
            presets.deletePreset("My Scope");
        }

        // A fresh instance starts without a visualizer (the spectrum is at 0%,
        // half height when turned up); every factory look shows one.
        const auto audio = toneFrame();
        auto nothing = processor.getRawLook();
        for (const auto& control : lookControls)
            if (juce::String(control.id).endsWith("_amount") && control.page >= LookPage::audioViz && control.page <= LookPage::stereometer)
                control.ref(nothing) = 0.0f;
        const auto blank = render(nothing, audio);
        require(!PresetBlend::showsVisualizers(processor.getCurrentLook()), "a fresh Audio Playground shows no visualizer");
        require(differentPixels(render(processor.getRawLook(), audio), blank) == 0, "the startup look draws no visualizer");
        require(processor.getRawLook().effects.spHeight == 0.5f, "the spectrum reaches half height by default");
        for (const auto& preset : presets.getPresets())
            if (preset.name == "Night City")
                require(preset.look.effects.skHeight == 0.8f, "Night City's skyline reaches 80%");
        // AUDIOLAB_DUMP=<folder> writes each factory look's still (with the
        // Looks library's demo audio) for review, at 640x360 or at
        // AUDIOLAB_DUMP_SIZE=<width>x<height>.
        const auto dump = juce::SystemStats::getEnvironmentVariable("AUDIOLAB_DUMP", {});
        const auto dumpSize = juce::StringArray::fromTokens(
            juce::SystemStats::getEnvironmentVariable("AUDIOLAB_DUMP_SIZE", "640x360"), "x", {});
        const int dumpWidth = juce::jlimit(16, 8192, dumpSize[0].getIntValue());
        const int dumpHeight = juce::jlimit(16, 8192, dumpSize[1].getIntValue());
        for (const auto& preset : presets.getPresets())
        {
            auto look = processor.getRawLook();
            PresetBlend::applyPreset(look, preset);
            if (dump.isNotEmpty())
            {
                juce::Image still(juce::Image::RGB, dumpWidth, dumpHeight, true);
                juce::Graphics g(still);
                LyricRenderContext context;
                context.audio = AudioVisual::demoFrame();
                FrameRenderer::render(g, dumpWidth, dumpHeight, 2.0, "", look, 0.45f, 0.3f, 0.2f, 1.0f, 2, false, context);
                juce::File file(dump + "/" + preset.name + ".png");
                file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(still, out);
            }
            require(PresetBlend::showsVisualizers(look), "factory look shows a visualizer: " + preset.name);
            require(differentPixels(render(look, audio), render(nothing, audio)) > 300, "factory look draws: " + preset.name);
        }

        // Edge glow sets the light around the sun and the moon.
        for (const float style : { 0.0f, 1.0f })
        {
            auto bare = nothing;
            bare.effects.luAmount = 1.0f;
            bare.effects.luStyle = style;
            bare.effects.luEdge = 0.0f;
            auto glowing = bare;
            glowing.effects.luEdge = 1.0f;
            require(differentPixels(render(bare, audio), render(glowing, audio)) > 300, "Edge glow changes the sun and the moon");
        }
        {
            // The sun's Edge glow brightens its ring and the light around it; the
            // light at the centre keeps its size and brightness.
            auto faint = nothing;
            faint.effects.luAmount = 1.0f;
            faint.effects.luEdge = 0.0f;
            auto glowing = faint;
            glowing.effects.luEdge = 1.0f;
            const auto dim = render(faint, audio), bright = render(glowing, audio);
            const auto brightness = [](const juce::Image& image, int x, int y) { return image.getPixelAt(x, y).getBrightness(); };
            require(std::abs(brightness(dim, 160, 90) - brightness(bright, 160, 90)) < 0.02f, "Edge glow leaves the sun's centre alone");
            float ringLight = 0.0f, centreLight = 0.0f;
            for (int y = 0; y < 180; ++y)
                for (int x = 0; x < 320; ++x)
                {
                    const float change = brightness(bright, x, y) - brightness(dim, x, y);
                    (std::hypot(x - 160.0f, y - 90.0f) < 20.0f ? centreLight : ringLight) += change;
                }
            require(ringLight > 100.0f && std::abs(centreLight) < 5.0f, "Edge glow brightens the sun's ring and the light around it");
            // Glow sets how brightly the middle shines, from off to twice the light.
            auto off = faint, shining = faint;
            off.effects.luGlow = 0.0f;
            shining.effects.luGlow = 1.0f;
            const auto middle = [&](const juce::Image& image)
            {
                float sum = 0.0f;
                for (int y = 60; y < 120; ++y)
                    for (int x = 130; x < 190; ++x) sum += brightness(image, x, y);
                return sum / 3600.0f;
            };
            const float usual = middle(dim);
            const float offMiddle = middle(render(off, audio));
            require(offMiddle < usual - 0.04f && middle(render(shining, audio)) > usual + 0.1f,
                    "Glow sets how brightly the sun shines");
            require(offMiddle > 0.1f, "the sun is still there at Glow 0%: a dimmer disc, not nothing");

            // The moon: Glow sets how brightly it shines, and its halo leaves the
            // middle alone (no bloom at the centre, which shines through the shadow).
            auto moonFaint = faint;
            moonFaint.effects.luStyle = 1.0f;
            auto moonOff = moonFaint, moonBright = moonFaint, moonHalo = moonFaint;
            moonOff.effects.luGlow = 0.0f;
            moonBright.effects.luGlow = 1.0f;
            moonHalo.effects.luEdge = 1.0f;
            const auto total = [&](const juce::Image& image)
            {
                float sum = 0.0f;
                for (int y = 0; y < 180; ++y)
                    for (int x = 0; x < 320; ++x) sum += brightness(image, x, y);
                return sum;
            };
            const auto moonUsual = render(moonFaint, audio);
            require(total(render(moonOff, audio)) < total(moonUsual) * 0.85f
                        && total(render(moonBright, audio)) > total(moonUsual) * 1.1f,
                    "Glow sets how brightly the moon shines");
            // The moon's centre is covered by its shadow: a halo must not light it up.
            require(std::abs(brightness(render(moonHalo, audio), 160, 90) - brightness(moonUsual, 160, 90)) < 0.08f,
                    "the moon's halo adds no bloom at its centre");
        }

        // The editor: no script, timeline, timing or quick macros; the preview and Design.
        {
            LyricVSTAudioProcessorEditor editor(processor);
            editor.setSize(1400, 900);
            editor.setVisible(true);
            editor.resized();
            for (auto* component : std::initializer_list<juce::Component*> {
                     find<LyricLineEditorComponent>(editor), find<TimelineComponent>(editor), find<QuickMacros>(editor) })
                require(component == nullptr || !visibleIn(*component, editor), "no lyric UI in Audio Playground");
            auto* preview = find<LyricPreview>(editor);
            require(preview != nullptr && visibleIn(*preview, editor) && preview->getWidth() > 400, "the preview is shown");
            auto* design = find<DesignPanel>(editor);
            require(design != nullptr && visibleIn(*design, editor), "Design is shown");
            juce::StringArray texts;
            collectText(editor, editor, texts);
            for (const auto& info : lookPages)
            {
                design->showPage(DesignPanel::pageId(info.page));
                collectText(*design, editor, texts);
            }
            design->showPage(DesignPanel::stackPageId);
            collectText(*design, editor, texts);
            for (const auto& text : texts)
                require(!mentionsWords(text), "Audio Playground's UI never mentions words or lyrics: " + text);
            for (auto* button : { "Start timing", "Clear timing", "Newcomer Demo", "Split words" })
            {
                juce::StringArray visible;
                collectText(editor, editor, visible);
                require(!visible.contains(button), juce::String("no ") + button + " button");
            }
        }

        scratch.deleteRecursively();
        std::cout << "Audio Playground: parameters, pages, wording, library, factory looks, editor and rendering passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        scratch.deleteRecursively();
        std::cerr << error.what() << '\n';
        return 1;
    }
}
