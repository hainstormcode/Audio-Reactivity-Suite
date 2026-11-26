#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookParams.h"
#include <cstdint>

// The font browser, over the window: every typeface a look can use (the
// system's, the fonts bundled with the products, the project's custom font),
// laid out as the Looks library is, with a still of the words in the selected
// font. The still wears the look the font is for, unless that look hides the
// words (it fails `legible`): then it wears Tuff. It is the only way to pick
// a font (the inspector's Typeface row opens it). Opened from the Font spam
// effect instead (Setup::spamList), it is that effect's list: each font's
// checkbox puts it in the cycle or leaves it out (a heading's box: its whole
// section; Space, Return or a double-click: the selected font's), and no
// font is picked; Done closes it. A checkbox clicked ticks its font without
// selecting it (the still stays the font clicked by its name). The arrow
// keys go from font to font, over the headings.
// One file serves all three products (Core/).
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
        // Font spam's list (opened from the Font spam effect): the checkboxes
        // show, and the browser ticks fonts instead of picking one.
        bool spamList = false;
        // The fonts Font spam leaves out (FontLibrary::SpamMask), and where
        // a ticked or unticked box sends the new list.
        std::uint64_t spamLeftOut = 0;
        std::function<void(std::uint64_t leftOut)> onSpamFontsChanged;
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
    // How many stills have been drawn (the checks: a checkbox draws none).
    int getStillsDrawn() const { return stillsDrawn; }
    void chooseSelected();
    // Font spam's list, as the checkboxes show it.
    std::uint64_t getSpamLeftOut() const { return setup.spamLeftOut; }
    bool inSpam(int choice) const;
    void setInSpam(int choice, bool included);
    // A heading's box: every font of its section in, or every one out.
    void toggleSection(int headingRow);
    int rowOf(int choice) const;
    bool isHeading(int row) const { return row >= 0 && row < items.size() && items.getReference(row).choice < 0; }
    juce::ListBox& getList() { return list; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentSizeChanged() override;

    int getNumRows() override { return items.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged(int lastRow) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    // Font spam's list: rows of its own (a checkbox click is not a selection).
    juce::Component* refreshComponentForRow(int row, bool selected, juce::Component* existing) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void returnKeyPressed(int lastRow) override;

private:
    class SpamRow;
    // A click at `position` in a row: on its checkbox (with room around it, as it is small).
    bool onCheckbox(juce::Point<int> position) const;
    void showSpamLine(int choice);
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
    int stillsDrawn = 0;
    int lastFontRow = -1; // The font row selected last (a heading is stepped over from it).
    juce::Rectangle<int> stillArea;
    std::shared_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> panelArea() const;
    int listWidth() const;
    juce::Rectangle<int> detailArea() const;
    void buildList();
    void renderStill(int choice);
    void chooseFile();
    // The checkbox's place in a row of the list.
    static juce::Rectangle<int> checkArea(int width, int height) { return { width - 34, (height - 16) / 2, 16, 16 }; }
    std::vector<int> sectionChoices(int headingRow) const;
    void sendSpam(std::uint64_t leftOut);
    void close();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FontBrowser)
};
