#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// JUCE handles most platform editing shortcuts, but does not implement the
// macOS Command-Backspace convention for its custom text fields.
class LyricTextEditor : public juce::TextEditor
{
public:
    using juce::TextEditor::TextEditor;

    bool keyPressed(const juce::KeyPress& key) override
    {
       #if JUCE_MAC
        if (!isReadOnly() && key.isKeyCode(juce::KeyPress::backspaceKey)
            && key.getModifiers().isCommandDown()
            && !key.getModifiers().isAltDown())
        {
            newTransaction();
            // A selected range wins, as with normal Backspace. Otherwise select
            // back to the start of this line, preserving text after the caret.
            if (getHighlightedRegion().isEmpty())
                moveCaretToStartOfLine(true);
            insertTextAtCaret({});
            newTransaction();
            return true;
        }
       #endif
        return juce::TextEditor::keyPressed(key);
    }
};

class LyricEditableLabel : public juce::Label
{
public:
    using juce::Label::Label;

    juce::TextEditor* createEditorComponent() override
    {
        auto* editor = new LyricTextEditor(getName());
        editor->applyFontToAllText(getLookAndFeel().getLabelFont(*this));
        copyAllExplicitColoursTo(*editor);
        const auto copyEditorColour = [this, editor](int source, int target)
        {
            if (isColourSpecified(source) || getLookAndFeel().isColourSpecified(source))
                editor->setColour(target, findColour(source));
        };
        copyEditorColour(textWhenEditingColourId, juce::TextEditor::textColourId);
        copyEditorColour(backgroundWhenEditingColourId, juce::TextEditor::backgroundColourId);
        copyEditorColour(outlineWhenEditingColourId, juce::TextEditor::focusedOutlineColourId);
        return editor;
    }
};
