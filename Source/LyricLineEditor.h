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
    void paint(juce::Graphics& g) override;
    void resized() override;

    int getSelectedRow() const { return selectedRow; }
    int getNumEventRows() const { return (int)rows.size(); }
    void selectRow(int row, bool focusEditor = true);
    // Save any last queued row edit and append a pending new line, without
    // changing keyboard focus or invalidating another row's click target.
    void commitPendingText();

    std::function<void()> onLyricsChanged;
    std::function<void()> onDownArrowPressed;
    // Emitted when a lyric row is selected from this editor. This gives the
    // timeline a safe way to mirror selections without coupling the widgets.
    std::function<void(int)> onSelectionChanged;

private:
    class MinimalButton : public juce::Button
    {
    public:
        enum class Kind { index, add, remove };

        explicit MinimalButton(Kind buttonKind);
        void paintButton(juce::Graphics&, bool isMouseOverButton,
                         bool isButtonDown) override;
        void setSelected(bool shouldBeSelected);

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
    };

    class ListContentComponent : public juce::Component
    {
    public:
        explicit ListContentComponent(LyricLineEditorComponent& editor) : owner(editor) {}
        void paint(juce::Graphics&) override;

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
    void paintListContent(juce::Graphics&);
    void updateAccessibilityForRow(int index);
    int getFirstRowY() const;
    int getRowY(int index) const;
    static juce::String formatTimestamp(double seconds);

    juce::Viewport viewport;
    juce::TextButton splitWordsButton { "Split words" };
    ListContentComponent listContent;

    std::vector<RowWidgets> rows;
    RowWidgets addRowWidgets;

    LyricManager* lyricManager = nullptr;
    int selectedRow = 0;
    bool rebuilding = false;

    static constexpr int rowHeight = 38;
    static constexpr int rowGap = 5;
    static constexpr int labelWidth = 32;
    static constexpr int statusWidth = 14;
    static constexpr int deleteBtnWidth = 28;
    static constexpr int emptyStateHeight = 78;
    static constexpr int pad = 6;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricLineEditorComponent)
};
