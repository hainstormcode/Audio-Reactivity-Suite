#include "LyricLineEditor.h"
#include "LyricLookAndFeel.h"

#include <cmath>

namespace
{
constexpr float rowCornerRadius = 7.0f;

juce::String lyricPreview(const juce::String& text)
{
    auto trimmed = text.trim();
    return trimmed.length() > 42 ? trimmed.substring(0, 39) + "..." : trimmed;
}
}

LyricLineEditorComponent::MinimalButton::MinimalButton(Kind buttonKind)
    : juce::Button(buttonKind == Kind::index ? "Lyric line"
                                              : buttonKind == Kind::add ? "Add lyric line"
                                                                        : "Delete lyric line"),
      kind(buttonKind)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LyricLineEditorComponent::MinimalButton::setSelected(bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;
    repaint();
}

void LyricLineEditorComponent::MinimalButton::paintButton(juce::Graphics& g,
                                                           bool isMouseOverButton,
                                                           bool isButtonDown)
{
    auto bounds = getLocalBounds().toFloat().reduced(3.0f);
    const float alpha = isEnabled() ? 1.0f : 0.38f;

    if (kind == Kind::index)
    {
        if (selected || isMouseOverButton)
        {
            g.setColour((selected ? LyricTheme::accent : LyricTheme::elevated)
                            .withAlpha((selected ? 0.20f : 0.72f) * alpha));
            g.fillRoundedRectangle(bounds, 6.0f);
        }

        if (isButtonDown)
        {
            g.setColour(LyricTheme::accent.withAlpha(0.13f * alpha));
            g.fillRoundedRectangle(bounds.reduced(1.0f), 5.0f);
        }

        g.setColour((selected ? LyricTheme::text : LyricTheme::muted)
                        .withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    if (isMouseOverButton || isButtonDown)
    {
        const auto hoverColour = kind == Kind::remove ? LyricTheme::danger
                                                       : LyricTheme::accent;
        g.setColour(hoverColour.withAlpha((isButtonDown ? 0.18f : 0.11f) * alpha));
        g.fillRoundedRectangle(bounds, 6.0f);
    }

    const auto iconColour = kind == Kind::remove
        ? (isMouseOverButton ? LyricTheme::danger : LyricTheme::subtle)
        : (selected || isMouseOverButton ? LyricTheme::accent : LyricTheme::muted);
    g.setColour(iconColour.withMultipliedAlpha(alpha));

    const auto centre = getLocalBounds().getCentre().toFloat();
    juce::Path icon;
    if (kind == Kind::add)
    {
        icon.startNewSubPath(centre.x - 4.0f, centre.y);
        icon.lineTo(centre.x + 4.0f, centre.y);
        icon.startNewSubPath(centre.x, centre.y - 4.0f);
        icon.lineTo(centre.x, centre.y + 4.0f);
    }
    else
    {
        icon.startNewSubPath(centre.x - 3.5f, centre.y - 3.5f);
        icon.lineTo(centre.x + 3.5f, centre.y + 3.5f);
        icon.startNewSubPath(centre.x + 3.5f, centre.y - 3.5f);
        icon.lineTo(centre.x - 3.5f, centre.y + 3.5f);
    }

    g.strokePath(icon, juce::PathStrokeType(1.55f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
}

void LyricLineEditorComponent::ListContentComponent::paint(juce::Graphics& g)
{
    owner.paintListContent(g);
}

bool LyricLineEditorComponent::NavTextEditor::keyPressed(const juce::KeyPress& key)
{
    if (owner == nullptr)
        return LyricTextEditor::keyPressed(key);

    if (key == juce::KeyPress::downKey)
    {
        if (isAddRow)
            return true;
        owner->commitPendingText();
        owner->selectRow(rowIndex + 1);
        if (owner->onDownArrowPressed)
            owner->onDownArrowPressed();
        return true;
    }
    if (key == juce::KeyPress::upKey)
    {
        owner->commitPendingText();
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
        owner->commitPendingText();
        owner->selectRow(rowIndex + 1);
        return true;
    }
    return LyricTextEditor::keyPressed(key);
}

void LyricLineEditorComponent::NavTextEditor::focusGained(juce::Component::FocusChangeType cause)
{
    juce::TextEditor::focusGained(cause);
    // Focus handed around while rows are rebuilt is not a user selection.
    if (owner != nullptr && !owner->rebuilding)
    {
        if (isAddRow)
            owner->setAddRowSelected();
        else
            owner->setSelectedRowForEditor(rowIndex);
    }
}

void LyricLineEditorComponent::NavTextEditor::focusLost(juce::Component::FocusChangeType cause)
{
    LyricTextEditor::focusLost(cause);
    if (owner != nullptr && !owner->rebuilding)
        owner->commitPendingText();
}

LyricLineEditorComponent::LyricLineEditorComponent()
    : listContent(*this)
{
    setWantsKeyboardFocus(true);
    setTitle("Lyric script");
    setDescription("Edit and arrange the lyric lines used by the video.");
    addAndMakeVisible(splitWordsButton);
    splitWordsButton.setTooltip("Put each word on its own line. Split lines become untimed so you can record word-by-word cues. Undo restores the original script and timing.");
    splitWordsButton.onClick = [this]
    {
        commitPendingText();
        if (lyricManager != nullptr && lyricManager->splitWords())
        {
            rebuildRows();
            selectRow(0, false);
            if (onLyricsChanged) onLyricsChanged();
        }
        grabKeyboardFocus();
    };

    addAndMakeVisible(viewport);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    viewport.setScrollBarThickness(7);
    viewport.setScrollBarsShown(true, false, true, false);
    viewport.setViewedComponent(&listContent, false);
    viewport.setTitle("Lyric lines");
    viewport.setDescription("Scrollable list of lyric lines and their timing state.");

    listContent.setOpaque(true);

    addRowWidgets.numberBtn = std::make_unique<MinimalButton>(MinimalButton::Kind::add);
    addRowWidgets.numberBtn->setButtonText("+");
    addRowWidgets.numberBtn->setTitle("Add lyric lines");
    addRowWidgets.numberBtn->setDescription("Move focus to the field for adding lyrics.");
    addRowWidgets.numberBtn->setTooltip("Add a lyric line");
    addRowWidgets.numberBtn->onClick = [this] { focusAddRow(); };
    listContent.addAndMakeVisible(addRowWidgets.numberBtn.get());

    addRowWidgets.textEditor = std::make_unique<NavTextEditor>();
    addRowWidgets.textEditor->owner = this;
    addRowWidgets.textEditor->isAddRow = true;
    addRowWidgets.textEditor->setMultiLine(true, false);
    addRowWidgets.textEditor->setReturnKeyStartsNewLine(false);
    addRowWidgets.textEditor->setScrollbarsShown(false);
    addRowWidgets.textEditor->setBorder(juce::BorderSize<int>(0));
    addRowWidgets.textEditor->setIndents(2, 0);
    addRowWidgets.textEditor->setJustification(juce::Justification::centredLeft);
    addRowWidgets.textEditor->setColour(juce::TextEditor::textColourId, LyricTheme::text);
    addRowWidgets.textEditor->setColour(juce::TextEditor::backgroundColourId,
                                        juce::Colours::transparentBlack);
    addRowWidgets.textEditor->setColour(juce::TextEditor::outlineColourId,
                                        juce::Colours::transparentBlack);
    addRowWidgets.textEditor->setColour(juce::TextEditor::focusedOutlineColourId,
                                        juce::Colours::transparentBlack);
    addRowWidgets.textEditor->setColour(juce::TextEditor::highlightColourId,
                                        LyricTheme::accent.withAlpha(0.30f));
    addRowWidgets.textEditor->setFont(juce::FontOptions(12.5f));
    addRowWidgets.textEditor->setTextToShowWhenEmpty(
        "Add or paste lyrics...", LyricTheme::muted);
    addRowWidgets.textEditor->setTitle("New lyric lines");
    addRowWidgets.textEditor->setDescription(
        "Type one lyric line and press Return, or paste multiple lines to add them together.");
    addRowWidgets.textEditor->setTooltip("Paste multiple lines here to add an entire verse");
    addRowWidgets.textEditor->onTextChange = [this]
    {
        if (!rebuilding)
            handleAddRowTextChange();
    };
    listContent.addAndMakeVisible(addRowWidgets.textEditor.get());
}

LyricLineEditorComponent::~LyricLineEditorComponent()
{
    rebuilding = true;
    addRowWidgets.textEditor->owner = nullptr;
    for (auto& row : rows)
        row.textEditor->owner = nullptr;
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
    const juce::String addRowText = addRowWidgets.textEditor->getText();
    // Removing a focused row (or the delete button just clicked) would make
    // JUCE pass focus to the first row, selecting it and scrolling to the
    // top. Keep focus on the script component while its rows are replaced.
    if (listContent.hasKeyboardFocus(true))
        grabKeyboardFocus();

    // Rows are reused by index (their callbacks capture that index); only
    // the difference in line count is created or destroyed.
    const int eventCount = lyricManager != nullptr ? lyricManager->getNumEvents() : 0;
    while ((int)rows.size() > eventCount)
    {
        auto& row = rows.back();
        listContent.removeChildComponent(row.numberBtn.get());
        listContent.removeChildComponent(row.textEditor.get());
        listContent.removeChildComponent(row.deleteBtn.get());
        rows.pop_back();
    }
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        rows[(size_t)i].textEditor->setText(lyricManager->getEvents()[(size_t)i].text, false);
        updateAccessibilityForRow(i);
    }

    // The add row stays last in component (and focus traversal) order.
    listContent.removeChildComponent(addRowWidgets.numberBtn.get());
    listContent.removeChildComponent(addRowWidgets.textEditor.get());

    for (int i = (int)rows.size(); i < eventCount; ++i)
        appendRowWidgets(i);

    listContent.addAndMakeVisible(addRowWidgets.numberBtn.get());
    listContent.addAndMakeVisible(addRowWidgets.textEditor.get());
    addRowWidgets.textEditor->setText(addRowText, false);

    rebuilding = false;
    layoutRows();
    updateRowHighlights();

    if (selectedRow >= 0 && selectedRow < (int)rows.size())
        selectRow(selectedRow, false);
    else
        setAddRowSelected();
}

void LyricLineEditorComponent::appendRowWidgets(int i)
{
    RowWidgets row;
    row.eventIndex = i;

    row.numberBtn = std::make_unique<MinimalButton>(MinimalButton::Kind::index);
    row.numberBtn->setButtonText(juce::String(i + 1));

    const int capturedIndex = i;
    row.numberBtn->onClick = [this, capturedIndex]
    {
        grabKeyboardFocus();
        selectRow(capturedIndex, false);
    };
    listContent.addAndMakeVisible(row.numberBtn.get());

    row.textEditor = std::make_unique<NavTextEditor>();
    row.textEditor->owner = this;
    row.textEditor->rowIndex = i;
    row.textEditor->setMultiLine(false, false);
    row.textEditor->setBorder(juce::BorderSize<int>(0));
    row.textEditor->setIndents(2, 0);
    row.textEditor->setJustification(juce::Justification::centredLeft);
    row.textEditor->setColour(juce::TextEditor::textColourId, LyricTheme::text);
    row.textEditor->setColour(juce::TextEditor::backgroundColourId,
                              juce::Colours::transparentBlack);
    row.textEditor->setColour(juce::TextEditor::outlineColourId,
                              juce::Colours::transparentBlack);
    row.textEditor->setColour(juce::TextEditor::focusedOutlineColourId,
                              juce::Colours::transparentBlack);
    row.textEditor->setColour(juce::TextEditor::highlightColourId,
                              LyricTheme::accent.withAlpha(0.30f));
    row.textEditor->setFont(juce::FontOptions(13.5f));
    row.textEditor->setText(lyricManager->getEvents()[(size_t)i].text, false);
    row.textEditor->onTextChange = [this, capturedIndex]
    {
        if (!rebuilding)
            handleTextChange(capturedIndex);
    };
    listContent.addAndMakeVisible(row.textEditor.get());

    row.deleteBtn = std::make_unique<MinimalButton>(MinimalButton::Kind::remove);
    row.deleteBtn->setButtonText(juce::String::charToString(0x00d7));
    row.deleteBtn->onClick = [this, capturedIndex] { handleDelete(capturedIndex); };
    listContent.addAndMakeVisible(row.deleteBtn.get());

    rows.push_back(std::move(row));
    updateAccessibilityForRow(i);
}

int LyricLineEditorComponent::getFirstRowY() const
{
    return pad + (rows.empty() ? emptyStateHeight : 0);
}

int LyricLineEditorComponent::getRowY(int index) const
{
    return getFirstRowY() + index * (rowHeight + rowGap);
}

void LyricLineEditorComponent::layoutRows()
{
    const int viewportWidth = juce::jmax(1, viewport.getWidth() - viewport.getScrollBarThickness());
    const int addRowY = getRowY((int)rows.size());
    const int contentHeight = juce::jmax(viewport.getHeight(), addRowY + rowHeight + pad);
    listContent.setSize(viewportWidth, contentHeight);

    const bool showTimingText = viewportWidth >= 300;
    const int timingWidth = showTimingText ? 54 : 0;
    const int deleteX = viewportWidth - deleteBtnWidth - pad - 2;
    const int editorX = pad + labelWidth + statusWidth;

    for (int i = 0; i < (int)rows.size(); ++i)
    {
        auto& row = rows[i];
        const int y = getRowY(i);
        row.numberBtn->setBounds(pad + 2, y, labelWidth, rowHeight);
        row.textEditor->setBounds(editorX, y + 3,
                                  juce::jmax(24, deleteX - timingWidth - editorX - 3),
                                  rowHeight - 6);
        row.deleteBtn->setBounds(deleteX, y, deleteBtnWidth, rowHeight);
    }

    const int addEditorX = pad + labelWidth + statusWidth;
    addRowWidgets.numberBtn->setBounds(pad + 2, addRowY, labelWidth, rowHeight);
    addRowWidgets.textEditor->setBounds(addEditorX, addRowY + 3,
                                        juce::jmax(24, viewportWidth - addEditorX - pad - 4),
                                        rowHeight - 6);
    listContent.repaint();
}

void LyricLineEditorComponent::resized()
{
    auto bounds = getLocalBounds();
    splitWordsButton.setBounds(bounds.removeFromTop(30).reduced(6, 2));
    bounds.removeFromTop(4);
    viewport.setBounds(bounds);
    layoutRows();
}

void LyricLineEditorComponent::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas);
}

void LyricLineEditorComponent::paintListContent(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas);
    const int contentWidth = listContent.getWidth();

    if (rows.empty())
    {
        auto emptyArea = juce::Rectangle<int>(pad + 14, pad + 8,
                                              contentWidth - pad * 2 - 28,
                                              emptyStateHeight - 15);
        g.setColour(LyricTheme::text);
        g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        g.drawText("Start your lyric script", emptyArea.removeFromTop(22),
                   juce::Justification::centredLeft, false);

        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText("Paste a verse below. Each line becomes a cue.", emptyArea,
                         juce::Justification::centredLeft, 2);
    }

    const auto* events = lyricManager != nullptr ? &lyricManager->getEvents() : nullptr;
    const bool showTimingText = contentWidth >= 300;
    const int deleteX = contentWidth - deleteBtnWidth - pad - 2;

    for (int i = 0; i < (int)rows.size(); ++i)
    {
        const auto rowBounds = juce::Rectangle<int>(pad, getRowY(i),
                                                    contentWidth - pad * 2 - 1,
                                                    rowHeight);
        const bool isSelected = i == selectedRow;
        const bool isTimed = events != nullptr && i < (int)events->size()
                          && (*events)[i].startTime >= 0.0;

        g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.105f)
                               : LyricTheme::raised.withAlpha(0.48f));
        g.fillRoundedRectangle(rowBounds.toFloat(), rowCornerRadius);
        g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.48f)
                               : LyricTheme::borderSoft.withAlpha(0.85f));
        g.drawRoundedRectangle(rowBounds.toFloat().reduced(0.5f), rowCornerRadius, 1.0f);

        const float dotX = (float)(pad + labelWidth + statusWidth / 2 + 1);
        const float dotY = (float)rowBounds.getCentreY();
        if (isTimed)
        {
            g.setColour(LyricTheme::success.withAlpha(0.20f));
            g.fillEllipse(dotX - 5.0f, dotY - 5.0f, 10.0f, 10.0f);
            g.setColour(LyricTheme::success);
            g.fillEllipse(dotX - 2.5f, dotY - 2.5f, 5.0f, 5.0f);
        }
        else
        {
            g.setColour(LyricTheme::subtle.withAlpha(0.72f));
            g.drawEllipse(dotX - 2.5f, dotY - 2.5f, 5.0f, 5.0f, 1.0f);
        }

        if (showTimingText && events != nullptr && i < (int)events->size())
        {
            const auto timingArea = juce::Rectangle<int>(deleteX - 54, rowBounds.getY(),
                                                         51, rowBounds.getHeight());
            g.setColour(isTimed ? LyricTheme::success.withAlpha(0.82f)
                                : LyricTheme::subtle.withAlpha(0.75f));
            g.setFont(juce::FontOptions(isTimed ? 9.5f : 8.0f));
            g.drawText(isTimed ? formatTimestamp((*events)[i].startTime) : "UNTIMED",
                       timingArea, juce::Justification::centredRight, false);
        }
    }

    const auto addBounds = juce::Rectangle<int>(pad, getRowY((int)rows.size()),
                                                contentWidth - pad * 2 - 1,
                                                rowHeight);
    const bool addSelected = selectedRow == (int)rows.size();
    g.setColour(addSelected ? LyricTheme::accent.withAlpha(0.075f)
                            : LyricTheme::raised.withAlpha(0.27f));
    g.fillRoundedRectangle(addBounds.toFloat(), rowCornerRadius);
    g.setColour(addSelected ? LyricTheme::accent.withAlpha(0.38f)
                            : LyricTheme::borderSoft.withAlpha(0.72f));
    g.drawRoundedRectangle(addBounds.toFloat().reduced(0.5f), rowCornerRadius, 1.0f);
}

void LyricLineEditorComponent::handleTextChange(int eventIndex)
{
    if (lyricManager == nullptr)
        return;

    auto& events = lyricManager->getEditableEvents();
    if (eventIndex < 0 || eventIndex >= (int)events.size())
        return;

    const juce::String newText = rows[eventIndex].textEditor->getText();
    if (newText.containsChar('\n') || newText.containsChar('\r'))
    {
        handlePaste(eventIndex, newText);
        return;
    }

    // Single-line typing stays in the editor's own text undo buffer. Commit
    // once on Return/focus loss, rather than emitting a host edit per key.
}

void LyricLineEditorComponent::handlePaste(int currentIndex,
                                           const juce::String& multilineText)
{
    auto lines = juce::StringArray::fromLines(multilineText);
    juce::StringArray filteredLines;
    for (auto& line : lines)
        if (line.trim().isNotEmpty())
            filteredLines.add(line.trim());

    if (filteredLines.isEmpty() || lyricManager == nullptr)
        return;

    LyricManager::ScopedEdit edit(*lyricManager);
    lyricManager->updateEventText(currentIndex, filteredLines[0]);
    for (int i = 1; i < filteredLines.size(); ++i)
        lyricManager->addEvent(currentIndex + i - 1, filteredLines[i]);

    rebuildRows();
    const int focusRow = juce::jmin(currentIndex + filteredLines.size() - 1,
                                    (int)rows.size() - 1);
    selectRow(focusRow);

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::handleDelete(int eventIndex)
{
    if (lyricManager == nullptr)
        return;

    lyricManager->removeEvent(eventIndex);
    const int remainingRows = lyricManager->getNumEvents();
    selectedRow = remainingRows > 0 ? juce::jmin(eventIndex, remainingRows - 1) : 0;
    rebuildRows();

    if (onSelectionChanged)
        onSelectionChanged(remainingRows > 0 ? selectedRow : -1);

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::handleAddRowTextChange()
{
    const auto text = addRowWidgets.textEditor->getText();
    if (text.containsChar('\n') || text.containsChar('\r'))
        addLinesFromText(text);
}

void LyricLineEditorComponent::handleAddRowReturn()
{
    addLinesFromText(addRowWidgets.textEditor->getText());
}

void LyricLineEditorComponent::commitPendingText()
{
    if (rebuilding || lyricManager == nullptr)
        return;

    bool changed = false;
    const int count = juce::jmin((int)rows.size(), lyricManager->getNumEvents());
    for (int i = 0; i < count; ++i)
    {
        const auto text = rows[(size_t)i].textEditor->getText();
        if (text != lyricManager->getEvents()[(size_t)i].text)
        {
            lyricManager->updateEventText(i, text);
            updateAccessibilityForRow(i);
            changed = true;
        }
    }

    const auto pendingText = addRowWidgets.textEditor->getText();
    if (pendingText.trim().isNotEmpty())
        addLinesFromText(pendingText, false);
    else if (changed && onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::addLinesFromText(const juce::String& text, bool continueEditing)
{
    if (lyricManager == nullptr)
        return;

    auto lines = juce::StringArray::fromLines(text);
    juce::StringArray filteredLines;
    for (auto& line : lines)
        if (line.trim().isNotEmpty())
            filteredLines.add(line.trim());

    if (filteredLines.isEmpty())
        return;

    LyricManager::ScopedEdit edit(*lyricManager);
    const int previousCount = (int)rows.size();
    const bool wasAddRowSelected = selectedRow == previousCount;
    rebuilding = true;
    addRowWidgets.textEditor->setText({}, false);

    for (const auto& line : filteredLines)
        lyricManager->addEvent(lyricManager->getNumEvents() - 1, line);

    // Appending must not destroy an existing row that is receiving the same
    // outside click which triggered this commit.
    for (int i = previousCount; i < lyricManager->getNumEvents(); ++i)
        appendRowWidgets(i);
    rebuilding = false;
    if (wasAddRowSelected)
        selectedRow = continueEditing ? (int)rows.size() : (int)rows.size() - 1;
    layoutRows();
    updateRowHighlights();
    if (continueEditing)
        focusAddRow();
    else if (wasAddRowSelected && onSelectionChanged)
        onSelectionChanged(selectedRow);

    if (onLyricsChanged)
        onLyricsChanged();
}

void LyricLineEditorComponent::setSelectedRowForEditor(int index)
{
    if (index < 0 || index >= (int)rows.size())
        return;

    const bool changed = selectedRow != index;
    selectedRow = index;
    updateRowHighlights();

    if (changed && onSelectionChanged)
        onSelectionChanged(index);
}

void LyricLineEditorComponent::selectRow(int row, bool focusEditor)
{
    if (row < 0)
        return;

    if (row >= (int)rows.size())
    {
        focusAddRow();
        return;
    }

    const bool changed = selectedRow != row;
    selectedRow = row;
    updateRowHighlights();

    if (focusEditor)
        rows[row].textEditor->grabKeyboardFocus();

    const int rowY = getRowY(row);
    const int currentY = viewport.getViewPositionY();
    const int viewH = viewport.getHeight();
    if (rowY < currentY)
        viewport.setViewPosition(0, rowY);
    else if (rowY + rowHeight > currentY + viewH)
        viewport.setViewPosition(0, rowY + rowHeight - viewH);

    if (changed && onSelectionChanged)
        onSelectionChanged(row);
}

void LyricLineEditorComponent::focusAddRow()
{
    setAddRowSelected();
    addRowWidgets.textEditor->grabKeyboardFocus();

    const int rowY = getRowY((int)rows.size());
    const int currentY = viewport.getViewPositionY();
    const int viewH = viewport.getHeight();
    if (rowY + rowHeight > currentY + viewH)
        viewport.setViewPosition(0, rowY + rowHeight - viewH);

}

void LyricLineEditorComponent::setAddRowSelected()
{
    const bool changed = selectedRow != (int)rows.size();
    selectedRow = (int)rows.size();
    updateRowHighlights();

    if (changed && onSelectionChanged)
        onSelectionChanged(-1);
}

void LyricLineEditorComponent::updateRowHighlights()
{
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        rows[i].numberBtn->setSelected(i == selectedRow);
        updateAccessibilityForRow(i);
    }
    addRowWidgets.numberBtn->setSelected(selectedRow == (int)rows.size());
    listContent.repaint();
}

void LyricLineEditorComponent::updateAccessibilityForRow(int index)
{
    if (lyricManager == nullptr || index < 0 || index >= (int)rows.size()
        || index >= lyricManager->getNumEvents())
        return;

    const auto& event = lyricManager->getEvents()[(size_t)index];
    const auto lineNumber = juce::String(index + 1);
    const auto timingStatus = event.startTime >= 0.0
        ? "Timed at " + formatTimestamp(event.startTime)
        : juce::String("Not timed");
    const auto preview = lyricPreview(event.text);

    rows[index].numberBtn->setTitle("Select lyric line " + lineNumber);
    rows[index].numberBtn->setDescription(timingStatus + ". " + preview);
    rows[index].numberBtn->setTooltip("Line " + lineNumber + " - " + timingStatus);

    rows[index].textEditor->setTitle("Lyric line " + lineNumber);
    rows[index].textEditor->setDescription(timingStatus + ". Edit: " + preview);
    rows[index].textEditor->setTooltip(timingStatus);

    rows[index].deleteBtn->setTitle("Delete lyric line " + lineNumber);
    rows[index].deleteBtn->setDescription("Delete " + preview);
    rows[index].deleteBtn->setTooltip("Delete line " + lineNumber);
}

juce::String LyricLineEditorComponent::formatTimestamp(double seconds)
{
    const auto clamped = juce::jmax(0.0, seconds);
    const int minutes = (int)std::floor(clamped / 60.0);
    const double secondsInMinute = clamped - (double)minutes * 60.0;
    return juce::String(minutes) + ":"
         + juce::String(secondsInMinute, 1).paddedLeft('0', 4);
}
