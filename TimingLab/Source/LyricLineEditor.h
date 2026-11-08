#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "LyricTextEditor.h"

class LyricLineEditorComponent : public juce::Component
{
public:
    LyricLineEditorComponent();
    ~LyricLineEditorComponent() override;

    void setLyricManager(LyricManager* mgr);
    void rebuild();
    // The script's tool row: a component of the editor's on its left (Start
    // timing) beside the script's own Split words, and a hint line under
    // them (the timing state). Both become children of the script.
    void setToolRow(juce::Component* lead, juce::Component* hint);
    static constexpr int toolRowHeight = 36, hintHeight = 22;
    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    // The row being edited or shown (the add row: the line count). With
    // Command (Ctrl on Windows) or Shift clicks, more lines are selected
    // with it: getSelectedRows, in order (none while the add row is).
    int getSelectedRow() const { return selectedRow; }
    int getNumEventRows() const { return (int)rows.size(); }
    // A plain selection: this line alone.
    void selectRow(int row, bool focusEditor = true);
    const std::vector<int>& getSelectedRows() const { return selectedRows; }
    bool isRowSelected(int row) const;
    // A click on a line (its number or its text): alone; with Command, added
    // or taken out; with Shift, every line from the one clicked last to it.
    void clickRow(int row, const juce::ModifierKeys& mods);
    void selectAllRows();
    // Split words (the button) and Split line > In two, evenly, on the
    // selected lines only; one undo takes back the whole split.
    bool splitSelectedWords();
    bool splitSelectedInTwo();
    // Save any last queued row edit and append a pending new line, without
    // changing keyboard focus or invalidating another row's click target.
    void commitPendingText();

    std::function<void()> onLyricsChanged;
    std::function<void()> onDownArrowPressed;
    // Emitted when a lyric row is selected from this editor. This gives the
    // timeline a safe way to mirror selections without coupling the widgets.
    std::function<void(int)> onSelectionChanged;
    // Short confirmations ("Sections suggested from repeats").
    std::function<void(const juce::String&)> onNotice;

    // The line menu (right-click a line or its number): sections, word
    // marks, split. IDs stay clear of the text editor's own items.
    void addLineMenuItems(juce::PopupMenu& menu, int row);
    void performLineMenuAction(int row, int id);
    void showLineMenu(int row);
    // Sections: `name` from this line until the section changes.
    void setSectionFrom(int row, const juce::String& name);
    bool suggestSectionsFromRepeats();
    void splitRow(int row, int wordsInFirst);

private:
    class MinimalButton : public juce::Button
    {
    public:
        enum class Kind { index, add, remove };

        explicit MinimalButton(Kind buttonKind);
        void paintButton(juce::Graphics&, bool isMouseOverButton,
                         bool isButtonDown) override;
        void setSelected(bool shouldBeSelected);
        // A click, and a right-click. (Not juce::Button::onClick: the
        // button calls that after clicked() as well, so a click would act
        // twice: the remove button removed the line after too.)
        std::function<void()> onPress, onMenu;
        // A click with its modifier keys (used instead of onPress when set).
        std::function<void(const juce::ModifierKeys&)> onClick;
        void clicked(const juce::ModifierKeys& modifiers) override
        {
            if (modifiers.isPopupMenu()) { if (onMenu) onMenu(); }
            else if (onClick) onClick(modifiers);
            else if (onPress) onPress();
        }

    private:
        Kind kind;
        bool selected = false;
    };

    class NavTextEditor : public LyricTextEditor
    {
    public:
        LyricLineEditorComponent* owner = nullptr;
        int rowIndex = -1;
        bool isAddRow = false;
        bool keyPressed(const juce::KeyPress& key) override;
        void focusGained(juce::Component::FocusChangeType cause) override;
        void focusLost(juce::Component::FocusChangeType cause) override;
        // Command- and Shift-clicks select lines instead of placing the caret.
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseDoubleClick(const juce::MouseEvent& e) override;
        bool selectingLines = false;
        void addPopupMenuItems(juce::PopupMenu& menu, const juce::MouseEvent* event) override;
        void performPopupMenuAction(int menuItemID) override;
    };

    class ListContentComponent : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit ListContentComponent(LyricLineEditorComponent& editor) : owner(editor) {}
        void paint(juce::Graphics&) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseMove(const juce::MouseEvent& e) override;

    private:
        LyricLineEditorComponent& owner;
    };

    struct RowWidgets
    {
        std::unique_ptr<MinimalButton> numberBtn;
        std::unique_ptr<NavTextEditor> textEditor;
        std::unique_ptr<MinimalButton> deleteBtn;
        int eventIndex = -1;
    };

    void rebuildRows();
    void appendRowWidgets(int eventIndex);
    void layoutRows();
    void handleTextChange(int eventIndex);
    void handleDelete(int eventIndex);
    void handleAddRowReturn();
    void handleAddRowTextChange();
    void addLinesFromText(const juce::String& text, bool continueEditing = true);
    void handlePaste(int afterIndex, const juce::String& multilineText);
    void focusAddRow();
    void setAddRowSelected();
    void updateRowHighlights();
    void setSelectedRowForEditor(int index);
    void scrollRowIntoView(int row);
    void updateSplitTooltip();
    void paintListContent(juce::Graphics&);
    void updateAccessibilityForRow(int index);
    int getFirstRowY() const;
    int getRowY(int index) const;
    void computeRowTops();
    bool startsSection(int index) const;
    juce::Rectangle<int> statusIconBounds(int index) const;
    std::vector<int> rowTops; // Row y positions (section headings add space).
    static juce::String formatTimestamp(double seconds);

    juce::Viewport viewport;
    juce::TextButton splitWordsButton { "Split words" };
    juce::Component::SafePointer<juce::Component> toolLead, toolHint;
    ListContentComponent listContent;

    std::vector<RowWidgets> rows;
    RowWidgets addRowWidgets;

    LyricManager* lyricManager = nullptr;
    int selectedRow = 0;
    std::vector<int> selectedRows { 0 }; // In order; selectedRow among them.
    int anchorRow = 0;                    // Where a Shift-click's range starts.
    bool keepingSelection = false;
    // Set while a split runs after its question (SplitScope.h) was answered.
    bool scopeChosen = false;
    bool lastScopedSplit = false; // What the split after the question did (when it was answered at once).
    // One line selected of several: asks just it or all (SplitScope.h), then runs `split` again.
    bool askSplitScope(const juce::String& action, bool (LyricLineEditorComponent::*split)());
    bool rebuilding = false;

    static constexpr int rowHeight = 38;
    static constexpr int rowGap = 5;
    static constexpr int labelWidth = 32;
    static constexpr int statusWidth = 14;
    static constexpr int deleteBtnWidth = 28;
    static constexpr int emptyStateHeight = 78;
    static constexpr int pad = 6;
    static constexpr int sectionHeadHeight = 18;
    static constexpr int statusIconWidth = 18;
    static constexpr int menuBase = 20000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricLineEditorComponent)
};
