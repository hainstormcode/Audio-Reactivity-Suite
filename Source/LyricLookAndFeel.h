#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <cmath>

namespace LyricTheme
{
inline const juce::Colour canvas      { 0xff090d14 };
inline const juce::Colour panel       { 0xff111824 };
inline const juce::Colour raised      { 0xff182231 };
inline const juce::Colour border      { 0xff26344a };
inline const juce::Colour text        { 0xffe8eef7 };
inline const juce::Colour muted       { 0xff8491a6 };
inline const juce::Colour accent      { 0xff5de1c1 };
inline const juce::Colour accentBlue  { 0xff718cff };
inline const juce::Colour warning     { 0xffffbd69 };
inline const juce::Colour danger      { 0xffff6b7a };
}

class LyricLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LyricLookAndFeel()
    {
        setColour(juce::PopupMenu::backgroundColourId, LyricTheme::raised);
        setColour(juce::PopupMenu::textColourId, LyricTheme::text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, LyricTheme::accentBlue.withAlpha(0.55f));
        setColour(juce::PopupMenu::highlightedTextColourId, LyricTheme::text);
        setColour(juce::TooltipWindow::backgroundColourId, LyricTheme::raised);
        setColour(juce::TooltipWindow::textColourId, LyricTheme::text);
        setColour(juce::TooltipWindow::outlineColourId, LyricTheme::border);
        setColour(juce::ScrollBar::thumbColourId, LyricTheme::border.brighter(0.25f));
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& background,
                              bool highlighted, bool down) override
    {
        auto colour = background;
        if (!button.isEnabled())
            colour = colour.withMultipliedAlpha(0.38f);
        else if (down)
            colour = colour.darker(0.14f);
        else if (highlighted)
            colour = colour.brighter(0.11f);

        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(colour);
        g.fillRoundedRectangle(bounds, juce::jmin(8.0f, bounds.getHeight() * 0.28f));
        g.setColour((highlighted ? LyricTheme::text : LyricTheme::border).withAlpha(0.55f));
        g.drawRoundedRectangle(bounds, juce::jmin(8.0f, bounds.getHeight() * 0.28f), 1.0f);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return juce::Font(juce::FontOptions(juce::jmin(13.0f, buttonHeight * 0.42f),
                                             juce::Font::bold));
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override
    {
        juce::ignoreUnused(buttonX, buttonY, buttonW, buttonH);
        auto bounds = juce::Rectangle<float>(0.5f, 0.5f, (float)width - 1.0f, (float)height - 1.0f);
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(isDown ? LyricTheme::accentBlue : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds, 7.0f, 1.0f);

        juce::Path arrow;
        const float centreX = (float)width - 15.0f;
        const float centreY = (float)height * 0.5f;
        arrow.startNewSubPath(centreX - 4.0f, centreY - 2.0f);
        arrow.lineTo(centreX, centreY + 2.0f);
        arrow.lineTo(centreX + 4.0f, centreY - 2.0f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId));
        g.strokePath(arrow, juce::PathStrokeType(1.6f));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(10, 1, box.getWidth() - 30, box.getHeight() - 2);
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
        auto track = juce::Rectangle<float>((float)x, centreY - 2.0f,
                                            (float)width, 4.0f);
        g.setColour(LyricTheme::border.withAlpha(slider.isEnabled() ? 0.75f : 0.3f));
        g.fillRoundedRectangle(track, 2.0f);
        g.setColour(slider.findColour(juce::Slider::trackColourId)
                           .withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.35f));
        g.fillRoundedRectangle(track.withRight(sliderPos), 2.0f);

        g.setColour(slider.findColour(juce::Slider::thumbColourId)
                           .withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.4f));
        g.fillEllipse(sliderPos - 5.5f, centreY - 5.5f, 11.0f, 11.0f);
    }

    void drawProgressBar(juce::Graphics& g, juce::ProgressBar& bar,
                         int width, int height, double progress,
                         const juce::String& textToShow) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height).reduced(0.5f);
        g.setColour(bar.findColour(juce::ProgressBar::backgroundColourId));
        g.fillRoundedRectangle(bounds, 5.0f);

        if (progress >= 0.0)
        {
            g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
            g.fillRoundedRectangle(bounds.withWidth(bounds.getWidth() * (float)progress), 5.0f);
        }
        else
        {
            const float phase = (float)(juce::Time::getMillisecondCounterHiRes() * 0.001);
            const float start = std::fmod(phase * 0.65f, 1.25f) - 0.25f;
            g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
            g.fillRoundedRectangle(bounds.withX(bounds.getX() + start * bounds.getWidth())
                                         .withWidth(bounds.getWidth() * 0.25f), 5.0f);
        }

        if (textToShow.isNotEmpty())
        {
            g.setColour(LyricTheme::text);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(textToShow, 0, 0, width, height, juce::Justification::centred, false);
        }
    }
};
