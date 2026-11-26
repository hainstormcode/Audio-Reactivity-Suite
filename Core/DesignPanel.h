#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookControls.h"
#include "LookAdvice.h"
#include "PaletteTools.h"
#include "ColourPicker.h"
#include <array>
#include <map>
#include <set>

class NonScrollSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;
    std::function<void()> onContextMenu;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            viewport->mouseWheelMove(e.getEventRelativeTo(viewport), wheel);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onContextMenu) { onContextMenu(); return; }
        juce::Slider::mouseDown(e);
    }
};

// A keyframe diamond (Timing Lab's Clip Effects): hollow when the setting is
// not keyframed, outlined when it is, filled when a key is at the playhead.
class KeyDiamond final : public juce::Button
{
public:
    KeyDiamond() : juce::Button("Keyframe") { setTooltip("Keyframes: click to key this setting at the playhead (or remove the key there)"); }
    // Right-click: a menu to clear every key of the setting (set: shown when keyframed).
    std::function<void()> onClearAll;
    void setState(int newState)
    {
        if (newState == state) return;
        state = newState;
        setTooltip(state == 0 ? "Keyframe this setting: a key at the playhead (then each change at another moment keys it there)"
                   : state == 2 ? "A key at the playhead: click to remove it (right-click: clear all its keyframes)"
                                : "Keyframed: click to add a key at the playhead (right-click: clear all its keyframes)");
        repaint();
    }
    void clicked(const juce::ModifierKeys& modifiers) override
    {
        if (!modifiers.isPopupMenu())
        {
            if (onClick) onClick();
            return;
        }
        juce::PopupMenu menu;
        menu.addItem(1, "Clear all keyframes of this setting", state != 0 && onClearAll != nullptr);
        juce::Component::SafePointer<KeyDiamond> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int choice)
        {
            if (safe != nullptr && choice == 1 && safe->onClearAll) safe->onClearAll();
        });
    }
    int getState() const { return state; }
    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        const auto box = getLocalBounds().toFloat().withSizeKeepingCentre(10.0f, 10.0f);
        juce::Path diamond;
        diamond.addQuadrilateral(box.getCentreX(), box.getY(), box.getRight(), box.getCentreY(), box.getCentreX(), box.getBottom(), box.getX(),
                                 box.getCentreY());
        const auto colour = state == 0 ? juce::Colour(0xff8a8f9c) : juce::Colour(0xffa98bff);
        if (state == 2) { g.setColour(colour); g.fillPath(diamond); }
        g.setColour(colour.withAlpha(over || down ? 1.0f : state == 0 ? 0.55f : 0.9f));
        g.strokePath(diamond, juce::PathStrokeType(1.3f));
    }

private:
    int state = 0;
};

// A text field (with Cmd-Backspace) that only takes keyboard focus when
// clicked: moving around the editor never lands in it (and highlights it)
// on its own.
class ClickToFocusEditor : public LyricTextEditor
{
public:
    ClickToFocusEditor() { setWantsKeyboardFocus(false); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        setWantsKeyboardFocus(true);
        grabKeyboardFocus();
        LyricTextEditor::mouseDown(e);
    }
    void focusLost(FocusChangeType cause) override
    {
        LyricTextEditor::focusLost(cause);
        setWantsKeyboardFocus(false);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        // With a selection, Left or Right (without Shift) collapses it to
        // that edge, as in macOS text fields, instead of moving one step
        // past the caret end of the selection.
        const auto mods = key.getModifiers();
        const bool left = key.isKeyCode(juce::KeyPress::leftKey), right = key.isKeyCode(juce::KeyPress::rightKey);
        const auto selection = getHighlightedRegion();
        if ((left || right) && !selection.isEmpty() && !mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown())
        {
            setCaretPosition(left ? selection.getStart() : selection.getEnd());
            return true;
        }
        return LyricTextEditor::keyPressed(key);
    }
};

// Preview-only view options set from the look stack: solo one effect, or
// hide one page (before/after). Never saved, never sent to the host.
struct PreviewOverride
{
    int soloPage = -1;    // LookPage index, or -1.
    bool operator==(const PreviewOverride&) const = default;
};

// The Design panel: the look stack. Its home page lists every stage of the
// look in render order (Words, Colour, Medium, Visualizers, Light, Lens, Scene
// & frame, Movement; the Quick stage's macros are in the app bar, see
// QuickMacros.h) with the pages in each; a page holds that part's
// controls. Controls explain themselves when they currently do nothing, and
// every control has a right-click menu (reset, pulse on beat, follow a band).
class DesignPanel : public juce::Component, private juce::Timer
{
public:
    static constexpr int stackPageId = 100;
    static int pageId(LookPage page) { return (int)page + 1; }

    DesignPanel();
    ~DesignPanel() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;

    void attachToParameters(juce::AudioProcessorValueTreeState& apvts);
    void detachFromParameters();
    // Shows values that changed without a host parameter change (the
    // processor's look layer after entering a snapshot). Nothing is sent.
    void showValues(const std::function<float(const juce::String&)>& valueFor);

    int getContentHeight() const;
    // Page IDs: the look stack is 100; pages are pageId(LookPage).
    void showPage(int id);
    int getPageId() const;
    // Where the viewport should scroll after a page change: the top of a
    // page, or back to where the look stack was.
    int getScrollTarget() const { return currentPage == stackPageId ? stackScroll : 0; }
    // Refreshes dots and badges (cheap; call often).
    void refreshCreativeList();
    // Opens the page holding this control, scrolls it into view and outlines
    // it with a border that pulses and fades out over five seconds.
    void revealControl(const juce::String& paramId);

    // Randomise the look (or one stage), or vary it a little.
    void randomise(int stage = -1);
    void vary();

    PreviewOverride getPreviewOverride() const;
    // Before/after: while held, the preview hides the open page's effect.

    // Whether a page is offered (the filter: a clip's pages, or the project's).
    bool showsPage(LookPage page) const { return pageShown(page); }

    // Value shown for a control (the look being edited).
    float valueOf(const juce::String& id) const;
    // Sets a control through the host (one gesture), like a slider drag.
    void setControl(const juce::String& id, float value);

    std::function<void(const juce::File&)> onCustomFontSelected;
    // The Typeface row was clicked: open the font browser (FontBrowser.h) on
    // the font in use, and pass its choice to chooseFont / chooseFontFile.
    std::function<void(int currentChoice)> onBrowseFonts;
    // Uses a font (a font_choice), as one edit.
    void chooseFont(int choice);
    // Loads a font file as the custom font (onCustomFontSelected) and uses it.
    void chooseFontFile(const juce::File& file);
    std::function<void()> onLayoutChanged;   // Page changed: resize and scroll to the top.
    std::function<void()> onHeightChanged;   // Same page, different height.
    std::function<void()> onDifferentPerSection;
    std::function<void(const juce::String&)> onNotice;
    // Every value the user sets here, for the entered snapshot (see
    // LyricVSTAudioProcessor::setLayerValue).
    std::function<void(const juce::String& id, float value)> onEdit;
    // Search (the field is on top of the Design column): the look stack lists matching
    // pages and controls; choosing one clears the search.
    void setSearchText(const juce::String& text);
    std::function<void()> onSearchCleared;
    // A control that is not on the Design panel was chosen from the search
    // (the quick macros, in the app bar): show it where it is.
    std::function<void(const juce::String& id)> onRevealToolbarControl;
    // Opens a control's right-click menu (reset, pulse on beat, follow a
    // band), for a control shown elsewhere too (the app bar's macros).
    void showMenuFor(const juce::String& id)
    {
        if (const auto* control = findControl(id)) showControlMenu(*control);
    }
    // A colour swatch was clicked: open the picker for it.
    std::function<void(const ColourSpec&)> onPickColour;
    // Colour grade: the project's .cube LUT.
    std::function<void()> onLoadLut, onClearLut;
    // Font spam's "Fonts in the cycle" was clicked: open the font browser as
    // its list (FontBrowser::Setup::spamList).
    std::function<void()> onBrowseSpamFonts;
    // How many fonts Font spam cycles through, on its button.
    void showSpamFontCount();
    void setLutName(const juce::String& name);

    // Timing Lab: which pages and controls this panel shows (Clip Effects
    // shows a clip's, Project Design the project's). Randomise, Vary and the
    // search keep to them too. Unset: every one.
    void setFilter(std::function<bool(LookPage)> pages, std::function<bool(const LookControl&)> controls);
    // Timing Lab: the stage a page is listed under on the stack (unset: its own).
    std::function<LookStage(LookPage)> stageOf;
    // Timing Lab: no "Colours from an image" on the Colour page.
    void setShowsImagePalette(bool shown) { showsImagePalette = shown; }

    // Timing Lab: keyframes. Set, each slider has a diamond before it (its
    // state: 0 none, 1 keyframed, 2 a key at the playhead); clicked, it is told.
    std::function<int(const juce::String& id)> keyframeState;
    std::function<void(const juce::String& id)> onKeyframeClicked;
    // Right-click > Clear all keyframes of this setting.
    std::function<void(const juce::String& id)> onKeyframesCleared;
    // The diamonds' states again (the playhead moved, a key changed).
    void refreshKeyframes();

private:
    class StackRow;
    class StageHeader;
    class ResultRow;
    class BackButton;
    struct ControlRow;

    juce::AudioProcessorValueTreeState* parameters = nullptr;
    std::function<bool(LookPage)> pageFilter;
    std::function<bool(const LookControl&)> controlFilter;
    bool pageShown(LookPage shown) const { return !pageFilter || pageFilter(shown); }
    LookStage stageFor(LookPage shown) const;
    bool controlShown(const LookControl& control) const
    {
        return pageShown(control.page) && (!controlFilter || controlFilter(control));
    }
    bool rowShown(const ControlRow& row) const;
    bool stageShown(LookStage stage) const;
    int currentPage = stackPageId;
    std::vector<std::unique_ptr<ControlRow>> rows;
    std::map<juce::String, ControlRow*> rowById;
    std::vector<std::unique_ptr<StackRow>> stackRows;
    std::vector<std::unique_ptr<StageHeader>> stageHeaders;
    std::vector<std::unique_ptr<ResultRow>> results, staleResults;
    std::unique_ptr<BackButton> backButton;
    std::unique_ptr<class AudioRoutesList> audioRoutes;
    // Colour grade: the curves as a graph (CurveEditor.h), over their sliders.
    std::unique_ptr<class CurveEditor> curveEditor;
    static constexpr int curveEditorHeight = 190;
    ClickToFocusEditor search;
    int stackScroll = 0; // Where the look stack was scrolled, restored by Back.
    juce::TextButton randomiseButton { "Randomize" }, varyButton { "Vary" };
    // Colour grade: load or clear the project's .cube LUT.
    juce::TextButton lutButton { "Load .cube LUT..." }, lutClearButton { "Clear" };
    // Font spam's list of fonts (its page): opens the font browser on it.
    juce::TextButton spamFontsButton { "Fonts in the cycle..." };
    juce::String lutName;
    static constexpr int lutHeight = 34;
    // Colour page: a palette from an image.
    juce::TextButton fromImageButton { "Colors from an image..." };
    bool showsImagePalette = true;
    std::unique_ptr<juce::FileChooser> imageChooser;
    void applyPalette(const struct PaletteTools::Palette& palette, const juce::String& what);
    void chooseImagePalette();
    int soloPage = -1;
    juce::Random random;

    juce::String highlightedControl;
    double highlightStart = 0.0;
    static constexpr double highlightSeconds = 5.0;

    bool onStack() const { return currentPage == stackPageId; }
    LookPage page() const { return (LookPage)(currentPage - 1); }
    void addControl(const LookControl* control);
    void addFontRow();
    void showFont(ControlRow& row, int choice);
    ControlRow* rowFor(const juce::String& id) const;
    bool rowVisible(const ControlRow& row) const;
    void updateVisibility();
    void rebuildResults();
    void showControlMenu(const LookControl& control);
    void addPulse(const LookControl& control, int source, int rate);
    void toggleBypass(const LookPageInfo& info);
    std::vector<float> pageValues(LookPage page) const;
    float defaultOf(const LookControl& control) const;
    // Pages switched on from their dot, with their values right after: if
    // nothing changed, the next click restores the defaults.
    std::map<int, std::vector<float>> triedPages;
    juce::Rectangle<int> controlBounds(const juce::String& paramId) const;
    void timerCallback() override;
    // Walks the visible content top to bottom; drives layout, painting and height.
    struct Layout
    {
        std::function<void(juce::Rectangle<int>)> header, description, buttons, palette, routes, lut, spamFonts, curves;
        std::function<void(StageHeader&, juce::Rectangle<int>)> stage;
        std::function<void(StackRow&, juce::Rectangle<int>)> stackRow;
        std::function<void(ResultRow&, juce::Rectangle<int>)> result;
        std::function<void(ControlRow&, juce::Rectangle<int>, const juce::String& section)> control;
    };
    int walk(const Layout& layout) const;

    static constexpr int padding = 6;
    static constexpr int searchHeight = 30;
    static constexpr int buttonRowHeight = 30;
    static constexpr int stageHeight = 46;
    static constexpr int stackRowHeight = 46;
    static constexpr int resultHeight = 34;
    static constexpr int backRowHeight = 34;
    static constexpr int descriptionHeight = 24;
    static constexpr int paletteHeight = 32;
    static constexpr int sectionHeight = 24;
    static constexpr int rowHeight = 40;
    static constexpr int audioRoutesHeight = 168;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DesignPanel)
};
