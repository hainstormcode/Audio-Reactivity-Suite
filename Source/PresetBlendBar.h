#pragma once
#include "PluginProcessor.h"
#include "LyricLookAndFeel.h"

// Compact, horizontally scrollable scene strip. Its sole automation control is
// Blend; selecting scenes never floods the host with dozens of parameter edits.
class PresetBlendBar final : public juce::Component, private juce::Timer
{
public:
    PresetBlendBar(LyricVSTAudioProcessor& owner, PresetManager& library)
        : processor(owner), presets(library)
    {
        setTitle("Preset blend strip");
        addAndMakeVisible(label);
        label.setText("Blend", juce::dontSendNotification);
        label.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        label.setColour(juce::Label::textColourId, LyricTheme::text);
        addAndMakeVisible(slider);
        slider.setTitle("Blend");
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
        slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
        slider.setTooltip("Automate Blend in your DAW to travel through the slots from left to right. Dots choose how each pair transitions. Live look follows Design; preset slots are stored snapshots.");
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), "preset_blend", slider);
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&strip, false);
        viewport.setScrollBarsShown(false, true);
        viewport.setScrollBarThickness(5);
        addAndMakeVisible(add);
        add.setTitle("Add blend slot");
        add.setTooltip("Add a preset slot. Slots are spaced evenly across Blend; adding or removing one changes existing automation's scene positions. Scroll the strip to reach more slots.");
        add.onClick = [this]
        {
            auto bank = *processor.getBlendBank();
            if (bank.slots.size() >= PresetBlendBank::maximumSlots) return;
            bank.slots.emplace_back();
            processor.setBlendBank(std::move(bank));
            sync();
            viewport.setViewPosition(strip.getWidth(), 0);
        };
        sync();
        startTimerHz(15);
    }

    std::function<void(bool)> onSlotWarning;

    void resized() override
    {
        auto bounds = getLocalBounds();
        label.setBounds(bounds.removeFromLeft(46).withHeight(32));
        slider.setBounds(bounds.removeFromLeft(getWidth() < 1000 ? 140 : 180).withHeight(32));
        bounds.removeFromLeft(18);
        add.setBounds(bounds.removeFromRight(32).withHeight(30));
        bounds.removeFromRight(10);
        viewport.setBounds(bounds);
        int x = 0;
        const int slotWidth = juce::jlimit(112, 184,
            (viewport.getWidth() - juce::jmax(0, (int)buttons.size() - 1) * 30) / juce::jmax(1, (int)buttons.size()));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i]->setBounds(x, 0, slotWidth, 30);
            x += slotWidth;
            if (i < dots.size()) { dots[i]->setBounds(x, 0, 30, 30); x += 30; }
        }
        strip.setSize(juce::jmax(viewport.getWidth(), x), 32);
    }

private:
    class TransitionDot final : public juce::Button
    {
    public:
        explicit TransitionDot(PresetTransition value) : juce::Button("Transition"), mode(value) {}
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto centre = getLocalBounds().toFloat().getCentre();
            g.setColour(LyricTheme::border);
            g.drawHorizontalLine((int)centre.y, 0.0f, (float)getWidth());
            const auto circle = juce::Rectangle<float>(18, 18).withCentre(centre);
            g.setColour(over ? LyricTheme::accent : LyricTheme::raised);
            g.fillEllipse(circle);
            g.setColour(mode == PresetTransition::blend ? LyricTheme::muted : LyricTheme::accent);
            if (over) g.setColour(LyricTheme::canvas);
            if (mode == PresetTransition::blend) g.fillEllipse(centre.x - 2, centre.y - 2, 4, 4);
            else
            {
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText(mode == PresetTransition::swipe ? ">" : "~", circle, juce::Justification::centred);
            }
        }
        PresetTransition mode;
    };

    void timerCallback() override { sync(); }
    void sync()
    {
        const auto bank = processor.getBlendBank();
        if (bank != lastBank)
        {
            lastBank = bank;
            buttons.clear(); dots.clear();
            for (size_t i = 0; i < bank->slots.size(); ++i)
            {
                auto button = std::make_unique<juce::TextButton>(juce::String((int)i + 1) + "  " + bank->slots[i].name);
                button->setTitle("Blend slot " + juce::String((int)i + 1));
                button->setTooltip("Slot " + juce::String((int)i + 1) + ": " + bank->slots[i].name
                    + ". Click to choose a preset, capture the Live look, or remove this slot. Design edits only affect Live look slots.");
                button->onClick = [this, i] { slotMenu(i); };
                strip.addAndMakeVisible(*button);
                buttons.push_back(std::move(button));
                if (i + 1 < bank->slots.size())
                {
                    auto dot = std::make_unique<TransitionDot>(bank->slots[i].transition);
                    dot->setTitle("Transition " + juce::String((int)i + 1));
                    dot->setTooltip("Between slots " + juce::String((int)i + 1) + " and " + juce::String((int)i + 2)
                                    + ": " + PresetBlend::transitionName(bank->slots[i].transition) + ". Click to change transition.");
                    dot->onClick = [this, i] { transitionMenu(i); };
                    strip.addAndMakeVisible(*dot);
                    dots.push_back(std::move(dot));
                }
            }
            add.setEnabled(bank->slots.size() < PresetBlendBank::maximumSlots);
            if (onSlotWarning) onSlotWarning(bank->slots.size() >= 6);
            resized();
        }
        const float position = processor.getAPVTS().getRawParameterValue("preset_blend")->load()
                               * (float)(buttons.size() - 1);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const float weight = juce::jmax(0.0f, 1.0f - std::abs(position - (float)i));
            buttons[i]->setColour(juce::TextButton::buttonColourId,
                                  LyricTheme::raised.interpolatedWith(LyricTheme::accent, weight * 0.23f));
        }
    }

    void transitionMenu(size_t index)
    {
        juce::PopupMenu menu;
        const auto bank = processor.getBlendBank();
        for (int i = 0; i < 3; ++i)
            menu.addItem(i + 1, PresetBlend::transitionName((PresetTransition)i), true,
                         bank->slots[index].transition == (PresetTransition)i);
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(dots[index].get()),
            [safe, index, bank](int choice)
            {
                if (safe == nullptr || choice == 0 || safe->processor.getBlendBank() != bank) return;
                auto edited = *bank;
                edited.slots[index].transition = (PresetTransition)(choice - 1);
                safe->processor.setBlendBank(std::move(edited));
            });
    }

    void slotMenu(size_t index)
    {
        const auto bank = processor.getBlendBank();
        const auto available = presets.getPresets();
        juce::PopupMenu menu, factory, user;
        menu.addItem(1, "Use Live look", true, bank->slots[index].live);
        menu.addItem(2, "Capture Live look");
        for (size_t i = 0; i < available.size(); ++i)
            (available[i].isFactory ? factory : user).addItem(100 + (int)i, available[i].name);
        menu.addSubMenu("Factory presets", factory);
        menu.addSubMenu("Your presets", user, user.getNumItems() > 0);
        menu.addSeparator();
        menu.addItem(3, "Remove slot", bank->slots.size() > 3);
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttons[index].get()),
            [safe, index, available, bank](int choice)
            {
                if (safe == nullptr || choice == 0 || safe->processor.getBlendBank() != bank) return;
                auto edited = *bank;
                auto& slot = edited.slots[index];
                if (choice == 1) { slot.live = true; slot.name = "Live look"; }
                else if (choice == 2)
                {
                    slot.live = false; slot.name = "Captured look";
                    slot.look = safe->processor.getRawCrtParams();
                }
                else if (choice == 3) edited.slots.erase(edited.slots.begin() + (int)index);
                else if (choice >= 100 && (size_t)(choice - 100) < available.size())
                {
                    const auto& preset = available[(size_t)(choice - 100)];
                    slot.live = false; slot.name = preset.name;
                    slot.look = PresetBlend::fromPreset(preset, safe->processor.getRawCrtParams().fontChoice);
                }
                else return;
                safe->processor.setBlendBank(std::move(edited));
            });
    }

    LyricVSTAudioProcessor& processor;
    PresetManager& presets;
    juce::Label label;
    juce::Slider slider;
    juce::Component strip;
    juce::Viewport viewport;
    juce::TextButton add { "+" };
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::vector<std::unique_ptr<TransitionDot>> dots;
    std::shared_ptr<const PresetBlendBank> lastBank;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
