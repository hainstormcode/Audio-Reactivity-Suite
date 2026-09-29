#include "../Source/PluginEditor.h"
#include "../Source/FrameRenderer.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void require(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
bool close(float a, float b) { return std::abs(a - b) < 0.0001f; }
template <typename T> T* find(juce::Component& root, const juce::String& title)
{
    if (auto* value = dynamic_cast<T*>(&root); value != nullptr && value->getTitle() == title) return value;
    for (auto* child : root.getChildren()) if (auto* value = find<T>(*child, title)) return value;
    return nullptr;
}
template <typename T> T* findId(juce::Component& root, const juce::String& id)
{
    if (auto* value = dynamic_cast<T*>(&root); value != nullptr && value->getComponentID() == id) return value;
    for (auto* child : root.getChildren()) if (auto* value = findId<T>(*child, id)) return value;
    return nullptr;
}
struct Listener : juce::AudioProcessorParameter::Listener
{
    int begins = 0, ends = 0, changes = 0;
    void parameterValueChanged(int, float) override { ++changes; }
    void parameterGestureChanged(int, bool starting) override { starting ? ++begins : ++ends; }
};
juce::Image render(LookParams params)
{
    juce::Image image(juce::Image::ARGB, 256, 144, true);
    juce::Graphics g(image);
    LyricRenderContext context;
    context.timed = true; context.elapsed = 1.0; context.timelineTime = 1.0; context.duration = 4.0;
    FrameRenderer::render(g, 256, 144, 1.0, "CHORUS", params, 0, 0, 0, 1.0, 1, false, context);
    return image;
}
double difference(const juce::Image& a, const juce::Image& b)
{
    double total = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
        {
            const auto p = a.getPixelAt(x,y), q = b.getPixelAt(x,y);
            total += std::abs(p.getFloatRed() - q.getFloatRed())
                   + std::abs(p.getFloatGreen() - q.getFloatGreen())
                   + std::abs(p.getFloatBlue() - q.getFloatBlue());
        }
    return total / (a.getWidth() * a.getHeight() * 3);
}
void save(const juce::File& directory, const juce::String& name, const juce::Image& image)
{
    if (directory == juce::File{}) return;
    directory.createDirectory();
    juce::FileOutputStream output(directory.getChildFile(name + ".png"));
    juce::PNGImageFormat{}.writeImageToStream(image, output);
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        LyricVSTAudioProcessor processor;
        auto& apvts = processor.getAPVTS();
        auto* blend = apvts.getParameter("preset_blend");
        require(blend != nullptr && blend->getParameterIndex() == 0 && blend->isAutomatable(), "Blend must be the first automatable parameter");
        require(blend->getNumSteps() > 10000, "Blend must not quantise intermediate values");
        require(processor.getBlendBank()->slots.size() == 2, "Expected two default slots");
        const auto initial = processor.getRawLook();
        for (float position : {0.0f, 0.17f, 0.5f, 0.89f, 1.0f})
        {
            blend->setValueNotifyingHost(position);
            const auto segment = PresetBlend::resolve(processor.getCurrentLook());
            require(segment.first == initial && segment.second == initial, "Unassigned slots must preserve the live/default look");
        }

        auto factory = PresetManager::getBuiltInPresets();
        PresetBlendBank bank;
        bank.slots.resize(3);
        bank.activeSlot = 2; // Slots 0/1 are stored looks; slot 2 is edited by Design.
        for (size_t i = 0; i < bank.slots.size(); ++i)
        {
            bank.slots[i].pendingDefault = false;
            bank.slots[i].name = factory[i].name;
            bank.slots[i].look = PresetBlend::fromPreset(factory[i], (int)i);
        }
        bank.slots[0].look.textHue = 350;
        bank.slots[1].look.textHue = 10;
        bank.slots[0].look.effects.backgroundHue = 350;
        bank.slots[1].look.effects.backgroundHue = 10;
        processor.setBlendBank(bank);
        blend->setValueNotifyingHost(0.125f);
        auto segment = PresetBlend::resolve(processor.getCurrentLook());
        require(close(segment.fraction, 0.25f), "Wrong position within first pair");
        const auto halfway = PresetBlend::interpolate(segment.first, segment.second, 0.5f);
        require(close(halfway.textHue, 0) && close(halfway.effects.backgroundHue, 0), "Hue must take the short route across zero");
        for (const auto& control : lookControls)
            if (!control.circular() && !control.stepped())
                require(close(control.get(halfway), (control.get(segment.first) + control.get(segment.second)) * 0.5f),
                        std::string("A numeric look control failed interpolation: ") + control.id);
        require(processor.getRawLook() == initial, "Blending must not overwrite ordinary automation parameters");

        const auto frozen = processor.getCurrentLook();
        auto* content = apvts.getParameter("content_revision");
        const auto beforeTransitions = content->getValue();
        bank.slots[0].transition = PresetTransition::swipe;
        bank.slots[1].transition = PresetTransition::crt;
        processor.setBlendBank(bank, false);
        require(PresetBlend::resolve(frozen).transition == PresetTransition::blend, "Offline snapshots must retain their immutable transition bank");
        require(content->getValue() == beforeTransitions, "Transition edits must not create undo/automation revisions");
        bank.slots[2].name = "Renamed";
        processor.setBlendBank(bank);
        const auto after = content->getValue();
        require(after != beforeTransitions, "Snapshot list edits must remain undoable");
        content->setValueNotifyingHost(beforeTransitions);
        processor.applyPendingContentEdit();
        require(processor.getBlendBank()->slots[2].name != "Renamed", "Host content undo did not restore the snapshot list");
        require(processor.getBlendBank()->slots[0].transition == PresetTransition::swipe
                && processor.getBlendBank()->slots[1].transition == PresetTransition::crt, "Host undo must not change transitions");
        content->setValueNotifyingHost(after);
        processor.applyPendingContentEdit();
        require(processor.getBlendBank()->slots[2].name == "Renamed"
                && processor.getBlendBank()->slots[1].transition == PresetTransition::crt, "Host redo lost snapshot configuration");

        juce::MemoryBlock state;
        processor.getStateInformation(state);
        LyricVSTAudioProcessor restored;
        restored.setStateInformation(state.getData(), (int)state.getSize());
        // The entered snapshot's look is the look layer; that is what a project saves.
        auto expectedBank = *processor.getBlendBank();
        expectedBank.slots[(size_t)expectedBank.activeSlot].look = processor.getRawLook();
        expectedBank.slots[(size_t)expectedBank.activeSlot].look.customFont.reset();
        require(PresetBlend::toState(*restored.getBlendBank()).isEquivalentTo(PresetBlend::toState(expectedBank)), "Project reload lost slot snapshots or transitions");
        require(restored.getRawLook() == processor.getRawLook(), "Project reload lost the edited look layer");
        require(close(restored.getAPVTS().getRawParameterValue("preset_blend")->load(), 0.125f), "Project reload lost automation position");
        // Old projects cannot inherit a previously loaded bank or automation.
        auto oldState = processor.getAPVTS().copyState();
        oldState.removeChild(oldState.getChildWithProperty("id", "preset_blend"), nullptr);
        juce::MemoryBlock legacy;
        auto xml = oldState.createXml();
        juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
        restored.setStateInformation(legacy.getData(), (int)legacy.getSize());
        require(restored.getBlendBank()->activeSlot == 0 && restored.getBlendBank()->slots.size() == 2
                && restored.getAPVTS().getRawParameterValue("preset_blend")->load() == 0, "Legacy restore retained blend state");

        // Endpoint identity, deterministic scrubbing and meaningful midpoint.
        const juce::File gallery = argc > 1 ? juce::File(argv[1]) : juce::File{};
        LookParams plain;
        plain.textSize = 200; plain.glow = plain.bloom = plain.noise = plain.warp = plain.scanlines = plain.chromatic = 0;
        plain.shadowBrightness = plain.sensitivity = 0;
        bank.slots.resize(2); // activeSlot stays 2: neither render recipe endpoint is live.
        bank.slots[0].look = plain;
        bank.slots[1].look = plain;
        bank.slots[1].look.textHue = 210;
        bank.slots[1].look.textSaturation = 0.8f;
        bank.slots[1].look.textSize = 100;
        bank.slots[1].look.effects.backgroundValue = 1;
        const auto a = render(bank.slots[0].look), b = render(bank.slots[1].look);
        for (auto mode : { PresetTransition::blend, PresetTransition::swipe, PresetTransition::crt })
        {
            bank.slots[0].transition = mode;
            LookParams recipe;
            recipe.blendBank = std::make_shared<const PresetBlendBank>(bank);
            require(difference(render(recipe), a) == 0, "Transition start is not exact");
            recipe.blendPosition = 1;
            require(difference(render(recipe), b) == 0, "Transition end is not exact");
            recipe.blendPosition = 0.5f;
            const auto middle = render(recipe);
            require(difference(middle, a) > 0.02 && difference(middle, b) > 0.02, "Transition midpoint did not change the scene");
            require(difference(middle, render(recipe)) == 0, "Seeking must reproduce a deterministic transition");
            save(gallery, PresetBlend::transitionName(mode), middle);
            recipe.blendPosition = 0.0001f;
            require(difference(render(recipe), a) < 0.003, "Transition pops away from its start");
            recipe.blendPosition = 0.9999f;
            require(difference(render(recipe), b) < 0.003, "Transition pops into its end");
        }

        bank.slots[1].look = bank.slots[0].look;
        bank.slots[0].transition = PresetTransition::crt;
        LookParams sameLookChannel;
        sameLookChannel.blendBank = std::make_shared<const PresetBlendBank>(bank);
        sameLookChannel.blendPosition = 0.5f;
        require(difference(render(sameLookChannel), a) > 0.1, "CRT static must work even between identical looks");

        LyricVSTAudioProcessor uiProcessor;
        {
            // These checks walk three snapshots (a new project starts with two).
            auto bank = *uiProcessor.getBlendBank();
            bank.slots.emplace_back().look = uiProcessor.getDefaultLook();
            uiProcessor.setBlendBank(std::move(bank), false);
        }
        LyricVSTAudioProcessorEditor editor(uiProcessor);
        auto* slider = find<juce::Slider>(editor, "Blend");
        auto* add = find<juce::TextButton>(editor, "Add snapshot");
        HoverHelp* help = nullptr;
        for (auto* child : editor.getChildren())
            if (auto* candidate = dynamic_cast<HoverHelp*>(child)) help = candidate;
        require(slider && add && help, "Blend controls are missing");
        auto* uiBlend = uiProcessor.getAPVTS().getParameter("preset_blend");
        Listener listener;
        uiBlend->addListener(&listener);
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent mouse(juce::Desktop::getInstance().getMainMouseSource(), { 30.0f, 12.0f },
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            slider, slider, now, { 30.0f, 12.0f }, now, 1, false);
        slider->mouseDown(mouse);
        slider->setValue(0.312345, juce::sendNotificationSync);
        slider->mouseUp(mouse);
        require(listener.begins == 1 && listener.ends == 1 && listener.changes > 0
                && close(uiBlend->getValue(), 0.312345f), "Blend slider did not report gesture/value to host");
        uiBlend->setValueNotifyingHost(0.812345f);
        require(close((float)slider->getValue(), 0.812345f), "Host automation did not update Blend slider");
        uiBlend->removeListener(&listener);
        // Entering a snapshot stores the edited look in the snapshot it left and
        // loads the entered snapshot into the look layer. Neither entering nor
        // Blend moving between snapshots reports anything to the host.
        struct HostEdits final : juce::AudioProcessorParameter::Listener
        {
            int count = 0;
            void parameterValueChanged(int, float) override { ++count; }
            void parameterGestureChanged(int, bool) override { ++count; }
        } hostEdits;
        for (auto* parameter : uiProcessor.getParameters())
            if (parameter != uiBlend) parameter->addListener(&hostEdits);
        uiBlend->setValueNotifyingHost(0.0f);
        uiProcessor.followBlendHome();
        require(uiProcessor.getHomeSnapshot() == 0 && uiProcessor.getBlendBank()->activeSlot == 0, "Blend at 0 must be home at snapshot 1");
        auto* glow = uiProcessor.getAPVTS().getParameter("glow");
        const auto layerGlow = [&] { return uiProcessor.getRawLook().glow; };
        const float defaultGlow = layerGlow();
        glow->setValueNotifyingHost(0.9f); // A real host edit reaches the layer.
        const float editedGlow = layerGlow();
        require(close(editedGlow, glow->convertFrom0to1(0.9f)), "Host parameter edits must reach the look layer");
        hostEdits.count = 0;
        uiProcessor.enterBlendSlot(1);
        require(uiProcessor.getBlendBank()->activeSlot == 1 && close(layerGlow(), defaultGlow)
                && close(uiProcessor.getBlendBank()->slots[0].look.glow, editedGlow)
                && uiBlend->getValue() == 0.0f, "Entering a snapshot must swap looks without moving Blend");
        require(hostEdits.count == 0 && close(glow->getValue(), 0.9f),
                "Entering a snapshot must not report parameter values or gestures to the host");
        require(uiProcessor.getPreviewLook().blendBank == nullptr, "Preview must show a non-home snapshot alone");
        uiProcessor.followBlendHome();
        require(uiProcessor.getBlendBank()->activeSlot == 1, "Snapshot left without Blend moving");
        glow->setValueNotifyingHost(0.4f);
        hostEdits.count = 0;
        uiBlend->setValueNotifyingHost(0.45f); // Nearest snapshot 2: the entered one becomes home.
        uiProcessor.followBlendHome();
        require(uiProcessor.getBlendBank()->activeSlot == 1 && close(layerGlow(), glow->convertFrom0to1(0.4f))
                && uiProcessor.getPreviewLook().blendBank != nullptr, "The snapshot nearest Blend must be home");
        uiBlend->setValueNotifyingHost(1.0f);
        // Between Blend moving and the timer entering the new home, the
        // preview already shows the blend, never the old snapshot alone.
        require(uiProcessor.getBlendBank()->activeSlot == 1 && uiProcessor.getHomeSnapshot() == 2
                    && uiProcessor.getPreviewLook().blendBank != nullptr,
                "Moving Blend never flashes the previously entered snapshot alone");
        uiProcessor.followBlendHome();
        require(uiProcessor.getBlendBank()->activeSlot == 2 && close(layerGlow(), defaultGlow)
                && close(uiProcessor.getBlendBank()->slots[1].look.glow, glow->convertFrom0to1(0.4f)),
                "Moving Blend must enter the nearest snapshot, keeping the edits of the one left");
        uiBlend->setValueNotifyingHost(0.0f);
        uiProcessor.followBlendHome();
        require(uiProcessor.getBlendBank()->activeSlot == 0 && close(layerGlow(), editedGlow)
                && uiProcessor.getBlendBank()->slots[0].name == "Custom look", "Returning home did not restore its look");
        require(hostEdits.count == 0, "Blend moving between snapshots must not write parameters, gestures or undo steps");
        // Design shows the entered snapshot's values (from the layer), silently.
        auto* glowSlider = findId<juce::Slider>(editor, "glow");
        require(glowSlider != nullptr, "Glow slider not found");
        uiProcessor.enterBlendSlot(2);
        editor.timerCallback();
        require(close((float)glowSlider->getValue(), defaultGlow) && hostEdits.count == 0,
                "Design must show the entered snapshot without reporting to the host");
        uiProcessor.enterBlendSlot(0);
        editor.timerCallback();
        require(close((float)glowSlider->getValue(), editedGlow), "Design did not show the home snapshot again");
        for (auto* parameter : uiProcessor.getParameters())
            if (parameter != uiBlend) parameter->removeListener(&hostEdits);
        add->onClick(); add->onClick();
        require(!help->getDescription().contains("6+"), "CPU warning arrived before sixth slot");
        add->onClick();
        require(uiProcessor.getBlendBank()->slots.size() == 6 && help->getDescription().contains("CPU"), "Sixth slot must show CPU warning under preview");
        require(find<juce::Button>(editor, "Snapshot node 5") != nullptr, "Additional slots need transition dots");
        for (int i = 6; i < PresetBlendBank::maximumSlots; ++i) add->onClick();
        require(!add->isEnabled(), "Slot safety limit not enforced");
        // Snapshots can be removed down to one; removing the entered snapshot
        // enters the new home and loads its look.
        uiBlend->setValueNotifyingHost(1.0f);
        uiProcessor.followBlendHome();
        const int last = (int)uiProcessor.getBlendBank()->slots.size() - 1;
        require(uiProcessor.getBlendBank()->activeSlot == last, "Blend at 1 must enter the last snapshot");
        uiProcessor.removeSnapshot(last);
        require(uiProcessor.getBlendBank()->activeSlot == last - 1, "Removing the entered snapshot must enter the new home");
        while (uiProcessor.getBlendBank()->slots.size() > 1)
            uiProcessor.removeSnapshot(0);
        uiProcessor.removeSnapshot(0);
        require(uiProcessor.getBlendBank()->slots.size() == 1 && uiProcessor.getBlendBank()->activeSlot == 0,
                "Snapshots must be removable down to exactly one");
        require(PresetBlend::resolve(uiProcessor.getCurrentLook()).first == uiProcessor.getRawLook(),
                "A single snapshot must render the live look");
        juce::MemoryBlock single;
        uiProcessor.getStateInformation(single);
        LyricVSTAudioProcessor singleRestored;
        singleRestored.setStateInformation(single.getData(), (int)single.getSize());
        require(singleRestored.getBlendBank()->slots.size() == 1, "A one-snapshot bank did not survive reload");
        editor.setSize(760, 620);
        require(slider->getWidth() > 50 && add->getRight() <= add->getParentWidth(), "Blend controls overflow compact editor");
        std::cout << "Preset blend state, interpolation, host automation, transitions and UI checks passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
