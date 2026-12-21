#pragma once

#include "TimingWindow.h"
#include "PresetManager.h"
#include "LyricTextEditor.h"

// The Looks library, over the window: every look (Hainstorm's and yours,
// shared with Lyric Video Maker; for a visualizer clip, Audio Playground's
// and yours there) with a still of the selected clip wearing it. Apply puts a look's clip settings on the selected clips (each clip
// keeps its own look; the project's design stays the project's). In save
// mode it names the selected clip's look, with the project's design, and
// keeps it in the library.
class LooksLibrary final : public juce::Component, public juce::ListBoxModel
{
public:
    LooksLibrary(TimingContext& context, PresetManager& presets, bool saveMode);
    ~LooksLibrary() override;

    // The window takes it away (after the callback that closed it).
    std::function<void()> onClose;
    void focusInitialControl();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentSizeChanged() override;

    int getNumRows() override { return items.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged(int lastRow) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void returnKeyPressed(int lastRow) override;

private:
    struct Item
    {
        juce::String text;
        bool isHeader = false;
    };
    TimingContext& context;
    PresetManager& presets;
    const bool saveMode;
    bool closing = false, confirming = false;
    juce::Array<Item> items;
    juce::ListBox list;
    LyricTextEditor nameEditor;
    juce::TextButton applyButton { "Apply look" }, closeButton { "Close" }, saveButton { "Save look" }, cancelButton { "Cancel" };
    juce::TextButton deleteButton { "Delete" }, showButton;
    juce::Label nameLabel, sourceLabel, detailLabel, placeholder;
    juce::Image still;
    juce::Rectangle<int> stillArea;

    juce::Rectangle<int> panelArea() const;
    int listWidth() const;
    juce::Rectangle<int> detailArea() const;
    void buildList();
    juce::String selectedName() const;
    void showDetails(bool shown);
    void renderStill(const VisualPreset* preset);
    void applySelected();
    void confirmDelete();
    void save(bool confirmed);
    void close();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LooksLibrary)
};
