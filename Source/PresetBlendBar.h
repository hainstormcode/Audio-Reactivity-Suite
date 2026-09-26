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
        setTitle("Snapshot strip");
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
        slider.setTooltip("Automate Blend in your DAW to travel through the snapshots from left to right. Snapshot nodes choose how each pair transitions. Click a snapshot to edit it in Design; moving Blend returns to the first snapshot.");
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), "preset_blend", slider);
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&strip, false);
        viewport.setScrollBarsShown(false, true);
        viewport.setScrollBarThickness(5);
        strip.addAndMakeVisible(add);
        add.setTitle("Add snapshot");
        add.setTooltip("Add a snapshot with the default look. Snapshots are spaced evenly across Blend; adding or removing one changes existing automation's scene positions. Scroll the strip to reach more snapshots.");
        add.onClick = [this]
        {
            auto bank = *processor.getBlendBank();
            if (bank.slots.size() >= PresetBlendBank::maximumSlots) return;
            bank.slots.emplace_back().look = processor.getDefaultLook();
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
        viewport.setBounds(bounds);
        // The + button follows the rightmost snapshot and scrolls with it.
        constexpr int addWidth = 32, addGap = 10;
        int x = 0;
        const int slotWidth = juce::jlimit(112, 184,
            (viewport.getWidth() - addWidth - addGap - juce::jmax(0, (int)buttons.size() - 1) * 30)
                / juce::jmax(1, (int)buttons.size()));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i]->setBounds(x, 0, slotWidth, 30);
            x += slotWidth;
            if (i < dots.size()) { dots[i]->setBounds(x, 0, 30, 30); x += 30; }
        }
        add.setBounds(x + addGap, 0, addWidth, 30);
        x += addGap + addWidth;
        strip.setSize(juce::jmax(viewport.getWidth(), x), 32);
    }

private:
    // Left click enters the slot; right click (or Ctrl-click) opens its menu.
    class SlotButton final : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;
        std::function<void()> onMenu;
        bool entered = false, temporary = false;
        void clicked(const juce::ModifierKeys& modifiers) override
        {
            if (modifiers.isPopupMenu()) { if (onMenu) onMenu(); }
            else if (onClick) onClick();
        }
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            juce::TextButton::paintButton(g, over, down);
            if (!entered) return;
            auto bounds = getLocalBounds().toFloat().reduced(1.0f);
            // A snapshot other than home is only a temporary edit: it blinks.
            const bool lit = !temporary || juce::Time::getMillisecondCounter() % 900 < 520;
            if (temporary)
            {
                g.setColour(LyricTheme::accent.withAlpha(lit ? 0.22f : 0.06f));
                g.fillRoundedRectangle(bounds, juce::jmin(7.0f, bounds.getHeight() * 0.24f));
            }
            g.setColour(LyricTheme::accent.withAlpha(lit ? 1.0f : 0.25f));
            g.drawRoundedRectangle(bounds, juce::jmin(7.0f, bounds.getHeight() * 0.24f), 1.5f);
            g.fillRoundedRectangle(juce::Rectangle<float>(18.0f, 2.0f).withCentre({ bounds.getCentreX(), bounds.getBottom() - 3.0f }), 1.0f);
        }
    };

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
                auto button = std::make_unique<SlotButton>(juce::String((int)i + 1) + "  " + bank->slots[i].name);
                const bool entered = (int)i == bank->activeSlot;
                button->entered = entered;
                button->temporary = false; // Updated every tick in sync().
                button->setTitle("Snapshot " + juce::String((int)i + 1) + (entered ? " (editing)" : ""));
                button->setTooltip("Snapshot " + juce::String((int)i + 1) + ": " + bank->slots[i].name
                    + (entered ? ". Editing: Design changes this snapshot's look. Unless it is nearest Blend, the edit is temporary: moving Blend enters the nearest snapshot."
                                 : ". Click to edit this snapshot; the one you leave keeps its settings.")
                    + " Right-click for presets, reset or removal.");
                button->onClick = [this, i] { processor.enterBlendSlot((int)i); };
                button->onMenu = [this, i] { slotMenu(i); };
                strip.addAndMakeVisible(*button);
                buttons.push_back(std::move(button));
                if (i + 1 < bank->slots.size())
                {
                    auto dot = std::make_unique<TransitionDot>(bank->slots[i].transition);
                    dot->setTitle("Snapshot node " + juce::String((int)i + 1));
                    dot->setTooltip("Between slots " + juce::String((int)i + 1) + " and " + juce::String((int)i + 2)
                                    + ": " + PresetBlend::transitionName(bank->slots[i].transition) + ". Click to change the transition (not part of undo or automation).");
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
        const int home = processor.getHomeSnapshot();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const float weight = juce::jmax(0.0f, 1.0f - std::abs(position - (float)i));
            buttons[i]->setColour(juce::TextButton::buttonColourId,
                                  LyricTheme::raised.interpolatedWith(LyricTheme::accent, weight * 0.23f));
            const bool temporary = buttons[i]->entered && (int)i != home;
            if (temporary != buttons[i]->temporary) { buttons[i]->temporary = temporary; buttons[i]->repaint(); }
            if (temporary) buttons[i]->repaint(); // Blink.
        }
    }

    void transitionMenu(size_t index)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        const auto bank = processor.getBlendBank();
        for (int i = 0; i < 3; ++i)
            menu.addItem(i + 1, PresetBlend::transitionName((PresetTransition)i), true,
                         bank->slots[index].transition == (PresetTransition)i);
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(dots[index].get()),
            [safe, index](int choice)
            {
                // Apply to the bank as it is now: it may have been republished
                // (e.g. by Blend entering another snapshot) while the menu was open.
                if (safe == nullptr || choice == 0) return;
                auto edited = *safe->processor.getBlendBank();
                if (index + 1 >= edited.slots.size()) return;
                edited.slots[index].transition = (PresetTransition)(choice - 1);
                safe->processor.setBlendBank(std::move(edited), false);
            });
    }

    void slotMenu(size_t index)
    {
        const auto bank = processor.getBlendBank();
        const auto available = presets.getPresets();
        juce::PopupMenu menu, factory, user;
        menu.setLookAndFeel(&getLookAndFeel());
        for (size_t i = 0; i < available.size(); ++i)
            (available[i].isFactory ? factory : user).addItem(100 + (int)i, available[i].name);
        menu.addSubMenu("Factory presets", factory);
        menu.addSubMenu("Your presets", user, user.getNumItems() > 0);
        menu.addItem(1, "Reset to default look");
        menu.addSeparator();
        menu.addItem(2, "Remove snapshot...", bank->slots.size() > 1);
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttons[index].get()),
            [safe, index, available](int choice)
            {
                // Apply to the bank as it is now: it may have been republished
                // (e.g. by Blend entering another snapshot) while the menu was open.
                if (safe == nullptr || choice == 0) return;
                if (choice == 2) { safe->confirmRemove(index); return; }
                auto& processor = safe->processor;
                auto edited = *processor.getBlendBank();
                if (index >= edited.slots.size()) return;
                auto& slot = edited.slots[index];
                const bool entered = (int)index == edited.activeSlot;
                if (choice == 1) { slot.name = "Default"; slot.look = processor.getDefaultLook(); }
                else if (choice >= 100 && (size_t)(choice - 100) < available.size())
                {
                    const auto& preset = available[(size_t)(choice - 100)];
                    slot.name = preset.name;
                    slot.look = PresetBlend::fromPreset(preset, entered ? processor.getRawCrtParams().fontChoice
                                                                        : slot.look.fontChoice);
                }
                else return;
                const auto look = slot.look;
                processor.setBlendBank(std::move(edited));
                if (entered) processor.loadLayer(look); // Silent, like entering.
            });
    }

    void confirmRemove(size_t index)
    {
        const auto bank = processor.getBlendBank();
        if (index >= bank->slots.size() || bank->slots.size() <= 1) return;
        const auto name = bank->slots[index].name;
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon,
            "Remove snapshot?",
            "Remove snapshot " + juce::String((int)index + 1) + " (" + name + ")? "
                + "Blend automation will move to the remaining snapshots' new positions.",
            this,
            juce::ModalCallbackFunction::create([safe, index, name](int result)
            {
                if (result != 1 || safe == nullptr) return;
                const auto current = safe->processor.getBlendBank();
                // Only remove the snapshot the user confirmed.
                if (index < current->slots.size() && current->slots[index].name == name)
                    safe->processor.removeSnapshot((int)index);
            }));
    }

    LyricVSTAudioProcessor& processor;
    PresetManager& presets;
    juce::Label label;
    juce::Slider slider;
    juce::Component strip;
    juce::Viewport viewport;
    juce::TextButton add { "+" };
    std::vector<std::unique_ptr<SlotButton>> buttons;
    std::vector<std::unique_ptr<TransitionDot>> dots;
    std::shared_ptr<const PresetBlendBank> lastBank;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
