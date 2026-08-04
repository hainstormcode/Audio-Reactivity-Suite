#include "LyricLineEditor.h"

bool LyricLineEditorComponent::NavTextEditor::keyPressed(const juce::KeyPress& key)
{
    if (owner == nullptr)
        return juce::TextEditor::keyPressed(key);

    if (key == juce::KeyPress::downKey)
    {
        if (isAddRow)
            return true;
        owner->selectRow(rowIndex + 1);
        if (owner->onDownArrowPressed)
            owner->onDownArrowPressed();
        return true;
    }
    if (key == juce::KeyPress::upKey)
    {
        if (isAddRow)
        {
            if (!owner->rows.empty())
                owner->selectRow((int)owner->rows.size() - 1);
            return true;
        }
        owner->selectRow(rowIndex - 1);
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        if (isAddRow)
        {
            owner->handleAddRowReturn();
            return true;
        }
        owner->selectRow(rowIndex + 1);
        return true;
    }
    return juce::TextEditor::keyPressed(key);
}

void LyricLineEditorComponent::NavTextEditor::focusGained(juce::Component::FocusChangeType cause)
{
    juce::TextEditor::focusGained(cause);
    if (owner != nullptr && !isAddRow)
        owner->setSelectedRowForEditor(rowIndex);
}

LyricLineEditorComponent::LyricLineEditorComponent()
{
    addAndMakeVisible(viewport);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::all);
    viewport.setScrollBarThickness(6);
    viewport.setViewedComponent(&listContent, false);

    addRowWidgets.numberBtn = std::make_unique<juce::TextButton>();
    addRowWidgets.numberBtn->setButtonText("+");
    addRowWidgets.numberBtn->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff222222));
    addRowWidgets.numberBtn->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff666666));
    listContent.addAndMakeVisible(addRowWidgets.numberBtn.get());

    addRowWidgets.textEditor = std::make_unique<NavTextEditor>();
    addRowWidgets.textEditor->owner = this;
    addRowWidgets.textEditor->isAddRow = true;
    addRowWidgets.textEditor->setColour(juce::TextEditor::textColourId, juce::Colour(0xff777777));
    addRowWidgets.textEditor->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff222222));
    addRowWidgets.textEditor->setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff333333));
    addRowWidgets.textEditor->setFont(juce::FontOptions(12.0f));
    addRowWidgets.textEditor->setText("", false);
    listContent.addAndMakeVisible(addRowWidgets.textEditor.get());
}

LyricLineEditorComponent::~LyricLineEditorComponent()
{
    rows.clear();
}

void LyricLineEditorComponent::setLyricManager(LyricManager* mgr)
{
    lyricManager = mgr;
    rebuild();
}

void LyricLineEditorComponent::rebuild()
{
    rebuildRows();
}

void LyricLineEditorComponent::rebuildRows()
{
    rebuilding = true;

    juce::String addRowText = addRowWidgets.textEditor->getText();

    for (auto& row : rows)
    {
        if (row.numberBtn) listContent.removeChildComponent(row.numberBtn.get());
        if (row.textEditor) listContent.removeChildComponent(row.textEditor.get());
        if (row.deleteBtn) listContent.removeChildComponent(row.deleteBtn.get());
    }
    rows.clear();

    listContent.removeChildComponent(addRowWidgets.numberBtn.get());
    listContent.removeChildComponent(addRowWidgets.textEditor.get());

    if (!lyricManager)
    {
        rebuilding = false;
        layoutRows();
        return;
    }

    const auto& events = lyricManager->getEvents();
    for (int i = 0; i < (int)events.size(); ++i)
    {
        RowWidgets row;
        row.eventIndex = i;

        row.numberBtn = std::make_unique<juce::TextButton>();
        row.numberBtn->setButtonText(juce::String(i + 1));
        row.numberBtn->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a2a2a));
        row.numberBtn->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff888888));

        int capturedIndex = i;
        row.numberBtn->onClick = [this, capturedIndex]
        {
            grabKeyboardFocus();
            selectRow(capturedIndex, false);
        };
        listContent.addAndMakeVisible(row.numberBtn.get());

        row.textEditor = std::make_unique<NavTextEditor>();
        row.textEditor->owner = this;
        row.textEditor->rowIndex = i;
        row.textEditor->setColour(juce::TextEditor::textColourId, juce::Colour(0xffcccccc));
        row.textEditor->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff1a1a1a));
        row.textEditor->setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff333333));
        row.textEditor->setColour(juce::TextEditor::highlightColourId, juce::Colour(0xff4488cc));
        row.textEditor->setFont(juce::FontOptions(12.0f));
        row.textEditor->setText(events[i].text, false);

        row.textEditor->onTextChange = [this, capturedIndex]
        {
            if (!rebuilding)
                handleTextChange(capturedIndex);
        };

        listContent.addAndMakeVisible(row.textEditor.get());

        row.deleteBtn = std::make_unique<juce::TextButton>();
        row.deleteBtn->setButtonText("X");
        row.deleteBtn->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff4a2a2a));
        row.deleteBtn->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcc6666));
        row.deleteBtn->onClick = [this, capturedIndex] { handleDelete(capturedIndex); };
        listContent.addAndMakeVisible(row.deleteBtn.get());

        rows.push_back(std::move(row));
    }

    listContent.addAndMakeVisible(addRowWidgets.numberBtn.get());
    listContent.addAndMakeVisible(addRowWidgets.textEditor.get());
    addRowWidgets.textEditor->setText(addRowText, false);

    rebuilding = false;
    layoutRows();
    updateRowHighlights();

    if (selectedRow >= 0 && selectedRow < (int)rows.size())
        selectRow(selectedRow, false);
    else if (selectedRow >= (int)rows.size())
        focusAddRow();
}

void LyricLineEditorComponent::layoutRows()
{
    int totalRows = (int)rows.size() + 1;
    int contentHeight = totalRows * (rowHeight + rowGap) + pad * 2;
    int contentWidth = getWidth();

    listContent.setSize(contentWidth, contentHeight);

    int y = pad;
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& row = rows[i];
        row.numberBtn->setBounds(pad, y, labelWidth, rowHeight);
        row.textEditor->setBounds(pad + labelWidth + 2, y,
                                  contentWidth - labelWidth - deleteBtnWidth - pad * 2 - 4,
                                  rowHeight);
        row.deleteBtn->setBounds(contentWidth - deleteBtnWidth - pad, y,
                                 deleteBtnWidth, rowHeight);
        y += rowHeight + rowGap;
    }

    addRowWidgets.numberBtn->setBounds(pad, y, labelWidth, rowHeight);
    addRowWidgets.textEditor->setBounds(pad + labelWidth + 2, y,
                                        contentWidth - labelWidth - pad * 2 - 2,
                                        rowHeight);
}

void LyricLineEditorComponent::resized()
{
    viewport.setBounds(getLocalBounds());
    layoutRows();
}

void LyricLineEditorComponent::handleTextChange(int eventIndex)
{
    if (!lyricManager) return;

    auto& events = lyricManager->getEditableEvents();
    if (eventIndex < 0 || eventIndex >= (int)events.size()) return;

    juce::String newText = rows[eventIndex].textEditor->getText();

    if (newText.containsChar('\n') || newText.containsChar('\r'))
    {
        handlePaste(eventIndex, newText);
        return;
    }

    lyricManager->updateEventText(eventIndex, newText);

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::handlePaste(int currentIndex, const juce::String& multilineText)
{
    auto lines = juce::StringArray::fromLines(multilineText);

    juce::StringArray filteredLines;
    for (auto& line : lines)
        if (line.trim().isNotEmpty())
            filteredLines.add(line.trim());

    if (filteredLines.isEmpty()) return;

    lyricManager->updateEventText(currentIndex, filteredLines[0]);

    for (int i = 1; i < filteredLines.size(); ++i)
        lyricManager->addEvent(currentIndex + i - 1, filteredLines[i]);

    rebuildRows();

    int focusRow = juce::jmin(currentIndex + filteredLines.size() - 1, (int)rows.size() - 1);
    selectRow(focusRow);

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::handleDelete(int eventIndex)
{
    if (!lyricManager) return;

    lyricManager->removeEvent(eventIndex);

    if (selectedRow >= (int)rows.size())
        selectedRow = juce::jmax(0, (int)rows.size() - 1);

    rebuildRows();

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::handleAddRowReturn()
{
    if (!lyricManager) return;

    juce::String text = addRowWidgets.textEditor->getText().trim();
    if (text.isEmpty()) return;

    lyricManager->addEvent((int)lyricManager->getEvents().size() - 1, text);
    rebuildRows();
    addRowWidgets.textEditor->setText("", false);
    focusAddRow();

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::setSelectedRowForEditor(int index)
{
    if (index < 0 || index >= (int)rows.size())
        return;
    selectedRow = index;
    updateRowHighlights();
}

void LyricLineEditorComponent::selectRow(int row, bool focusEditor)
{
    if (row < 0) return;

    if (row >= (int)rows.size())
    {
        focusAddRow();
        return;
    }

    selectedRow = row;
    updateRowHighlights();

    if (focusEditor)
        rows[row].textEditor->grabKeyboardFocus();

    int rowY = pad + row * (rowHeight + rowGap);
    int currentY = viewport.getViewPositionY();
    int viewH = viewport.getHeight();

    if (rowY < currentY)
        viewport.setViewPosition(0, rowY);
    else if (rowY + rowHeight > currentY + viewH)
        viewport.setViewPosition(0, rowY + rowHeight - viewH);
}

void LyricLineEditorComponent::focusAddRow()
{
    selectedRow = (int)rows.size();
    updateRowHighlights();
    addRowWidgets.textEditor->grabKeyboardFocus();

    int rowY = pad + (int)rows.size() * (rowHeight + rowGap);
    int currentY = viewport.getViewPositionY();
    int viewH = viewport.getHeight();

    if (rowY + rowHeight > currentY + viewH)
        viewport.setViewPosition(0, rowY + rowHeight - viewH);
}

void LyricLineEditorComponent::updateRowHighlights()
{
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        bool isSelected = (i == selectedRow);
        rows[i].numberBtn->setColour(juce::TextButton::buttonColourId,
                                     isSelected ? juce::Colour(0xff4488cc)
                                                : juce::Colour(0xff2a2a2a));
        rows[i].numberBtn->setColour(juce::TextButton::textColourOffId,
                                     isSelected ? juce::Colour(0xffffffff)
                                                : juce::Colour(0xff888888));
    }
}
