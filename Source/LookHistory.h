#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookControls.h"
#include "LyricLookAndFeel.h"
#include <vector>

// Named steps of look editing ("Glow 40% -> 70%", "Applied look Tuff"),
// recorded from the look being edited once a change settles. Jumping to a
// step sets the look back to it (as one host edit); a new change after a
// jump drops the steps that followed, like undo.
class LookHistory
{
public:
    struct Entry
    {
        juce::String label;
        std::vector<float> values; // One per lookControls entry.
        int slot = 0;              // Snapshot being edited.
    };

    static std::vector<float> valuesOf(const LookParams& look)
    {
        std::vector<float> values;
        values.reserve(lookControls.size());
        for (const auto& control : lookControls) values.push_back(control.get(look));
        return values;
    }

    static void applyValues(LookParams& look, const std::vector<float>& values)
    {
        for (size_t i = 0; i < lookControls.size() && i < values.size(); ++i)
            lookControls[i].ref(look) = values[i];
    }

    // Called on every editor tick. `recording` is false during playback, so
    // automation does not fill the history.
    void observe(const LookParams& look, int slot, double nowMs, bool recording)
    {
        auto values = valuesOf(look);
        if (entries.empty())
        {
            entries.push_back({ "Opened the look", values, slot });
            position = 0;
            baseline = observed = values;
            baselineSlot = slot;
            return;
        }
        if (slot != baselineSlot || !recording)
        {
            // Entering another snapshot, or automation: not an edit.
            baseline = observed = values;
            baselineSlot = slot;
            nextLabel.clear();
            return;
        }
        if (values != observed)
        {
            observed = values;
            lastChangeMs = nowMs;
            return;
        }
        if (values == baseline || nowMs - lastChangeMs < settleMs) return;
        commit(values, slot);
    }

    // Names the next recorded step (for actions that change many controls).
    void setNextLabel(juce::String label) { nextLabel = std::move(label); }

    // After jumping, the look is already the entry: no new step.
    void markJumped(int index)
    {
        position = juce::jlimit(0, (int)entries.size() - 1, index);
        baseline = observed = entries[(size_t)position].values;
        baselineSlot = entries[(size_t)position].slot;
        nextLabel.clear();
    }

    const std::vector<Entry>& getEntries() const { return entries; }
    int getPosition() const { return position; }
    bool canUndo() const { return position > 0; }
    bool canRedo() const { return position + 1 < (int)entries.size(); }

    static juce::String describe(const std::vector<float>& before, const std::vector<float>& after)
    {
        juce::StringArray changed;
        int single = -1;
        for (size_t i = 0; i < lookControls.size() && i < before.size() && i < after.size(); ++i)
            if (std::abs(before[i] - after[i]) > 1.0e-5f && !lookControls[i].hidden)
            {
                changed.add(lookControls[i].name);
                single = changed.size() == 1 ? (int)i : -1;
            }
        for (size_t i = 0; i < lookControls.size() && i < before.size() && i < after.size(); ++i)
            if (lookControls[i].hidden && std::abs(before[i] - after[i]) > 1.0e-5f)
            {
                // Bypass switches read as the page they mute.
                const auto& page = pageInfo(lookControls[i].page);
                changed.add(juce::String(page.name) + (after[i] >= 0.5f ? " bypassed" : " back on"));
                single = -1;
            }
        if (changed.isEmpty()) return "No change";
        if (changed.size() == 1 && single >= 0)
        {
            const auto& control = lookControls[(size_t)single];
            return juce::String(control.name) + "  " + formatControlValue(control, before[(size_t)single])
                   + juce::String::fromUTF8("  \xe2\x86\x92  ") + formatControlValue(control, after[(size_t)single]);
        }
        if (changed.size() == 1) return changed[0];
        if (changed.size() <= 3) return changed.joinIntoString(", ");
        return juce::String(changed.size()) + " controls (" + changed[0] + ", " + changed[1] + "...)";
    }

private:
    static constexpr double settleMs = 650.0;
    static constexpr size_t maximumEntries = 200;
    std::vector<Entry> entries;
    int position = -1;
    std::vector<float> baseline, observed;
    int baselineSlot = 0;
    double lastChangeMs = 0.0;
    juce::String nextLabel;

    void commit(const std::vector<float>& values, int slot)
    {
        const auto label = nextLabel.isNotEmpty() ? nextLabel : describe(baseline, values);
        nextLabel.clear();
        entries.resize((size_t)position + 1); // A new edit after a jump drops the redo steps.
        entries.push_back({ label, values, slot });
        if (entries.size() > maximumEntries) entries.erase(entries.begin());
        position = (int)entries.size() - 1;
        baseline = values;
    }
};

// The history list shown from the toolbar: newest first, click to jump.
class LookHistoryPanel final : public juce::Component, private juce::ListBoxModel
{
public:
    LookHistoryPanel(const LookHistory& model, std::function<void(int)> jump)
        : history(model), onJump(std::move(jump))
    {
        setTitle("Look history");
        for (auto* button : { &undoButton, &redoButton })
        {
            button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
            button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
            addAndMakeVisible(button);
        }
        undoButton.setTooltip("Back one step of look editing");
        redoButton.setTooltip("Forward one step");
        undoButton.onClick = [this] { if (history.canUndo()) jumpTo(history.getPosition() - 1); };
        redoButton.onClick = [this] { if (history.canRedo()) jumpTo(history.getPosition() + 1); };
        list.setModel(this);
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setOutlineThickness(0);
        addAndMakeVisible(list);
        refresh();
        setSize(360, 380);
    }

    void refresh()
    {
        undoButton.setEnabled(history.canUndo());
        redoButton.setEnabled(history.canRedo());
        list.updateContent();
        list.repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(28);
        undoButton.setBounds(top.removeFromLeft(80));
        top.removeFromLeft(6);
        redoButton.setBounds(top.removeFromLeft(80));
        area.removeFromTop(8);
        list.setBounds(area);
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText("Click a step to go back to it", getLocalBounds().reduced(10).removeFromTop(28).withTrimmedLeft(176),
                   juce::Justification::centredRight, true);
    }

private:
    const LookHistory& history;
    std::function<void(int)> onJump;
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::ListBox list;

    int entryForRow(int row) const { return (int)history.getEntries().size() - 1 - row; }

    void jumpTo(int index)
    {
        if (onJump) onJump(index);
        refresh();
    }

    int getNumRows() override { return (int)history.getEntries().size(); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        const int index = entryForRow(row);
        if (index < 0) return;
        const auto& entry = history.getEntries()[(size_t)index];
        const bool current = index == history.getPosition();
        const bool undone = index > history.getPosition();
        auto bounds = juce::Rectangle<int>(width, height).reduced(2, 1);
        if (current || selected)
        {
            g.setColour(LyricTheme::accent.withAlpha(current ? 0.2f : 0.1f));
            g.fillRoundedRectangle(bounds.toFloat(), 5.0f);
        }
        g.setColour(undone ? LyricTheme::subtle : current ? LyricTheme::text : LyricTheme::muted);
        g.setFont(juce::FontOptions(11.5f, current ? juce::Font::bold : juce::Font::plain));
        g.drawText(entry.label, bounds.reduced(8, 0).withTrimmedRight(34), juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::subtle);
        g.setFont(juce::FontOptions(10.0f));
        g.drawText("S" + juce::String(entry.slot + 1), bounds.reduced(8, 0), juce::Justification::centredRight, false);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override
    {
        const int index = entryForRow(row);
        if (index >= 0) jumpTo(index);
    }
};
