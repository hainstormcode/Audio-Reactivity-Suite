#include "LyricLineEditor.h"
#include <algorithm>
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
        if (selected || isMouseOverButton || isButtonDown)
        {
            g.setColour((selected ? LyricTheme::borderStrong : LyricTheme::elevated)
                            .withAlpha((isButtonDown ? 1.0f : 0.8f) * alpha));
            g.fillRoundedRectangle(bounds, 5.0f);
        }

        g.setColour((selected ? LyricTheme::text : LyricTheme::subtle)
                        .withMultipliedAlpha(alpha));
        g.setFont(juce::Font(LyricTheme::ui(11.0f, true)));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    if (isMouseOverButton || isButtonDown)
    {
        const auto hoverColour = kind == Kind::remove ? LyricTheme::record : LyricTheme::text;
        g.setColour(hoverColour.withAlpha((isButtonDown ? 0.18f : 0.1f) * alpha));
        g.fillRoundedRectangle(bounds, 5.0f);
    }

    const auto iconColour = kind == Kind::remove
        ? (isMouseOverButton ? LyricTheme::record : LyricTheme::subtle)
        : (selected || isMouseOverButton ? LyricTheme::accent : LyricTheme::subtle);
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

void LyricLineEditorComponent::ListContentComponent::mouseUp(const juce::MouseEvent& e)
{
    // The reading-speed warning splits its line in one click.
    if (owner.lyricManager == nullptr) return;
    const auto& events = owner.lyricManager->getEvents();
    for (int i = 0; i < (int)owner.rows.size() && i < (int)events.size(); ++i)
        if (owner.statusIconBounds(i).contains(e.getPosition()) && isHardToRead(events[(size_t)i]))
        {
            owner.splitRow(i, balancedSplit(events[(size_t)i].text));
            return;
        }
}

void LyricLineEditorComponent::ListContentComponent::mouseMove(const juce::MouseEvent& e)
{
    bool overIcon = false;
    if (owner.lyricManager != nullptr)
    {
        const auto& events = owner.lyricManager->getEvents();
        for (int i = 0; i < (int)owner.rows.size() && i < (int)events.size() && !overIcon; ++i)
            overIcon = owner.statusIconBounds(i).contains(e.getPosition()) && isHardToRead(events[(size_t)i]);
    }
    setMouseCursor(overIcon ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip(overIcon ? "Hard to read in time: click to split this line in two" : juce::String());
}

void LyricLineEditorComponent::NavTextEditor::addPopupMenuItems(juce::PopupMenu& menu, const juce::MouseEvent* event)
{
    LyricTextEditor::addPopupMenuItems(menu, event);
    if (owner != nullptr && !isAddRow)
    {
        menu.addSeparator();
        owner->addLineMenuItems(menu, rowIndex);
    }
}

void LyricLineEditorComponent::NavTextEditor::performPopupMenuAction(int menuItemID)
{
    if (owner != nullptr && menuItemID >= menuBase)
        owner->performLineMenuAction(rowIndex, menuItemID);
    else
        LyricTextEditor::performPopupMenuAction(menuItemID);
}

void LyricLineEditorComponent::NavTextEditor::insertTextAtCaret(const juce::String& text)
{
    // JUCE flattens pasted line breaks in single-line text boxes. Split
    // the complete edited row first so the prefix and suffix stay intact.
    if (!isAddRow && !isReadOnly() && owner != nullptr && !owner->rebuilding && text.containsAnyOf("\r\n"))
    {
        const auto range = getHighlightedRegion();
        owner->handlePaste(rowIndex, getText().replaceSection(range.getStart(), range.getLength(), text));
        return;
    }
    LyricTextEditor::insertTextAtCaret(text);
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
        const auto mods = juce::ModifierKeys::currentModifiers;
        if (cause == juce::Component::focusChangedByMouseClick && !isAddRow)
        {
            // A Command- or Shift-click selects lines (mouseDown does it);
            // a right-click on a selected line keeps the selection.
            if (mods.isCommandDown() || mods.isShiftDown()) return;
            if (mods.isPopupMenu() && owner->isRowSelected(rowIndex))
            {
                const juce::ScopedValueSetter<bool> keep(owner->keepingSelection, true);
                owner->setSelectedRowForEditor(rowIndex);
                return;
            }
        }
        if (isAddRow)
            owner->setAddRowSelected();
        else
            owner->setSelectedRowForEditor(rowIndex);
    }
}

void LyricLineEditorComponent::NavTextEditor::mouseDown(const juce::MouseEvent& e)
{
    selectingLines = owner != nullptr && !isAddRow && !e.mods.isPopupMenu()
                  && (e.mods.isCommandDown() || (e.mods.isShiftDown() && !(owner->selectedRow == rowIndex && owner->selectedRows.size() == 1)));
    if (selectingLines)
    {
        owner->clickRow(rowIndex, e.mods);
        return;
    }
    LyricTextEditor::mouseDown(e);
}

void LyricLineEditorComponent::NavTextEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (!selectingLines) LyricTextEditor::mouseDrag(e);
}

void LyricLineEditorComponent::NavTextEditor::mouseUp(const juce::MouseEvent& e)
{
    if (!selectingLines) LyricTextEditor::mouseUp(e);
    selectingLines = false;
}

void LyricLineEditorComponent::NavTextEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!selectingLines && !e.mods.isCommandDown() && !e.mods.isShiftDown()) LyricTextEditor::mouseDoubleClick(e);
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
    addAndMakeVisible(selectAllButton);
    LyricTheme::setStyle(selectAllButton, LyricTheme::ButtonStyle::secondary);
    selectAllButton.setTooltip("Select every line (Command-A), to split or edit them all");
    selectAllButton.onClick = [this]
    {
        selectAllRows();
        grabKeyboardFocus();
    };
    addAndMakeVisible(splitWordsButton);
    LyricTheme::setStyle(splitWordsButton, LyricTheme::ButtonStyle::secondary, "split");
    updateSplitTooltip();
    splitWordsButton.onClick = [this]
    {
        splitSelectedWords();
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
    addRowWidgets.numberBtn->onPress = [this] { focusAddRow(); };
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
    addRowWidgets.textEditor->setFont(LyricTheme::ui(12.5f));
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
    // Which box was being typed in (-1: none; the row count: the add row),
    // so typing carries on there once the rows are back.
    int typingIn = -1;
    for (int i = 0; i < (int)rows.size(); ++i)
        if (rows[(size_t)i].textEditor->hasKeyboardFocus(false)) typingIn = i;
    if (addRowWidgets.textEditor->hasKeyboardFocus(false)) typingIn = std::numeric_limits<int>::max();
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
        auto& editor = *rows[(size_t)i].textEditor;
        if (editor.getText() != lyricManager->getEvents()[(size_t)i].text)
        {
            editor.setText(lyricManager->getEvents()[(size_t)i].text, false);
            if (!editor.hasKeyboardFocus(false)) editor.setCaretPosition(0); // Long lines show their start.
        }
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
    // The lines selected stay selected (those still there).
    selectedRows.erase(std::remove_if(selectedRows.begin(), selectedRows.end(),
                                      [this](int r) { return r < 0 || r >= (int)rows.size(); }),
                       selectedRows.end());
    layoutRows();
    updateRowHighlights();

    if (selectedRow >= 0 && selectedRow < (int)rows.size())
    {
        const juce::ScopedValueSetter<bool> keep(keepingSelection, isRowSelected(selectedRow));
        selectRow(selectedRow, false);
    }
    else
        setAddRowSelected();
    const juce::ScopedValueSetter<bool> keepTyping(keepingSelection, true); // (Focus given back, not a click.)
    if (typingIn == std::numeric_limits<int>::max()) addRowWidgets.textEditor->grabKeyboardFocus();
    else if (typingIn >= 0 && typingIn < (int)rows.size()) rows[(size_t)typingIn].textEditor->grabKeyboardFocus();
}

void LyricLineEditorComponent::appendRowWidgets(int i)
{
    RowWidgets row;
    row.eventIndex = i;

    row.numberBtn = std::make_unique<MinimalButton>(MinimalButton::Kind::index);
    row.numberBtn->setButtonText(juce::String(i + 1));

    const int capturedIndex = i;
    row.numberBtn->onClick = [this, capturedIndex](const juce::ModifierKeys& mods)
    {
        grabKeyboardFocus();
        if (mods.isCommandDown() || mods.isShiftDown()) clickRow(capturedIndex, mods);
        else selectRow(capturedIndex, false);
    };
    row.numberBtn->onMenu = [this, capturedIndex]
    {
        if (!isRowSelected(capturedIndex)) selectRow(capturedIndex, false);
        showLineMenu(capturedIndex);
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
    row.textEditor->setFont(LyricTheme::ui(13.5f));
    row.textEditor->setText(lyricManager->getEvents()[(size_t)i].text, false);
    row.textEditor->setCaretPosition(0);
    row.textEditor->onTextChange = [this, capturedIndex]
    {
        if (!rebuilding)
            handleTextChange(capturedIndex);
    };
    listContent.addAndMakeVisible(row.textEditor.get());

    row.deleteBtn = std::make_unique<MinimalButton>(MinimalButton::Kind::remove);
    row.deleteBtn->setButtonText(juce::String::charToString(0x00d7));
    row.deleteBtn->onPress = [this, capturedIndex] { handleDelete(capturedIndex); };
    listContent.addAndMakeVisible(row.deleteBtn.get());

    rows.push_back(std::move(row));
    updateAccessibilityForRow(i);
}

int LyricLineEditorComponent::getFirstRowY() const
{
    return pad + (rows.empty() ? emptyStateHeight : 0);
}

bool LyricLineEditorComponent::startsSection(int index) const
{
    if (lyricManager == nullptr || index < 0 || index >= lyricManager->getNumEvents()) return false;
    const auto& events = lyricManager->getEvents();
    const auto& section = events[(size_t)index].section;
    return section.isNotEmpty() && (index == 0 || events[(size_t)index - 1].section != section);
}

void LyricLineEditorComponent::computeRowTops()
{
    rowTops.clear();
    int y = getFirstRowY();
    for (int i = 0; i < (int)rows.size(); ++i)
    {
        if (startsSection(i)) y += sectionHeadHeight;
        rowTops.push_back(y);
        y += rowHeight + rowGap;
    }
    rowTops.push_back(y); // The add row.
}

int LyricLineEditorComponent::getRowY(int index) const
{
    if (index >= 0 && index < (int)rowTops.size()) return rowTops[(size_t)index];
    return getFirstRowY() + index * (rowHeight + rowGap);
}

juce::Rectangle<int> LyricLineEditorComponent::statusIconBounds(int index) const
{
    const int contentWidth = listContent.getWidth();
    const int timingWidth = contentWidth >= 300 ? 54 : 0;
    const int deleteX = contentWidth - deleteBtnWidth - pad - 2;
    return { deleteX - timingWidth - statusIconWidth, getRowY(index), statusIconWidth, rowHeight };
}

void LyricLineEditorComponent::layoutRows()
{
    const int viewportWidth = juce::jmax(1, viewport.getWidth() - viewport.getScrollBarThickness());
    computeRowTops();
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
                                  juce::jmax(24, deleteX - timingWidth - statusIconWidth - editorX - 3),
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

void LyricLineEditorComponent::setToolRow(juce::Component* lead, juce::Component* hint)
{
    toolLead = lead;
    toolHint = hint;
    if (lead != nullptr) addAndMakeVisible(*lead);
    if (hint != nullptr) addAndMakeVisible(*hint);
    resized();
}

void LyricLineEditorComponent::resized()
{
    auto bounds = getLocalBounds();
    auto tools = bounds.removeFromTop(toolRowHeight).reduced(12, 4);
    splitWordsButton.setBounds(tools.removeFromRight(juce::jmin(100, tools.getWidth() / 3)));
    tools.removeFromRight(6);
    selectAllButton.setBounds(tools.removeFromRight(juce::jmin(84, tools.getWidth() / 2)));
    if (toolLead != nullptr)
    {
        tools.removeFromRight(8);
        toolLead->setBounds(tools);
    }
    if (toolHint != nullptr)
        toolHint->setBounds(bounds.removeFromTop(hintHeight).reduced(14, 3)); // One line.
    bounds.removeFromTop(2);
    viewport.setBounds(bounds);
    layoutRows();
}

void LyricLineEditorComponent::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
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
        g.setFont(juce::Font(LyricTheme::ui(13.5f, true)));
        g.drawText("Start your lyric script", emptyArea.removeFromTop(22),
                   juce::Justification::centredLeft, false);

        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::ui(11.5f));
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
        const bool isSelected = isRowSelected(i);
        const bool isTimed = events != nullptr && i < (int)events->size()
                          && (*events)[i].startTime >= 0.0;
        const juce::String section = events != nullptr && i < (int)events->size() ? (*events)[(size_t)i].section : juce::String();
        if (startsSection(i))
        {
            g.setColour(LyricTheme::sectionColour(section));
            g.setFont(LyricTheme::ui(9.5f, true));
            g.drawText(section.toUpperCase(), rowBounds.getX() + 4, rowBounds.getY() - sectionHeadHeight + 2,
                       rowBounds.getWidth() - 8, sectionHeadHeight - 4, juce::Justification::centredLeft, true);
        }

        // A neutral row; the selected one has an accent tint and outline.
        g.setColour(isSelected ? LyricTheme::raised.overlaidWith(LyricTheme::accent.withAlpha(0.12f)) : LyricTheme::raised);
        g.fillRoundedRectangle(rowBounds.toFloat(), rowCornerRadius);
        g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.75f) : LyricTheme::borderSoft);
        g.drawRoundedRectangle(rowBounds.toFloat().reduced(0.5f), rowCornerRadius, isSelected ? 1.2f : 1.0f);
        if (section.isNotEmpty())
        {
            g.setColour(LyricTheme::sectionColour(section).withAlpha(0.8f));
            g.fillRoundedRectangle((float)rowBounds.getX() + 1.5f, (float)rowBounds.getY() + 8.0f, 2.5f,
                                   (float)rowBounds.getHeight() - 16.0f, 1.2f);
        }
        if (events != nullptr && i < (int)events->size())
        {
            const auto& event = (*events)[(size_t)i];
            const auto icon = statusIconBounds(i).toFloat().withSizeKeepingCentre(13.0f, 13.0f);
            if (isHardToRead(event))
            {
                g.setColour(LyricTheme::warning.withAlpha(0.2f));
                g.fillEllipse(icon);
                g.setColour(LyricTheme::warning);
                g.drawEllipse(icon.reduced(0.5f), 1.0f);
                g.setFont(LyricTheme::ui(9.5f, true));
                g.drawText("!", icon, juce::Justification::centred, false);
            }
            else if (event.marks.isNotEmpty())
            {
                g.setColour(LyricTheme::accent);
                g.fillEllipse(icon.withSizeKeepingCentre(5.0f, 5.0f));
            }
        }

        const float dotX = (float)(pad + labelWidth + statusWidth / 2 + 1);
        const float dotY = (float)rowBounds.getCentreY();
        if (isTimed)
        {
            // Done: the success green, with a soft halo.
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
            g.setColour(isTimed ? LyricTheme::success.withAlpha(0.82f) : LyricTheme::subtle.withAlpha(0.8f));
            g.setFont(LyricTheme::ui(isTimed ? 10.0f : 8.5f));
            g.drawText(isTimed ? formatTimestamp((*events)[i].startTime) : "UNTIMED",
                       timingArea, juce::Justification::centredRight, false);
        }
    }

    const auto addBounds = juce::Rectangle<int>(pad, getRowY((int)rows.size()),
                                                contentWidth - pad * 2 - 1,
                                                rowHeight);
    const bool addSelected = selectedRow == (int)rows.size();
    g.setColour(addSelected ? LyricTheme::elevated : LyricTheme::raised.withAlpha(0.5f));
    g.fillRoundedRectangle(addBounds.toFloat(), rowCornerRadius);
    g.setColour(addSelected ? LyricTheme::accent.withAlpha(0.7f) : LyricTheme::borderSoft);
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
    lyricManager->pasteLines(filteredLines, currentIndex);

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

    lyricManager->pasteLines(filteredLines);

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
    if (!keepingSelection)
    {
        selectedRows = { index };
        anchorRow = index;
    }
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
    if (!keepingSelection)
    {
        selectedRows = { row };
        anchorRow = row;
    }
    updateRowHighlights();

    if (focusEditor)
    {
        // (Its focus is not a click: the selection stays as set here.)
        const juce::ScopedValueSetter<bool> keep(keepingSelection, true);
        rows[row].textEditor->grabKeyboardFocus();
    }

    scrollRowIntoView(row);

    if (changed && onSelectionChanged)
        onSelectionChanged(row);
}

void LyricLineEditorComponent::scrollRowIntoView(int row)
{
    const int rowY = getRowY(row);
    const int currentY = viewport.getViewPositionY();
    const int viewH = viewport.getHeight();
    if (rowY < currentY)
        viewport.setViewPosition(0, rowY);
    else if (rowY + rowHeight > currentY + viewH)
        viewport.setViewPosition(0, rowY + rowHeight - viewH);
}

bool LyricLineEditorComponent::isRowSelected(int row) const
{
    return std::binary_search(selectedRows.begin(), selectedRows.end(), row);
}

void LyricLineEditorComponent::clickRow(int row, const juce::ModifierKeys& mods)
{
    if (row < 0 || row >= (int)rows.size()) return;
    if (!mods.isCommandDown() && !mods.isShiftDown())
    {
        selectRow(row, true);
        return;
    }
    commitPendingText();
    if (row >= (int)rows.size()) return;
    const int before = selectedRow;
    if (mods.isCommandDown())
    {
        // Added, or taken out (the last selected line stays).
        const auto at = std::lower_bound(selectedRows.begin(), selectedRows.end(), row);
        if (at != selectedRows.end() && *at == row)
        {
            if (selectedRows.size() > 1) selectedRows.erase(at);
        }
        else selectedRows.insert(at, row);
        selectedRow = isRowSelected(row) ? row : selectedRows.front();
        anchorRow = row;
    }
    else
    {
        // Shift: the range from the line clicked last.
        const int from = juce::jlimit(0, (int)rows.size() - 1, anchorRow);
        selectedRows.clear();
        for (int r = juce::jmin(from, row); r <= juce::jmax(from, row); ++r) selectedRows.push_back(r);
        selectedRow = row;
    }
    // Typing goes nowhere while several lines are selected: the script has the keys.
    if (!hasKeyboardFocus(false))
    {
        const juce::ScopedValueSetter<bool> keep(keepingSelection, true);
        grabKeyboardFocus();
    }
    updateRowHighlights();
    scrollRowIntoView(row);
    if (selectedRow != before && onSelectionChanged) onSelectionChanged(selectedRow);
}

void LyricLineEditorComponent::selectRows(const std::vector<int>& lines)
{
    std::vector<int> wanted;
    for (const int line : lines)
        if (line >= 0 && line < (int)rows.size()) wanted.push_back(line);
    std::sort(wanted.begin(), wanted.end());
    wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
    if (wanted.empty()) return;
    if (wanted.size() == 1)
    {
        selectRow(wanted.front(), false);
        return;
    }
    commitPendingText();
    const int before = selectedRow;
    selectedRows.clear();
    for (const int line : wanted)
        if (line < (int)rows.size()) selectedRows.push_back(line);
    if (selectedRows.empty()) return;
    selectedRow = selectedRows.front();
    anchorRow = selectedRow;
    // Typing goes nowhere while several lines are selected: the script has the keys.
    if (!hasKeyboardFocus(false))
    {
        const juce::ScopedValueSetter<bool> keep(keepingSelection, true);
        grabKeyboardFocus();
    }
    updateRowHighlights();
    scrollRowIntoView(selectedRow);
    if (selectedRow != before && onSelectionChanged) onSelectionChanged(selectedRow);
}

void LyricLineEditorComponent::selectAllRows()
{
    if (rows.empty()) return;
    commitPendingText();
    selectedRows.clear();
    for (int r = 0; r < (int)rows.size(); ++r) selectedRows.push_back(r);
    if (selectedRow < 0 || selectedRow >= (int)rows.size())
    {
        selectedRow = 0;
        if (onSelectionChanged) onSelectionChanged(0);
    }
    anchorRow = selectedRow;
    if (!hasKeyboardFocus(false))
    {
        const juce::ScopedValueSetter<bool> keep(keepingSelection, true);
        grabKeyboardFocus();
    }
    updateRowHighlights();
}

bool LyricLineEditorComponent::keyPressed(const juce::KeyPress& key)
{
    // (The script itself has the keys while several lines are selected.)
    if (key == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0))
    {
        selectAllRows();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && selectedRows.size() > 1)
    {
        selectRow(selectedRow, false);
        return true;
    }
    return false;
}

bool LyricLineEditorComponent::splitSelectedWords()
{
    if (lyricManager == nullptr) return false;
    commitPendingText();
    const auto lines = selectedRows;
    if (lines.empty())
    {
        if (onNotice) onNotice("Split words: select the lines to split first (Shift-click for a range, Command-A for all)");
        return false;
    }
    std::vector<int> produced;
    if (!lyricManager->splitWords(lines, &produced))
    {
        if (onNotice) onNotice(lines.size() == 1 ? "Split words: the line is one word already" : "Split words: the selected lines are one word each already");
        return false;
    }
    const int lineCount = (int)lines.size();
    selectedRows = produced;
    selectedRow = produced.empty() ? 0 : produced.front();
    anchorRow = selectedRow;
    rebuildRows();
    if (onSelectionChanged) onSelectionChanged(selectedRow);
    if (onLyricsChanged) onLyricsChanged();
    if (onNotice)
        onNotice("Split " + juce::String(lineCount) + (lineCount == 1 ? " line" : " lines") + " into " + juce::String((int)produced.size())
                 + " words, each on its own line (Undo puts them back)");
    return true;
}

bool LyricLineEditorComponent::splitSelectedInTwo()
{
    if (lyricManager == nullptr) return false;
    commitPendingText();
    std::vector<std::pair<int, int>> splits;
    for (const int r : selectedRows)
        if (r >= 0 && r < lyricManager->getNumEvents())
            if (const int words = balancedSplit(lyricManager->getEvents()[(size_t)r].text); words > 0) splits.push_back({ r, words });
    std::vector<int> produced;
    if (splits.empty() || !lyricManager->splitLines(splits, &produced))
    {
        if (onNotice) onNotice("Split line: the selected lines are too short to split");
        return false;
    }
    selectedRows = produced;
    selectedRow = produced.front();
    anchorRow = selectedRow;
    rebuildRows();
    if (onSelectionChanged) onSelectionChanged(selectedRow);
    if (onLyricsChanged) onLyricsChanged();
    if (onNotice)
        onNotice("Split " + juce::String((int)splits.size()) + (splits.size() == 1 ? " line" : " lines")
                 + " in two; each one's time is shared by length (Undo joins them again)");
    return true;
}

void LyricLineEditorComponent::updateSplitTooltip()
{
    const int count = (int)selectedRows.size();
    splitWordsButton.setTooltip(juce::String("Put each word of ")
                                + (count > 1 ? "the " + juce::String(count) + " selected lines" : juce::String("the selected line"))
                                + " on its own line (no other line). Command-click (Ctrl-click) picks more lines, Shift-click a range, "
                                  "Command-A all. Split lines become untimed so you can record word-by-word cues; Undo restores them.");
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
    selectedRows.clear();
    anchorRow = selectedRow;
    updateRowHighlights();

    if (changed && onSelectionChanged)
        onSelectionChanged(-1);
}

void LyricLineEditorComponent::updateRowHighlights()
{
    // (Only the highlight: a row's accessible text and tooltip do not say
    // whether it is selected, and are made when its line changes. Remade for
    // every row here, each Down-arrow tap of a long word-level script did
    // tens of thousands of string operations.)
    for (int i = 0; i < (int)rows.size(); ++i)
        rows[i].numberBtn->setSelected(isRowSelected(i));
    addRowWidgets.numberBtn->setSelected(selectedRow == (int)rows.size());
    updateSplitTooltip();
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
    juce::String tip = timingStatus;
    if (event.section.isNotEmpty()) tip << "  /  " << event.section;
    if (isHardToRead(event))
    {
        const double speed = readingSpeed(event);
        tip << "  /  Hard to read: " << event.text.trim().length() << " characters"
            << (speed > 0.0 ? " in " + juce::String(event.duration, 1) + " s (" + juce::String(juce::roundToInt(speed)) + " per second)"
                            : juce::String())
            << ". Click the ! or right-click > Split line";
    }
    if (event.marks.isNotEmpty())
    {
        auto words = juce::StringArray::fromTokens(event.text, false);
        words.removeEmptyStrings();
        juce::StringArray marked;
        for (int w = 0; w < words.size(); ++w)
            if (const auto flag = wordMark(event.marks, w); flag != 0)
                marked.add((flag == 'e' ? "emphasize " : flag == 'h' ? "hold " : "hide ") + words[w]);
        if (!marked.isEmpty()) tip << "  /  " << marked.joinIntoString(", ");
    }
    tip << "  /  Right-click for sections, word marks and split";
    rows[index].textEditor->setTooltip(tip);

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

// --- Line menu -----------------------------------------------------------------------------

namespace
{
const juce::StringArray sectionPresets { "Intro", "Verse", "Pre-chorus", "Chorus", "Bridge", "Outro" };
}

void LyricLineEditorComponent::addLineMenuItems(juce::PopupMenu& menu, int row)
{
    if (lyricManager == nullptr || row < 0 || row >= lyricManager->getNumEvents()) return;
    const auto& event = lyricManager->getEvents()[(size_t)row];

    juce::PopupMenu sections;
    for (int i = 0; i < sectionPresets.size(); ++i)
        sections.addItem(menuBase + i, sectionPresets[i], true,
                         event.section.startsWith(sectionPresets[i]) && event.section.length() <= sectionPresets[i].length() + 3);
    sections.addItem(menuBase + 90, "Custom name...");
    sections.addItem(menuBase + 91, "No section", event.section.isNotEmpty());
    sections.addSeparator();
    sections.addItem(menuBase + 92, "Suggest sections from repeated lines");
    sections.addItem(menuBase + 93, "Clear every section");
    menu.addSubMenu("Section starts here", sections);

    auto words = juce::StringArray::fromTokens(event.text, false);
    words.removeEmptyStrings();
    juce::PopupMenu wordMenu;
    for (int w = 0; w < juce::jmin(24, words.size()); ++w)
    {
        const auto flag = wordMark(event.marks, w);
        juce::PopupMenu one;
        one.addItem(menuBase + 1000 + w * 10 + 1, "Emphasize (bigger, brighter)", true, flag == 'e');
        one.addItem(menuBase + 1000 + w * 10 + 2, "Hold the note (Melisma)", true, flag == 'h');
        one.addItem(menuBase + 1000 + w * 10 + 3, "Hide", true, flag == 'x');
        one.addItem(menuBase + 1000 + w * 10 + 4, "No mark", flag != 0);
        const juce::String mark = flag == 'e' ? "  (emphasized)" : flag == 'h' ? "  (held)" : flag == 'x' ? "  (hidden)" : "";
        wordMenu.addSubMenu(words[w] + mark, one);
    }
    menu.addSubMenu("Mark a word", wordMenu, words.size() > 0);

    // With several lines selected (this one among them), In two splits each of them.
    const bool several = selectedRows.size() > 1 && isRowSelected(row);
    juce::PopupMenu split;
    if (several)
        split.addItem(menuBase + 2000, "The " + juce::String((int)selectedRows.size()) + " selected lines, each in two evenly");
    else
        split.addItem(menuBase + 2000, "In two, evenly", words.size() >= 2);
    split.addSeparator();
    for (int k = 1; k < juce::jmin(24, words.size()); ++k)
        split.addItem(menuBase + 2000 + k, juce::String(several ? "This line after \"" : "After \"") + words[k - 1] + "\"");
    menu.addSubMenu(several ? "Split lines" : isHardToRead(event) ? "Split line (hard to read in time)" : "Split line", split,
                    several || words.size() >= 2);
    if (rows.size() > 1) menu.addItem(menuBase + 3001, "Select every line", (int)selectedRows.size() < (int)rows.size());
    menu.addItem(menuBase + 3000, "Clear this line's timing", event.startTime >= 0.0);
}

void LyricLineEditorComponent::showLineMenu(int row)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    addLineMenuItems(menu, row);
    juce::Component::SafePointer<LyricLineEditorComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, row](int choice)
    {
        if (safe != nullptr && choice >= menuBase) safe->performLineMenuAction(row, choice);
    });
}

void LyricLineEditorComponent::performLineMenuAction(int row, int id)
{
    if (lyricManager == nullptr || row < 0 || row >= lyricManager->getNumEvents()) return;
    commitPendingText();
    const int item = id - menuBase;
    const auto& event = lyricManager->getEvents()[(size_t)row];
    if (item >= 0 && item < sectionPresets.size())
    {
        auto name = sectionPresets[item];
        if (name == "Verse")
        {
            // Verse 1, Verse 2...: numbered by the verses before this line.
            juce::StringArray seen;
            for (int i = 0; i < row; ++i)
                if (const auto& s = lyricManager->getEvents()[(size_t)i].section; s.startsWith("Verse")) seen.addIfNotAlreadyThere(s);
            name << " " << (seen.size() + 1);
        }
        setSectionFrom(row, name);
    }
    else if (item == 90)
    {
        auto* window = new juce::AlertWindow("Section name", "Name the section that starts at line " + juce::String(row + 1) + ".",
                                             juce::MessageBoxIconType::NoIcon, this);
        window->setLookAndFeel(&getLookAndFeel());
        window->addTextEditor("name", event.section.isNotEmpty() ? event.section : juce::String("Hook"), "Section");
        window->addButton("Set section", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<LyricLineEditorComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, row](int result)
        {
            const auto name = window->getTextEditorContents("name").trim();
            if (safe != nullptr && result == 1 && name.isNotEmpty()) safe->setSectionFrom(row, name);
        }), true);
    }
    else if (item == 91) setSectionFrom(row, {});
    else if (item == 92) suggestSectionsFromRepeats();
    else if (item == 93)
    {
        juce::StringArray none;
        for (int i = 0; i < lyricManager->getNumEvents(); ++i) none.add({});
        lyricManager->setSections(none);
        rebuildRows();
        if (onLyricsChanged) onLyricsChanged();
    }
    else if (item >= 1000 && item < 2000)
    {
        const int word = (item - 1000) / 10, choice = (item - 1000) % 10;
        const juce::juce_wchar flag = choice == 1 ? 'e' : choice == 2 ? 'h' : choice == 3 ? 'x' : 0;
        lyricManager->setMarks(row, withWordMark(event.marks, word, flag));
        updateAccessibilityForRow(row);
        listContent.repaint();
        if (onLyricsChanged) onLyricsChanged();
        if (onNotice && flag == 'e') onNotice("Emphasized words grow and brighten: set how much under Type & layout > Emphasis");
        if (onNotice && flag == 'h') onNotice("The held word stretches when Melisma is on (Words > Melisma)");
    }
    else if (item == 2000 && selectedRows.size() > 1 && isRowSelected(row))
        splitSelectedInTwo();
    else if (item >= 2000 && item < 3000)
        splitRow(row, item == 2000 ? balancedSplit(event.text) : item - 2000);
    else if (item == 3001)
        selectAllRows();
    else if (item == 3000)
    {
        lyricManager->clearTiming(row);
        rebuildRows();
        if (onLyricsChanged) onLyricsChanged();
    }
}

void LyricLineEditorComponent::setSectionFrom(int row, const juce::String& name)
{
    if (lyricManager == nullptr || row < 0 || row >= lyricManager->getNumEvents()) return;
    const auto& events = lyricManager->getEvents();
    juce::StringArray sections;
    for (const auto& event : events) sections.add(event.section);
    // From this line until the section changes (to the end, if nothing is tagged after it).
    const auto original = sections[row];
    for (int i = row; i < sections.size() && sections[i] == original; ++i)
        sections.set(i, name);
    lyricManager->setSections(sections);
    rebuildRows();
    if (onLyricsChanged) onLyricsChanged();
}

bool LyricLineEditorComponent::suggestSectionsFromRepeats()
{
    if (lyricManager == nullptr) return false;
    const auto suggested = suggestSections(lyricManager->getEvents());
    if (suggested.isEmpty())
    {
        if (onNotice) onNotice("No repeated lines found: tag sections by right-clicking the first line of each");
        return false;
    }
    lyricManager->setSections(suggested);
    rebuildRows();
    if (onLyricsChanged) onLyricsChanged();
    juce::StringArray names;
    for (const auto& name : suggested) names.addIfNotAlreadyThere(name);
    if (onNotice) onNotice("Suggested sections: " + names.joinIntoString(", ") + ". Right-click a line to change one");
    return true;
}

void LyricLineEditorComponent::splitRow(int row, int wordsInFirst)
{
    if (lyricManager == nullptr || wordsInFirst <= 0) return;
    commitPendingText();
    if (lyricManager->splitLine(row, wordsInFirst))
    {
        rebuildRows();
        selectRow(row + 1, false);
        if (onLyricsChanged) onLyricsChanged();
        if (onNotice) onNotice("Split line " + juce::String(row + 1) + " in two; its time is shared by length");
    }
}
