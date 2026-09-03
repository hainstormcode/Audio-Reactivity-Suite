#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"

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

    std::function<void()> onLyricsChanged;
    std::function<void()> onDownArrowPressed;

private:
    class NavTextEditor : public juce::TextEditor
    {
    public:
        LyricLineEditorComponent* owner = nullptr;
        int rowIndex = -1;
        bool isAddRow = false;
        bool keyPressed(const juce::KeyPress& key) override;
        void focusGained(juce::Component::FocusChangeType cause) override;
    };

    struct RowWidgets
    {
        std::unique_ptr<juce::TextButton> numberBtn;
        std::unique_ptr<NavTextEditor> textEditor;
        std::unique_ptr<juce::TextButton> deleteBtn;
        int eventIndex = -1;
    };

    void rebuildRows();
    void layoutRows();
    void handleTextChange(int eventIndex);
    void handleDelete(int eventIndex);
    void handleAddRowReturn();
    void handlePaste(int afterIndex, const juce::String& multilineText);
    void focusAddRow();
    void updateRowHighlights();
    void setSelectedRowForEditor(int index);

    juce::Viewport viewport;
    juce::Component listContent;

    std::vector<RowWidgets> rows;
    RowWidgets addRowWidgets;

    LyricManager* lyricManager = nullptr;
    int selectedRow = 0;
    bool rebuilding = false;

    static constexpr int rowHeight = 30;
    static constexpr int rowGap = 4;
    static constexpr int labelWidth = 34;
    static constexpr int deleteBtnWidth = 28;
    static constexpr int pad = 5;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricLineEditorComponent)
};
