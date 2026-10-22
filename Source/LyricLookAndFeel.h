#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "LyricTextEditor.h"
#include <cmath>
#include <map>

// Shared design tokens for every editor surface. Centralizing these keeps the
// native UI cohesive as new controls and states are added.
namespace LyricTheme
{
inline const juce::Colour canvas       { 0xff0a0b0f };
inline const juce::Colour panel        { 0xff111318 };
inline const juce::Colour raised       { 0xff181b22 };
inline const juce::Colour elevated     { 0xff20242d };
inline const juce::Colour border       { 0xff2a2f3a };
inline const juce::Colour borderSoft   { 0xff1d2027 };
inline const juce::Colour text         { 0xfff2f3f5 };
inline const juce::Colour muted        { 0xff9298a3 };
inline const juce::Colour subtle       { 0xff626975 };
inline const juce::Colour accent       { 0xff9387ff };
inline const juce::Colour accentBlue   { 0xff62c8ff };
inline const juce::Colour success      { 0xff65dca3 };
inline const juce::Colour warning      { 0xffffc56e };
inline const juce::Colour danger       { 0xffff6f82 };

// A steady colour per snapshot slot, shared by the snapshot strip and the
// timeline's Blend lane.
inline juce::Colour snapshotColour(int index)
{
    static const juce::Colour colours[] { juce::Colour(0xff9387ff), juce::Colour(0xff62c8ff), juce::Colour(0xffff8fb1),
                                          juce::Colour(0xff65dca3), juce::Colour(0xffffc56e), juce::Colour(0xffc39bff) };
    return colours[(size_t)juce::jmax(0, index) % 6];
}

// A steady colour per song section name (chorus, verse 2, ...), shared by
// the script and the timeline.
inline juce::Colour sectionColour(const juce::String& section)
{
    const auto key = section.toLowerCase().upToFirstOccurrenceOf(" ", false, false);
    if (key == "chorus") return juce::Colour(0xffff8fb1);
    if (key == "verse") return juce::Colour(0xff7cc4ff);
    if (key == "bridge") return juce::Colour(0xffffc56e);
    if (key == "intro" || key == "outro") return juce::Colour(0xff9ce0b8);
    if (key == "pre-chorus") return juce::Colour(0xffc39bff);
    const auto hue = (float)(key.hashCode() & 0xffff) / 65535.0f;
    return juce::Colour::fromHSV(hue, 0.45f, 0.95f, 1.0f);
}
}

class LyricLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LyricLookAndFeel()
    {
       #if JUCE_WINDOWS
        // Opaque, and no drop-shadow windows (getMenuWindowFlags): on Windows a
        // translucent menu is a layered window with four blurred shadow windows
        // built on every open, which made menus open about half a second late.
        setColour(juce::PopupMenu::backgroundColourId, LyricTheme::panel);
       #else
        setColour(juce::PopupMenu::backgroundColourId, LyricTheme::panel.withAlpha(0.99f)); // Non-opaque: rounded corners.
       #endif
        setColour(juce::PopupMenu::textColourId, LyricTheme::text);
        setColour(juce::PopupMenu::headerTextColourId, LyricTheme::muted);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, LyricTheme::accent.withAlpha(0.24f));
        setColour(juce::PopupMenu::highlightedTextColourId, LyricTheme::text);
        setColour(juce::AlertWindow::backgroundColourId, LyricTheme::panel);
        setColour(juce::AlertWindow::textColourId, LyricTheme::text);
        setColour(juce::AlertWindow::outlineColourId, LyricTheme::border);
        setColour(juce::TooltipWindow::backgroundColourId, LyricTheme::elevated);
        setColour(juce::TooltipWindow::textColourId, LyricTheme::text);
        setColour(juce::TooltipWindow::outlineColourId, LyricTheme::border);
        setColour(juce::ScrollBar::thumbColourId, LyricTheme::subtle.withAlpha(0.72f));
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
        setColour(juce::TextEditor::textColourId, LyricTheme::text);
        setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
        setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
        setColour(juce::TextEditor::highlightColourId, LyricTheme::accent.withAlpha(0.3f));
        setColour(juce::CaretComponent::caretColourId, LyricTheme::accentBlue);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& background,
                              bool highlighted, bool down) override
    {
        auto colour = background;
        if (!button.isEnabled())
            colour = colour.withMultipliedAlpha(0.34f);
        else if (down)
            colour = colour.darker(0.13f);
        else if (highlighted)
            colour = colour.brighter(background.getPerceivedBrightness() < 0.25f ? 0.09f : 0.045f);

        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const auto radius = juce::jmin(7.0f, bounds.getHeight() * 0.24f);
        g.setColour(colour);
        g.fillRoundedRectangle(bounds, radius);

        const bool isStrongAction = background == LyricTheme::accent
                                 || background == LyricTheme::accentBlue
                                 || background == LyricTheme::danger;
        if (!isStrongAction || highlighted)
        {
            g.setColour((highlighted ? LyricTheme::text : LyricTheme::border)
                            .withAlpha(highlighted ? 0.23f : 0.72f));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
        }

        if (button.hasKeyboardFocus(true))
        {
            g.setColour(LyricTheme::accent.withAlpha(0.72f));
            g.drawRoundedRectangle(bounds.reduced(2.0f), juce::jmax(2.0f, radius - 2.0f), 1.0f);
        }
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return juce::Font(juce::FontOptions(juce::jmin(12.5f, buttonHeight * 0.39f),
                                             juce::Font::bold));
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override
    {
        return juce::Font(juce::FontOptions(12.0f));
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font(juce::FontOptions(12.5f));
    }

    // Menus float over the editor as their own windows, so they carry the
    // same panel/border/accent language rather than JUCE's stock grey.
    int getPopupMenuBorderSize() override { return 5; }

   #if JUCE_WINDOWS
    int getMenuWindowFlags() override { return 0; }
   #endif

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height);
       #if JUCE_WINDOWS
        // An opaque window: every pixel is painted, corners included.
        g.fillAll(LyricTheme::panel);
        g.setColour(LyricTheme::border);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.0f);
       #else
        g.setColour(LyricTheme::panel);
        g.fillRoundedRectangle(bounds, 8.0f);
        g.setColour(LyricTheme::border);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);
       #endif
    }

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int,
                                   int& idealWidth, int& idealHeight) override
    {
        if (isSeparator) { idealWidth = 40; idealHeight = 11; return; }
        idealHeight = 28;
        // Measured once per text: a long list (the looks) is sized again on every open.
        if (const auto known = popupTextWidths.find(text); known != popupTextWidths.end())
        {
            idealWidth = known->second;
            return;
        }
        idealWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(getPopupMenuFont(), text)) + 62;
        if (popupTextWidths.size() < 2000) popupTextWidths.emplace(text, idealWidth);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                           bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColour) override
    {
        juce::ignoreUnused(icon);
        if (isSeparator)
        {
            g.setColour(LyricTheme::borderSoft.brighter(0.25f));
            g.fillRect(area.reduced(12, 0).withSizeKeepingCentre(area.getWidth() - 24, 1));
            return;
        }
        auto row = area.toFloat().reduced(1.0f, 1.0f);
        if (isHighlighted && isActive)
        {
            g.setColour(LyricTheme::accent.withAlpha(0.2f));
            g.fillRoundedRectangle(row, 5.0f);
        }
        auto content = area.reduced(12, 0);
        auto mark = content.removeFromLeft(16).toFloat();
        if (isTicked)
        {
            g.setColour(LyricTheme::accent);
            g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(mark.getCentre()));
        }
        content.removeFromLeft(6);
        if (hasSubMenu)
        {
            const auto arrow = content.removeFromRight(14).toFloat().getCentre();
            juce::Path chevron;
            chevron.startNewSubPath(arrow.x - 2.0f, arrow.y - 4.0f);
            chevron.lineTo(arrow.x + 2.0f, arrow.y);
            chevron.lineTo(arrow.x - 2.0f, arrow.y + 4.0f);
            g.setColour(isHighlighted ? LyricTheme::text : LyricTheme::muted);
            g.strokePath(chevron, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
        }
        auto colour = textColour != nullptr ? *textColour : LyricTheme::text;
        if (!isActive) colour = LyricTheme::subtle;
        g.setColour(colour);
        g.setFont(getPopupMenuFont());
        g.drawFittedText(text, content, juce::Justification::centredLeft, 1);
        if (shortcutKeyText.isNotEmpty())
        {
            g.setColour(LyricTheme::subtle);
            g.drawText(shortcutKeyText, content, juce::Justification::centredRight, true);
        }
    }

    void fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                   juce::TextEditor& editor) override
    {
        g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle(0.5f, 0.5f, (float)width - 1.0f,
                               (float)height - 1.0f, 6.0f);
    }

    void drawTextEditorOutline(juce::Graphics& g, int width, int height,
                                juce::TextEditor& editor) override
    {
        if (!editor.isEnabled()) return;
        g.setColour(editor.findColour(editor.hasKeyboardFocus(true)
            ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
        g.drawRoundedRectangle(0.5f, 0.5f, (float)width - 1.0f,
                               (float)height - 1.0f, 6.0f, 1.0f);
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override
    {
        class SliderLabel final : public LyricEditableLabel
        {
        public:
            void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
            std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
            {
                return createIgnoredAccessibilityHandler(*this);
            }
        };
        auto defaults = std::unique_ptr<juce::Label>(LookAndFeel_V4::createSliderTextBox(slider));
        auto* label = new SliderLabel();
        defaults->copyAllExplicitColoursTo(*label);
        label->setKeyboardType(juce::TextInputTarget::decimalKeyboard);
        label->setFont(juce::FontOptions(11.5f));
        label->setJustificationType(juce::Justification::centred);
        return label;
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override
    {
        juce::ignoreUnused(buttonX, buttonY, buttonW, buttonH);
        auto bounds = juce::Rectangle<float>(0.5f, 0.5f, (float)width - 1.0f, (float)height - 1.0f);
        const auto background = box.findColour(juce::ComboBox::backgroundColourId);
        g.setColour(box.isEnabled() ? background : background.withMultipliedAlpha(0.45f));
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour((isDown ? LyricTheme::accent : box.findColour(juce::ComboBox::outlineColourId))
                        .withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.45f));
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);

        const float centreX = (float)width - 15.0f;
        const float centreY = (float)height * 0.5f;
        juce::Path arrow;
        arrow.startNewSubPath(centreX - 3.5f, centreY - 1.5f);
        arrow.lineTo(centreX, centreY + 2.0f);
        arrow.lineTo(centreX + 3.5f, centreY - 1.5f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId)
                        .withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.4f));
        g.strokePath(arrow, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(11, 1, box.getWidth() - 32, box.getHeight() - 2);
        label.setFont(juce::FontOptions(12.0f));
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                             minSliderPos, maxSliderPos, style, slider);
            return;
        }

        const float centreY = (float)y + (float)height * 0.5f;
        auto track = juce::Rectangle<float>((float)x, centreY - 1.25f,
                                            (float)width, 2.5f);
        const float enabledAlpha = slider.isEnabled() ? 1.0f : 0.35f;
        if ((bool)slider.getProperties().getWithDefault("hueTrack", false))
        {
            juce::ColourGradient rainbow(juce::Colour::fromHSV(0.0f, 0.65f, 0.85f, enabledAlpha),
                track.getX(), centreY, juce::Colour::fromHSV(1.0f, 0.65f, 0.85f, enabledAlpha),
                track.getRight(), centreY, false);
            for (int stop = 1; stop < 6; ++stop)
                rainbow.addColour(stop / 6.0, juce::Colour::fromHSV(stop / 6.0f, 0.65f, 0.85f, enabledAlpha));
            g.setGradientFill(rainbow);
            g.fillRoundedRectangle(track, 1.25f);
        }
        else if ((bool)slider.getProperties().getWithDefault("bipolar", false))
        {
            // A control whose middle is "as set" (-100% to +100%): filled
            // from the middle to the thumb, with a tick at the middle.
            g.setColour(LyricTheme::border.withAlpha(0.9f * enabledAlpha));
            g.fillRoundedRectangle(track, 1.25f);
            const float middle = track.getCentreX();
            const float thumb = juce::jlimit(track.getX(), track.getRight(), sliderPos);
            g.setColour(slider.findColour(juce::Slider::trackColourId).withMultipliedAlpha(enabledAlpha));
            g.fillRoundedRectangle(track.withLeft(juce::jmin(middle, thumb)).withRight(juce::jmax(middle, thumb)), 1.25f);
            g.setColour(LyricTheme::muted.withMultipliedAlpha(enabledAlpha));
            g.fillRect(juce::Rectangle<float>(1.0f, 7.0f).withCentre({ middle, centreY }));
        }
        else
        {
            g.setColour(LyricTheme::border.withAlpha(0.9f * enabledAlpha));
            g.fillRoundedRectangle(track, 1.25f);
            g.setColour(slider.findColour(juce::Slider::trackColourId).withMultipliedAlpha(enabledAlpha));
            g.fillRoundedRectangle(track.withRight(juce::jlimit(track.getX(), track.getRight(), sliderPos)), 1.25f);
        }

        const bool hot = slider.isMouseOverOrDragging();
        if (hot)
        {
            g.setColour(slider.findColour(juce::Slider::thumbColourId).withAlpha(0.14f * enabledAlpha));
            g.fillEllipse(sliderPos - 8.0f, centreY - 8.0f, 16.0f, 16.0f);
        }
        g.setColour(slider.findColour(juce::Slider::thumbColourId).withMultipliedAlpha(enabledAlpha));
        g.fillEllipse(sliderPos - 4.5f, centreY - 4.5f, 9.0f, 9.0f);
    }

    void drawProgressBar(juce::Graphics& g, juce::ProgressBar& bar,
                         int width, int height, double progress,
                         const juce::String& textToShow) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height).reduced(0.5f);
        g.setColour(bar.findColour(juce::ProgressBar::backgroundColourId));
        g.fillRoundedRectangle(bounds, 4.0f);

        if (progress >= 0.0)
        {
            g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
            g.fillRoundedRectangle(bounds.withWidth(bounds.getWidth() * juce::jlimit(0.0f, 1.0f, (float)progress)), 4.0f);
        }
        else
        {
            // Unknown duration is a stationary marker, never a time-driven sweep.
            g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
            g.fillRoundedRectangle(bounds.withWidth(bounds.getWidth() * 0.25f), 4.0f);
        }

        if (textToShow.isNotEmpty())
        {
            g.setColour(LyricTheme::text);
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(textToShow, 0, 0, width, height, juce::Justification::centred, false);
        }
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar& bar,
                       int x, int y, int width, int height,
                       bool isVertical, int thumbStart, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override
    {
        juce::ignoreUnused(bar);
        auto thumb = isVertical
            ? juce::Rectangle<float>((float)x + width * 0.34f, (float)thumbStart,
                                     width * 0.32f, (float)thumbSize)
            : juce::Rectangle<float>((float)thumbStart, (float)y + height * 0.34f,
                                     (float)thumbSize, height * 0.32f);
        g.setColour(LyricTheme::subtle.withAlpha(isMouseDown ? 0.9f : isMouseOver ? 0.72f : 0.48f));
        g.fillRoundedRectangle(thumb, juce::jmin(3.0f, isVertical ? thumb.getWidth() : thumb.getHeight()));
    }

private:
    std::map<juce::String, int> popupTextWidths; // Popup item text -> its ideal width.
};
