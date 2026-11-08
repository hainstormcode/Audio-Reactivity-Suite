#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookParams.h"

// The font browser, over the window: every typeface a look can use (the
// system's, the fonts bundled with the products, the project's custom font),
// laid out as the Looks library is, with a still of the words in the selected
// font. The still wears the look the font is for, unless that look hides the
// words (it fails `legible`): then it wears Tuff. It is the only way to pick
// a font (the inspector's Typeface row opens it). The same file serves Lyric
// Video Maker and Timing Lab (a copy in TimingLab/Source).
class FontBrowser final : public juce::Component, public juce::ListBoxModel
{
public:
    struct Setup
    {
        int current = 0;              // The font in use (a font_choice, FontLibrary.h).
        LookParams look;              // The look the font is for (with the project's custom font).
        LookParams fallback;          // Tuff, for a look that hides the words.
        juce::String customFontName;  // The custom font's file name (empty: none loaded).
        juce::String subtitle;        // Under the title: what the font is for.
        // A still of `look`: with the words, or the same frame without them.
        std::function<juce::Image(const LookParams& look, bool withWords)> renderStill;
        std::function<void(int choice)> onChoose;
        // Loads a font file as the project's custom font, and uses it.
        std::function<void(const juce::File& file)> onChooseFile;
    };

    explicit FontBrowser(Setup setup);
    ~FontBrowser() override;

    // The window takes it away (after the callback that closed it).
    std::function<void()> onClose;
    void focusInitialControl();

    // The words show in a still: enough of the frame differs, clearly, from
    // the same frame without them.
    static bool legible(const juce::Image& withWords, const juce::Image& withoutWords);
    // `look` wearing a font, with Font spam off (the still shows that font).
    static LookParams withFont(LookParams look, int choice);

    int selectedChoice() const;      // -1: none.
    void selectChoice(int choice);
    bool showsFallback() const { return stillInFallback; }
    const juce::Image& getStill() const { return still; }
    void chooseSelected();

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
        int choice = -1; // -1: a heading.
    };
    Setup setup;
    bool closing = false;
    juce::Array<Item> items;
    juce::ListBox list;
    juce::TextButton useButton { "Use font" }, closeButton { "Close" }, fileButton { "Choose font file..." };
    juce::Label nameLabel, sourceLabel, detailLabel;
    juce::Image still, blank;
    bool stillInFallback = false;
    juce::Rectangle<int> stillArea;
    std::shared_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> panelArea() const;
    int listWidth() const;
    juce::Rectangle<int> detailArea() const;
    void buildList();
    void renderStill(int choice);
    void chooseFile();
    void close();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FontBrowser)
};
