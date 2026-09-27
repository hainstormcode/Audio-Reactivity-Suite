#pragma once
#include "PluginProcessor.h"
#include "LyricLookAndFeel.h"
#include "LookLibrary.h"
#include "LookAdvice.h"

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
        slider.setTooltip("Automate Blend in your DAW to travel through the snapshots from left to right. The small circles below mark each snapshot: click one to set Blend exactly there. Snapshot nodes choose how each pair transitions. Click a snapshot to edit it in Design.");
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), "preset_blend", slider);
        addAndMakeVisible(marks);
        marks.slider = &slider;
        marks.onPick = [this](int index, int count)
        {
            // Exactly the snapshot's own position; the slider never snaps.
            auto* parameter = processor.getAPVTS().getParameter("preset_blend");
            if (parameter == nullptr) return;
            const float value = count > 1 ? (float)index / (float)(count - 1) : 0.0f;
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
            parameter->endChangeGesture();
        };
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
    // Hovering a transition node previews it (-1: none).
    std::function<void(int transitionIndex)> onTransitionHover;
    // Compare two snapshots side by side in the preview.
    std::function<void(int first, int second)> onCompare;
    std::function<void(const juce::String&)> onNotice;

    void showTransitionMenu(int index)
    {
        if (index >= 0 && index < (int)dots.size()) transitionMenu((size_t)index);
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        label.setBounds(bounds.removeFromLeft(46).withHeight(32));
        const auto sliderArea = bounds.removeFromLeft(getWidth() < 1000 ? 140 : 180);
        slider.setBounds(sliderArea.withHeight(26));
        marks.setBounds(sliderArea.withTrimmedTop(24).withHeight(juce::jmax(12, sliderArea.getHeight() - 24)));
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
        int slotIndex = 0;
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            juce::TextButton::paintButton(g, over, down);
            // The snapshot's colour, as on the timeline's Blend lane.
            g.setColour(LyricTheme::snapshotColour(slotIndex).withAlpha(0.85f));
            g.fillRoundedRectangle(6.0f, (float)getHeight() * 0.5f - 5.0f, 3.0f, 10.0f, 1.5f);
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

    // One small circle under the Blend slider per snapshot, at exactly that
    // snapshot's Blend position. Clicking one moves Blend there; the slider
    // itself stays free (no magnetism).
    class SnapshotMarks final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        juce::Slider* slider = nullptr;
        int count = 0;
        std::function<void(int, int)> onPick;

        SnapshotMarks() { setTitle("Snapshot positions"); }

        float xFor(int index) const
        {
            if (slider == nullptr) return 0.0f;
            const double value = count > 1 ? (double)index / (double)(count - 1) : 0.0;
            // The slider's own mapping, so each circle sits under the thumb's
            // position for that value, then into this component's space.
            return (float)slider->getPositionOfValue(value) + (float)(slider->getX() - getX());
        }

        int indexAt(juce::Point<int> p) const
        {
            for (int i = 0; i < count; ++i)
                if (std::abs((float)p.x - xFor(i)) <= 7.0f) return i;
            return -1;
        }

        void paint(juce::Graphics& g) override
        {
            const float y = (float)getHeight() * 0.5f;
            for (int i = 0; i < count; ++i)
            {
                const bool over = i == hovered;
                const float size = over ? 9.0f : 6.0f;
                const auto circle = juce::Rectangle<float>(size, size).withCentre({ xFor(i), y });
                g.setColour(over ? LyricTheme::accent : LyricTheme::muted.withAlpha(0.8f));
                g.fillEllipse(circle);
            }
        }

        void mouseMove(const juce::MouseEvent& e) override { setHovered(indexAt(e.getPosition())); }
        void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }
        void mouseUp(const juce::MouseEvent& e) override
        {
            const int index = indexAt(e.getPosition());
            if (index >= 0 && onPick) onPick(index, count);
        }
        juce::String getTooltipFor(int index) const
        {
            return "Go to snapshot " + juce::String(index + 1) + " exactly";
        }

    private:
        int hovered = -1;
        void setHovered(int index)
        {
            if (index == hovered) return;
            hovered = index;
            setMouseCursor(index >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            setTooltip(index >= 0 ? getTooltipFor(index) : juce::String());
            repaint();
        }
    };

    class TransitionDot final : public juce::Button
    {
    public:
        explicit TransitionDot(PresetTransition value) : juce::Button("Transition"), mode(value) {}
        std::function<void(bool)> onHover;
        void mouseEnter(const juce::MouseEvent& e) override { juce::Button::mouseEnter(e); if (onHover) onHover(true); }
        void mouseExit(const juce::MouseEvent& e) override { juce::Button::mouseExit(e); if (onHover) onHover(false); }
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
                g.drawText(mode == PresetTransition::swipe ? ">" : mode == PresetTransition::tear ? "=" : "~",
                           circle, juce::Justification::centred);
            }
        }
        PresetTransition mode;
    };

    void timerCallback() override { sync(); }
    void sync()
    {
        const auto bank = processor.getBlendBank();
        // Only transition changes (e.g. dragging a transition's amount in its
        // menu): update the nodes in place, keeping the menu's target alive.
        const auto sameStructure = [&]
        {
            if (lastBank == nullptr || lastBank->slots.size() != bank->slots.size()
                || lastBank->activeSlot != bank->activeSlot || dots.size() + 1 != bank->slots.size())
                return false;
            for (size_t i = 0; i < bank->slots.size(); ++i)
                if (lastBank->slots[i].name != bank->slots[i].name) return false;
            return true;
        };
        if (bank != lastBank && sameStructure())
        {
            lastBank = bank;
            for (size_t i = 0; i < dots.size(); ++i)
                if (dots[i]->mode != bank->slots[i].transition)
                {
                    dots[i]->mode = bank->slots[i].transition;
                    dots[i]->setTooltip("Between slots " + juce::String((int)i + 1) + " and " + juce::String((int)i + 2)
                                        + ": " + PresetBlend::transitionName(bank->slots[i].transition)
                                        + ". Click to change the transition (not part of undo or automation).");
                    dots[i]->repaint();
                }
        }
        if (bank != lastBank)
        {
            lastBank = bank;
            buttons.clear(); dots.clear();
            for (size_t i = 0; i < bank->slots.size(); ++i)
            {
                auto button = std::make_unique<SlotButton>(juce::String((int)i + 1) + "  " + bank->slots[i].name);
                button->slotIndex = (int)i;
                const bool entered = (int)i == bank->activeSlot;
                button->entered = entered;
                button->temporary = false; // Updated every tick in sync().
                button->setTitle("Snapshot " + juce::String((int)i + 1) + (entered ? " (editing)" : ""));
                button->setTooltip("Snapshot " + juce::String((int)i + 1) + ": " + bank->slots[i].name
                    + (entered ? ". Editing: Design changes this snapshot's look. Unless it is nearest Blend, the edit is temporary: moving Blend enters the nearest snapshot."
                                 : ". Click to edit this snapshot; the one you leave keeps its settings.")
                    + " Right-click to duplicate, vary, copy a stage from another snapshot, compare, or remove it.");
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
                    dot->onHover = [this, i](bool over) { if (onTransitionHover) onTransitionHover(over ? (int)i : -1); };
                    strip.addAndMakeVisible(*dot);
                    dots.push_back(std::move(dot));
                }
            }
            add.setEnabled(bank->slots.size() < PresetBlendBank::maximumSlots);
            marks.count = (int)bank->slots.size();
            marks.repaint();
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

    // A labelled slider inside the transition menu; edits apply live.
    class AmountItem final : public juce::PopupMenu::CustomComponent
    {
    public:
        AmountItem(const juce::String& name, float value, std::function<void(float)> onChange)
            : juce::PopupMenu::CustomComponent(false)
        {
            label.setText(name, juce::dontSendNotification);
            label.setFont(juce::FontOptions(12.0f));
            label.setColour(juce::Label::textColourId, LyricTheme::text);
            addAndMakeVisible(label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 20);
            slider.setRange(0.0, 100.0, 1.0);
            slider.setTextValueSuffix("%");
            slider.setValue(value * 100.0, juce::dontSendNotification);
            slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
            slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
            slider.onValueChange = [this, onChange] { onChange((float)slider.getValue() / 100.0f); };
            addAndMakeVisible(slider);
        }
        void getIdealSize(int& w, int& h) override { w = 250; h = 30; }
        void resized() override
        {
            auto area = getLocalBounds().reduced(8, 3);
            label.setBounds(area.removeFromLeft(96));
            slider.setBounds(area);
        }
    private:
        juce::Label label;
        juce::Slider slider;
    };

    void transitionMenu(size_t index)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        const auto bank = processor.getBlendBank();
        for (int i = 0; i <= lastTransition; ++i)
            menu.addItem(i + 1, PresetBlend::transitionName((PresetTransition)i), true,
                         bank->slots[index].transition == (PresetTransition)i);
        const auto mode = bank->slots[index].transition;
        if (mode == PresetTransition::crt || mode == PresetTransition::tear)
        {
            menu.addSeparator();
            const juce::Component::SafePointer<PresetBlendBar> self(this);
            menu.addCustomItem(-1, std::make_unique<AmountItem>(
                mode == PresetTransition::crt ? "Static opacity" : "Tear strength",
                bank->slots[index].transitionAmount,
                [self, index](float value)
                {
                    if (self == nullptr) return;
                    auto edited = *self->processor.getBlendBank();
                    if (index + 1 >= edited.slots.size()) return;
                    edited.slots[index].transitionAmount = value;
                    self->processor.setBlendBank(std::move(edited), false);
                }), nullptr, "Transition amount");
        }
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
        juce::PopupMenu menu, factory, user, copyStage, compare;
        menu.setLookAndFeel(&getLookAndFeel());
        for (size_t i = 0; i < available.size(); ++i)
            (available[i].isFactory ? factory : user).addItem(100 + (int)i, available[i].name);
        for (size_t other = 0; other < bank->slots.size(); ++other)
        {
            if (other == index) continue;
            juce::PopupMenu stages;
            for (const auto& info : lookStages)
                if (LookLibrary::stageCanBeSaved(info.stage))
                    stages.addItem(1000 + (int)other * 16 + (int)info.stage, info.name);
            const auto label = juce::String((int)other + 1) + "  " + bank->slots[other].name;
            copyStage.addSubMenu(label, stages);
            compare.addItem(500 + (int)other, label);
        }
        menu.addSectionHeader("Snapshot " + juce::String((int)index + 1));
        menu.addItem(3, "Duplicate", bank->slots.size() < PresetBlendBank::maximumSlots);
        menu.addItem(4, "Vary a little");
        menu.addSubMenu("Copy a stage from", copyStage, bank->slots.size() > 1);
        menu.addSubMenu("Compare side by side with", compare, bank->slots.size() > 1);
        menu.addSeparator();
        menu.addSubMenu("Factory looks", factory);
        menu.addSubMenu("Your looks", user, user.getNumItems() > 0);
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
                if (choice >= 500 && choice < 1000) { if (safe->onCompare) safe->onCompare((int)index, choice - 500); return; }
                auto& processor = safe->processor;
                auto edited = *processor.getBlendBank();
                if (index >= edited.slots.size()) return;
                // The entered snapshot's live look is in the look layer.
                const auto lookOf = [&](size_t slot)
                {
                    auto look = (int)slot == edited.activeSlot ? processor.getRawLook() : edited.slots[slot].look;
                    look.customFont.reset();
                    return look;
                };
                auto& slot = edited.slots[index];
                const bool entered = (int)index == edited.activeSlot;
                if (choice == 1) { slot.name = "Default"; slot.look = processor.getDefaultLook(); }
                else if (choice == 3)
                {
                    auto copy = slot;
                    copy.look = lookOf(index);
                    copy.name = slot.name + " copy";
                    edited.slots.insert(edited.slots.begin() + (long)index + 1, copy);
                    if (edited.activeSlot > (int)index) ++edited.activeSlot;
                    processor.setBlendBank(std::move(edited));
                    if (safe->onNotice) safe->onNotice("Duplicated snapshot " + juce::String((int)index + 1)
                                                        + ": Blend positions of later snapshots moved along");
                    return;
                }
                else if (choice == 4)
                {
                    slot.look = varied(lookOf(index));
                    if (safe->onNotice) safe->onNotice("Varied snapshot " + juce::String((int)index + 1) + " a little");
                }
                else if (choice >= 1000)
                {
                    const size_t source = (size_t)((choice - 1000) / 16);
                    const auto stage = (LookStage)((choice - 1000) % 16);
                    if (source >= edited.slots.size()) return;
                    auto look = lookOf(index);
                    LookLibrary::apply(look, LookLibrary::capture(lookOf(source), stage, {}));
                    slot.look = look;
                    if (safe->onNotice) safe->onNotice("Copied " + juce::String(stageInfo(stage).name) + " from snapshot "
                                                        + juce::String((int)source + 1));
                }
                else if (choice >= 100 && (size_t)(choice - 100) < available.size())
                {
                    const auto& preset = available[(size_t)(choice - 100)];
                    slot.name = preset.name;
                    slot.look = PresetBlend::fromPreset(preset, entered ? processor.getRawLook().fontChoice
                                                                        : slot.look.fontChoice);
                }
                else return;
                const auto look = slot.look;
                processor.setBlendBank(std::move(edited));
                if (entered) processor.loadLayer(look); // Silent, like entering.
            });
    }

    // Small random changes to the controls the look already uses.
    static LookParams varied(LookParams look)
    {
        juce::Random random;
        for (const auto& control : lookControls)
        {
            if (control.stepped() || control.hidden || control.page == LookPage::quick) continue;
            const auto& info = pageInfo(control.page);
            if (info.bypassId != nullptr && !LookAdvice::pageOn(info, LookAdvice::valuesOf(look))) continue;
            if (LookAdvice::activeIdsOf(info).contains(control.id)) continue;
            const float span = control.maximum - control.minimum;
            float next = control.get(look) + (random.nextFloat() * 2.0f - 1.0f) * 0.08f * span;
            next = control.circular() ? control.minimum + std::fmod(next - control.minimum + span, span)
                                      : juce::jlimit(control.minimum, control.maximum, next);
            control.ref(look) = next;
        }
        return look;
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
    SnapshotMarks marks;
    juce::Component strip;
    juce::Viewport viewport;
    juce::TextButton add { "+" };
    std::vector<std::unique_ptr<SlotButton>> buttons;
    std::vector<std::unique_ptr<TransitionDot>> dots;
    std::shared_ptr<const PresetBlendBank> lastBank;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
