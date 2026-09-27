#pragma once

#include "LyricLookAndFeel.h"

// A quiet first-use surface, kept separate from the actual video renderer.
// These instructions never appear in an exported frame.
class PreviewWelcome final : public juce::Component
{
public:
    PreviewWelcome()
    {
        setTitle("Create your first lyric video");
        setDescription("Add lyrics, record their timing to your DAW, then export the video.");
        addAndMakeVisible(heading);
        heading.setText("Make every word move.", juce::dontSendNotification);
        heading.setFont(juce::FontOptions(24.0f, juce::Font::bold));
        heading.setColour(juce::Label::textColourId, LyricTheme::text);
        heading.setJustificationType(juce::Justification::centred);

        addAndMakeVisible(detail);
        detail.setText("Your lyrics. Your sound. One video.\nStart with a line or paste an entire verse.",
                       juce::dontSendNotification);
        detail.setFont(juce::FontOptions(12.0f));
        detail.setColour(juce::Label::textColourId, LyricTheme::muted);
        detail.setJustificationType(juce::Justification::centred);

        addAndMakeVisible(quickStart);
        quickStart.setButtonText("Quick start");
        quickStart.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
        quickStart.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
        quickStart.setTooltip("Six guided steps from lyrics to a finished video");
        quickStart.onClick = [this] { if (onQuickStart) onQuickStart(); };

        addAndMakeVisible(addLyrics);
        addLyrics.setButtonText("Add lyrics");
        addLyrics.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        addLyrics.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        addLyrics.setTooltip("Move to the script and add your first lyric line");
        addLyrics.onClick = [this] { if (onAddLyrics) onAddLyrics(); };

        addAndMakeVisible(tryDemo);
        tryDemo.setButtonText("Try the demo");
        tryDemo.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        tryDemo.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        tryDemo.setTooltip("Load the newcomer demo (three example looks) and take a short guided tour");
        tryDemo.onClick = [this] { if (onTryDemo) onTryDemo(); };
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(LyricTheme::accent.withAlpha(0.075f),
            bounds.getCentreX(), bounds.getCentreY(), LyricTheme::canvas,
            bounds.getX(), bounds.getY(), true));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

        // Echo the wordmark without pretending that silent audio is moving.
        const float heights[] { 8, 14, 24, 33, 20, 29, 17, 11, 6 };
        const float iconY = (float)heading.getY() - 22.0f;
        for (int i = 0; i < 9; ++i)
        {
            g.setColour(LyricTheme::accent.withAlpha(0.32f + 0.06f * (float)(4 - std::abs(4 - i))));
            g.fillRoundedRectangle(bounds.getCentreX() - 30.0f + i * 7.0f,
                                   iconY - heights[i] * 0.5f, 3.0f, heights[i], 1.5f);
        }

        if (getHeight() >= 235)
        {
            auto flow = getLocalBounds().withSizeKeepingCentre(juce::jmin(340, getWidth() - 32), 18);
            flow.setY(addLyrics.getBottom() + 20);
            g.setColour(LyricTheme::subtle);
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            const int column = flow.getWidth() / 3;
            for (const auto& step : { "01  SCRIPT", "02  TIMING", "03  EXPORT" })
                g.drawText(step, flow.removeFromLeft(column), juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        const int width = juce::jmin(400, getWidth() - 24);
        auto content = getLocalBounds().withSizeKeepingCentre(width, 120);
        content.translate(0, getHeight() >= 235 ? 4 : 15);
        heading.setBounds(content.removeFromTop(32));
        heading.setFont(juce::FontOptions(getWidth() < 460 ? 21.0f : 24.0f, juce::Font::bold));
        detail.setBounds(content.removeFromTop(37));
        content.removeFromTop(12);
        auto buttons = content.removeFromTop(32).withSizeKeepingCentre(juce::jmin(getWidth() - 16, 110 + 8 + 100 + 8 + 116), 32);
        const int each = (buttons.getWidth() - 16) / 3;
        quickStart.setBounds(buttons.removeFromLeft(each));
        buttons.removeFromLeft(8);
        addLyrics.setBounds(buttons.removeFromLeft(each));
        buttons.removeFromLeft(8);
        tryDemo.setBounds(buttons);
    }

    std::function<void()> onAddLyrics, onTryDemo, onQuickStart;

private:
    juce::Label heading, detail;
    juce::TextButton quickStart, addLyrics, tryDemo;
};
