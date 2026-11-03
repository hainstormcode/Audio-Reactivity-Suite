#pragma once
#include <set>
#include "PluginProcessor.h"
#include "LyricLookAndFeel.h"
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
        label.setText("BLEND", juce::dontSendNotification);
        label.setFont(LyricTheme::Type::overline());
        label.setColour(juce::Label::textColourId, LyricTheme::muted);
        label.setBorderSize({ 0, 0, 0, 0 });
        addAndMakeVisible(slider);
        slider.setTitle("Blend");
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
        slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
        normalTooltip = AppMode::pick("Automate Blend in your DAW to travel through the snapshots from left to right. ",
                                      "Blend travels through the snapshots from left to right; draw it over the song in the timeline's Blend lane. ")
                        + "The small circles below mark each snapshot: click one to set Blend exactly there. Snapshot nodes choose how each pair transitions. Click a snapshot to edit it in Design.";
        slider.setTooltip(normalTooltip);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.getAPVTS(), "preset_blend", slider);
        // The app: once the timeline's Blend lane has points it commands Blend
        // (the slider follows it, greyed out) until the lane is cleared.
        addChildComponent(commandedNote);
        commandedNote.setText(commandedText, juce::dontSendNotification);
        commandedNote.setFont(LyricTheme::ui(9.5f));
        commandedNote.setColour(juce::Label::textColourId, LyricTheme::subtle);
        commandedNote.setJustificationType(juce::Justification::topLeft);
        commandedNote.setBorderSize({ 0, 0, 0, 0 });
        commandedNote.setInterceptsMouseClicks(false, false);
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
        LyricTheme::setStyle(add, LyricTheme::ButtonStyle::secondary, "plus", true);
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

    // Brings the bar up to date now (its timer does this 15 times a second).
    void refresh() { sync(); }

    std::function<void(bool)> onSlotWarning;
    // Hovering a transition node previews it (-1: none).
    std::function<void(int transitionIndex)> onTransitionHover;
    std::function<void(const juce::String&)> onNotice;

    // A click on snapshot `index`: plain enters it, Cmd or Shift selects,
    // right-click (or Ctrl-click) opens its menu, or the selection's.
    void snapshotClicked(int index, juce::ModifierKeys modifiers)
    {
        if (index < 0 || index >= (int)buttons.size()) return;
        const auto i = (size_t)index;
        if (modifiers.isPopupMenu())
        {
            if (selection.size() > 1 && selection.count(index) > 0) { selectionMenu(i); return; }
            clearSelection();
            slotMenu(i);
        }
        else if (modifiers.isCommandDown() || modifiers.isShiftDown()) select(index, modifiers.isShiftDown());
        else
        {
            clearSelection();
            processor.enterBlendSlot(index);
        }
    }

    // The snapshots picked with Cmd- or Shift-click (in order).
    std::vector<int> getSelection() const { return { selection.begin(), selection.end() }; }

    void showTransitionMenu(int index)
    {
        if (index >= 0 && index < (int)dots.size()) transitionMenu((size_t)index);
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        const int labelWidth = 48;
        label.setBounds(bounds.removeFromLeft(labelWidth).withHeight(commanded ? 18 : 26));
        const auto sliderArea = bounds.removeFromLeft(getWidth() < 640 ? 112 : getWidth() < 1000 ? 140 : 180);
        slider.setBounds(sliderArea.withHeight(commanded ? 18 : 24));
        marks.setBounds(sliderArea.withTrimmedTop(22).withHeight(juce::jmax(10, sliderArea.getHeight() - 22)));
        // Under the label and the slider, in small text.
        commandedNote.setBounds(0, 17, labelWidth + sliderArea.getWidth(), juce::jmax(0, getHeight() - 17));
        bounds.removeFromLeft(16);
        viewport.setBounds(bounds);
        // The + button follows the rightmost snapshot and scrolls with it.
        constexpr int addWidth = 30, addGap = 8, nodeWidth = 26, chipHeight = 32;
        int x = 0;
        const int slotWidth = juce::jlimit(104, 184,
            (viewport.getWidth() - addWidth - addGap - juce::jmax(0, (int)buttons.size() - 1) * nodeWidth)
                / juce::jmax(1, (int)buttons.size()));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i]->setBounds(x, 0, slotWidth, chipHeight);
            x += slotWidth;
            if (i < dots.size()) { dots[i]->setBounds(x, 0, nodeWidth, chipHeight); x += nodeWidth; }
        }
        add.setBounds(x + addGap, 1, addWidth, chipHeight - 2);
        x += addGap + addWidth;
        strip.setSize(juce::jmax(viewport.getWidth(), x), chipHeight + 2);
    }

private:
    // Left click enters the slot; Cmd- or Shift-click selects it (with
    // others); right click (or Ctrl-click) opens its menu.
    class SlotButton final : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;
        std::function<void(juce::ModifierKeys)> onClicked;
        bool entered = false, temporary = false, selected = false;
        void clicked(const juce::ModifierKeys& modifiers) override { if (onClicked) onClicked(modifiers); }
        int slotIndex = 0;
        juce::String number, name;

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), over, down);
            auto bounds = getLocalBounds().toFloat().reduced(1.0f);
            const float radius = juce::jmin(7.0f, bounds.getHeight() * 0.26f);
            if (selected)
            {
                // Part of a multiple selection.
                g.setColour(LyricTheme::info.withAlpha(0.14f));
                g.fillRoundedRectangle(bounds, radius);
                g.setColour(LyricTheme::info);
                g.drawRoundedRectangle(bounds, radius, 1.5f);
            }
            // The snapshot's colour, as on the timeline's Blend lane.
            g.setColour(LyricTheme::snapshotColour(slotIndex));
            g.fillRoundedRectangle(7.0f, (float)getHeight() * 0.5f - 6.0f, 3.0f, 12.0f, 1.5f);
            // Its number, then its name.
            auto text = getLocalBounds().reduced(16, 0);
            g.setFont(LyricTheme::Type::caption());
            g.setColour(entered ? LyricTheme::accent : LyricTheme::subtle);
            const int numberWidth = juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), number) + 7;
            g.drawText(number, text.removeFromLeft(numberWidth), juce::Justification::centredLeft, false);
            g.setFont(LyricTheme::Type::button().withHeight(12.0f));
            g.setColour(LyricTheme::text);
            g.drawFittedText(name, text, juce::Justification::centredLeft, 1, 0.9f);
            if (!entered) return;
            // A snapshot other than home is only a temporary edit: it blinks.
            const bool lit = !temporary || juce::Time::getMillisecondCounter() % 900 < 520;
            g.setColour(LyricTheme::accent.withAlpha(lit ? 1.0f : 0.25f));
            g.drawRoundedRectangle(bounds, radius, 1.5f);
            g.fillRoundedRectangle(juce::Rectangle<float>(18.0f, 2.0f).withCentre({ bounds.getCentreX(), bounds.getBottom() - 2.5f }), 1.0f);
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
                const float size = over ? 8.0f : 5.0f;
                const auto circle = juce::Rectangle<float>(size, size).withCentre({ xFor(i), y });
                g.setColour(over ? LyricTheme::accent : LyricTheme::snapshotColour(i).withAlpha(0.85f));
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
            g.setColour(over ? LyricTheme::elevated : LyricTheme::panel);
            g.fillEllipse(circle);
            g.setColour(over ? LyricTheme::borderStrong : LyricTheme::border);
            g.drawEllipse(circle.reduced(0.5f), 1.0f);
            g.setColour(over ? LyricTheme::text : mode == PresetTransition::blend ? LyricTheme::subtle : LyricTheme::muted);
            if (mode == PresetTransition::blend) g.fillEllipse(centre.x - 2, centre.y - 2, 4, 4);
            else
            {
                g.setFont(LyricTheme::ui(11.0f, true));
                g.drawText(mode == PresetTransition::swipe ? ">" : mode == PresetTransition::tear ? "=" : "~",
                           circle, juce::Justification::centred);
            }
        }
        PresetTransition mode;
    };

    void timerCallback() override { sync(); }

    static inline const juce::String commandedText { "Blend Automation Active" };

    // Greyed out and following the lane while the lane commands Blend.
    void updateCommanded()
    {
        const bool now = AppMode::isStandalone() && !processor.getLyricManager().getBlendLane().empty();
        if (now != commanded)
        {
            commanded = now;
            slider.setEnabled(!now);
            marks.setVisible(!now);
            commandedNote.setVisible(now);
            slider.setTooltip(now ? commandedText + ". Clear the lane (right-click it) to move Blend by hand again." : normalTooltip);
            if (!now) slider.setValue(processor.getAPVTS().getRawParameterValue("preset_blend")->load(), juce::dontSendNotification);
            resized();
        }
        // The slider shows where the lane puts Blend at the playhead.
        if (commanded) slider.setValue(processor.getEffectiveBlend(), juce::dontSendNotification);
    }

    void sync()
    {
        updateCommanded();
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
            if (lastBank == nullptr || lastBank->slots.size() != bank->slots.size()) clearSelection();
            lastBank = bank;
            buttons.clear(); dots.clear();
            for (size_t i = 0; i < bank->slots.size(); ++i)
            {
                auto button = std::make_unique<SlotButton>(juce::String((int)i + 1) + "  " + bank->slots[i].name);
                button->number = juce::String((int)i + 1);
                button->name = bank->slots[i].name;
                button->slotIndex = (int)i;
                const bool entered = (int)i == bank->activeSlot;
                button->entered = entered;
                button->temporary = false; // Updated every tick in sync().
                button->setTitle("Snapshot " + juce::String((int)i + 1) + (entered ? " (editing)" : ""));
                button->setTooltip("Snapshot " + juce::String((int)i + 1) + ": " + bank->slots[i].name
                    + (entered ? ". Editing: Design changes this snapshot's look. Unless it is nearest Blend, the edit is temporary: moving Blend enters the nearest snapshot."
                                 : ". Click to edit this snapshot; the one you leave keeps its settings.")
                    + " Right-click to duplicate, vary, choose a look, or remove it. Cmd- or Shift-click to select several"
                      " and change them together.");
                button->selected = selection.count((int)i) > 0;
                button->onClicked = [this, i](juce::ModifierKeys modifiers) { snapshotClicked((int)i, modifiers); };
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
        const float position = processor.getEffectiveBlend() * (float)(buttons.size() - 1);
        const int home = processor.getHomeSnapshot();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const float weight = juce::jmax(0.0f, 1.0f - std::abs(position - (float)i));
            // Nearer Blend, a lighter chip (the accent is for the one being edited).
            buttons[i]->setColour(juce::TextButton::buttonColourId,
                                  LyricTheme::raised.interpolatedWith(LyricTheme::borderStrong, weight * 0.55f));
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
            label.setFont(LyricTheme::ui(12.0f));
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

    // --- Multiple selection -----------------------------------------------------------

    std::set<int> selection;
    int selectionAnchor = -1;

    void clearSelection()
    {
        selection.clear();
        selectionAnchor = -1;
        for (auto& button : buttons)
            if (button->selected) { button->selected = false; button->repaint(); }
    }

    // Cmd-click adds or removes one snapshot; Shift-click selects every
    // snapshot from the last one picked. The snapshot being edited starts
    // the selection.
    void select(int index, bool range)
    {
        if (selection.empty())
        {
            selectionAnchor = processor.getBlendBank()->activeSlot;
            selection.insert(selectionAnchor);
        }
        if (range)
        {
            const int anchor = selectionAnchor >= 0 ? selectionAnchor : index;
            for (int i = juce::jmin(anchor, index); i <= juce::jmax(anchor, index); ++i) selection.insert(i);
        }
        else
        {
            if (selection.count(index) > 0 && selection.size() > 1) selection.erase(index);
            else selection.insert(index);
            selectionAnchor = index;
        }
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const bool selected = selection.count((int)i) > 0;
            if (buttons[i]->selected != selected) { buttons[i]->selected = selected; buttons[i]->repaint(); }
        }
        if (onNotice && selection.size() > 1)
            onNotice(juce::String((int)selection.size()) + " snapshots selected: right-click one of them to change them together");
    }

    void selectionMenu(size_t clicked)
    {
        const auto bank = processor.getBlendBank();
        const auto available = std::make_shared<const std::vector<VisualPreset>>(presets.getPresets());
        const std::vector<int> chosen(selection.begin(), selection.end());
        const int count = (int)chosen.size();
        juce::PopupMenu menu, factory, user;
        menu.setLookAndFeel(&getLookAndFeel());
        for (size_t i = 0; i < available->size(); ++i)
            ((*available)[i].isFactory ? factory : user).addItem(100 + (int)i, (*available)[i].name);
        menu.addSectionHeader(juce::String(count) + " snapshots");
        menu.addItem(4, "Vary each a little");
        menu.addSeparator();
        menu.addSubMenu("Conform to a factory look", factory);
        menu.addSubMenu("Conform to one of your looks", user, user.getNumItems() > 0);
        menu.addSeparator();
        menu.addItem(2, "Remove " + juce::String(count) + " snapshots...", count < (int)bank->slots.size());
        menu.addItem(5, "Clear selection");
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttons[clicked].get()),
            [safe, chosen, available](int choice)
            {
                if (safe == nullptr || choice == 0) return;
                if (choice == 5) { safe->clearSelection(); return; }
                if (choice == 2) { safe->confirmRemoveSelection(chosen); return; }
                auto& processor = safe->processor;
                auto edited = *processor.getBlendBank();
                const VisualPreset* preset = choice >= 100 && (size_t)(choice - 100) < available->size()
                                               ? &(*available)[(size_t)(choice - 100)] : nullptr;
                if (choice != 4 && preset == nullptr) return;
                bool enteredChanged = false;
                for (const int index : chosen)
                {
                    if (index < 0 || index >= (int)edited.slots.size()) continue;
                    auto& slot = edited.slots[(size_t)index];
                    const bool entered = index == edited.activeSlot;
                    auto look = entered ? processor.getRawLook() : slot.look;
                    look.customFont.reset();
                    if (preset != nullptr)
                    {
                        slot.name = preset->name;
                        slot.look = PresetBlend::fromPreset(*preset, look.fontChoice);
                        PresetBlend::keepTransparency(slot.look, look);
                    }
                    else slot.look = varied(look);
                    enteredChanged = enteredChanged || entered;
                }
                const auto look = edited.slots[(size_t)edited.activeSlot].look;
                processor.setBlendBank(std::move(edited));
                if (enteredChanged) processor.loadLayer(look); // Silent, like entering.
                if (safe->onNotice)
                    safe->onNotice(preset != nullptr ? juce::String((int)chosen.size()) + " snapshots now use " + preset->name
                                                     : "Varied " + juce::String((int)chosen.size()) + " snapshots a little");
            });
    }

    void confirmRemoveSelection(std::vector<int> chosen)
    {
        const auto bank = processor.getBlendBank();
        juce::StringArray names;
        for (const int index : chosen)
            if (index >= 0 && index < (int)bank->slots.size()) names.add(bank->slots[(size_t)index].name);
        const juce::Component::SafePointer<PresetBlendBar> safe(this);
        juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon,
            "Remove " + juce::String(names.size()) + " snapshots?",
            "Remove " + names.joinIntoString(", ") + "? Blend automation will move to the remaining snapshots' new positions.",
            this,
            juce::ModalCallbackFunction::create([safe, chosen, names](int result)
            {
                if (result != 1 || safe == nullptr) return;
                // Only if the snapshots are still the ones confirmed.
                const auto current = safe->processor.getBlendBank();
                for (int k = 0; k < (int)chosen.size(); ++k)
                    if (chosen[(size_t)k] >= (int)current->slots.size()
                        || current->slots[(size_t)chosen[(size_t)k]].name != names[k])
                        return;
                safe->clearSelection();
                safe->processor.removeSnapshots(chosen);
            }));
    }

    void slotMenu(size_t index)
    {
        const auto bank = processor.getBlendBank();
        const auto available = std::make_shared<const std::vector<VisualPreset>>(presets.getPresets());
        juce::PopupMenu menu, factory, user;
        menu.setLookAndFeel(&getLookAndFeel());
        for (size_t i = 0; i < available->size(); ++i)
            ((*available)[i].isFactory ? factory : user).addItem(100 + (int)i, (*available)[i].name);
        menu.addSectionHeader("Snapshot " + juce::String((int)index + 1));
        menu.addItem(3, "Duplicate", bank->slots.size() < PresetBlendBank::maximumSlots);
        menu.addItem(4, "Vary a little");
        menu.addSeparator();
        menu.addSubMenu("Factory looks", factory);
        menu.addSubMenu("Your looks", user, user.getNumItems() > 0);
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
                // The entered snapshot's live look is in the look layer.
                const auto lookOf = [&](size_t slot)
                {
                    auto look = (int)slot == edited.activeSlot ? processor.getRawLook() : edited.slots[slot].look;
                    look.customFont.reset();
                    return look;
                };
                auto& slot = edited.slots[index];
                const bool entered = (int)index == edited.activeSlot;
                if (choice == 3)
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
                else if (choice >= 100 && (size_t)(choice - 100) < available->size())
                {
                    const auto& preset = (*available)[(size_t)(choice - 100)];
                    const auto current = lookOf(index);
                    slot.name = preset.name;
                    slot.look = PresetBlend::fromPreset(preset, current.fontChoice);
                    PresetBlend::keepTransparency(slot.look, current);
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
    juce::Label label, commandedNote;
    juce::Slider slider;
    juce::String normalTooltip;
    bool commanded = false;
    SnapshotMarks marks;
    juce::Component strip;
    juce::Viewport viewport;
    juce::TextButton add { "+" };
    std::vector<std::unique_ptr<SlotButton>> buttons;
    std::vector<std::unique_ptr<TransitionDot>> dots;
    std::shared_ptr<const PresetBlendBank> lastBank;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};
