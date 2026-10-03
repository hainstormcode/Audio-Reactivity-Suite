#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricLookAndFeel.h"
#include "DesignPanel.h"

// The guided first run, in the order a lyric video is made: lyrics, timing,
// a look, three quick changes, a look per section, export. Each step does
// the thing (its button acts), and ticks itself off when done.
class QuickStartPanel final : public juce::Component
{
public:
    struct Step
    {
        juce::String title, detail, action;
        std::function<bool()> done;
        std::function<void()> run;
    };

    explicit QuickStartPanel(juce::AudioProcessorValueTreeState& state) : parameters(state)
    {
        setTitle("Quick start");
        closeButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        closeButton.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        closeButton.setTooltip("Close the quick start (Project > Quick start opens it again)");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeButton);

        const auto setUp = [this](juce::Label& label, NonScrollSlider& slider, const juce::String& name, const char* id)
        {
            label.setText(name, juce::dontSendNotification);
            label.setFont(juce::FontOptions(11.0f));
            label.setColour(juce::Label::textColourId, LyricTheme::muted);
            addAndMakeVisible(label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
            slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
            slider.setTitle(name);
            addAndMakeVisible(slider);
            if (parameters.getParameter(id) != nullptr) // (Audio Playground has no Size or Energy)
                attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(parameters, id, slider));
            slider.onDragEnd = [this] { tweaked = true; refresh(); };
            slider.onValueChange = [this, id, &slider] { if (onEdit) onEdit(id, (float)slider.getValue()); };
        };
        setUp(sizeLabel, sizeSlider, "Size", "text_size");
        setUp(energyLabel, energySlider, "Energy", "macro_energy");
        sizeSlider.setTooltip("How big the words are");
        energySlider.setTooltip("One knob for how lively the look is: glow, audio response and beat pulses");
        colourLabel.setText("Colour", juce::dontSendNotification);
        colourLabel.setFont(juce::FontOptions(11.0f));
        colourLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
        addAndMakeVisible(colourLabel);
        addAndMakeVisible(colourSwatch);
        colourSwatch.setTitle("Lyric colour");
        colourSwatch.setTooltip("The words' colour: click to choose it");
        const auto spec = colourSpecFor(*findControl("text_hue"));
        colourSwatch.colourNow = [this, spec]
        {
            return colourOf(spec, [this](const juce::String& id)
            {
                if (valueOf)
                    if (const float value = valueOf(id); std::isfinite(value)) return value;
                const auto* raw = parameters.getRawParameterValue(id);
                return raw != nullptr ? raw->load() : 0.0f;
            });
        };
        colourSwatch.onClick = [this, spec]
        {
            tweaked = true;
            if (onPickColour) onPickColour(spec);
        };
    }

    std::function<void()> onClose;
    std::function<void(const ColourSpec&)> onPickColour;
    // The entered snapshot's values, and edits made here (see DesignPanel::onEdit).
    std::function<float(const juce::String&)> valueOf;
    std::function<void(const juce::String&, float)> onEdit;
    bool tweaked = false; // Step 4 is done once a quick slider was moved.

    void setSteps(std::vector<Step> newSteps)
    {
        steps = std::move(newSteps);
        buttons.clear();
        for (size_t i = 0; i < steps.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton>(steps[i].action);
            button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
            button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
            button->onClick = [this, i] { if (steps[i].run) steps[i].run(); refresh(); };
            button->setVisible(steps[i].action.isNotEmpty());
            addChildComponent(*button);
            buttons.push_back(std::move(button));
        }
        refresh();
        resized();
    }

    void refresh()
    {
        colourSwatch.repaint();
        std::vector<bool> nowDone;
        for (const auto& step : steps) nowDone.push_back(step.done && step.done());
        if (nowDone == done) return;
        done = nowDone;
        const int next = nextStep();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i]->setColour(juce::TextButton::buttonColourId, (int)i == next ? LyricTheme::accent : LyricTheme::raised);
            buttons[i]->setColour(juce::TextButton::textColourOffId, (int)i == next ? LyricTheme::canvas : LyricTheme::text);
        }
        repaint();
    }

    int nextStep() const
    {
        for (size_t i = 0; i < done.size(); ++i)
            if (!done[i]) return (int)i;
        return -1;
    }

    int getContentHeight() const { return layoutHeight(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(LyricTheme::panel);
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText("Six steps from lyrics to a finished video. Each button does the step for you.",
                         10, 6, getWidth() - 84, 30, juce::Justification::centredLeft, 2, 0.9f);
        const int next = nextStep();
        for (size_t i = 0; i < steps.size(); ++i)
        {
            const auto area = stepArea((int)i);
            const bool isDone = i < done.size() && done[i];
            const bool isNext = (int)i == next;
            g.setColour(isNext ? LyricTheme::accent.withAlpha(0.1f) : LyricTheme::raised.withAlpha(0.6f));
            g.fillRoundedRectangle(area.toFloat(), 7.0f);
            g.setColour(isNext ? LyricTheme::accent.withAlpha(0.6f) : LyricTheme::borderSoft);
            g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 7.0f, 1.0f);
            const auto badge = juce::Rectangle<float>(20.0f, 20.0f).withPosition((float)area.getX() + 8.0f, (float)area.getY() + 9.0f);
            g.setColour(isDone ? LyricTheme::success : isNext ? LyricTheme::accent : LyricTheme::elevated);
            g.fillEllipse(badge);
            g.setColour(isDone || isNext ? LyricTheme::canvas : LyricTheme::muted);
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(isDone ? juce::String::charToString(0x2713) : juce::String((int)i + 1), badge, juce::Justification::centred, false);
            auto text = area.withTrimmedLeft(36).withTrimmedRight(8).withTrimmedTop(7);
            g.setColour(isDone ? LyricTheme::muted : LyricTheme::text);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText(steps[i].title, text.removeFromTop(18), juce::Justification::centredLeft, true);
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(10.5f));
            g.drawFittedText(steps[i].detail, text.removeFromTop(30), juce::Justification::topLeft, 2, 0.9f);
        }
    }

    void resized() override
    {
        closeButton.setBounds(getWidth() - 68, 8, 58, 26);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const auto area = stepArea((int)i);
            buttons[i]->setBounds(area.getX() + 36, area.getY() + 58, juce::jmin(170, area.getWidth() - 46), 26);
        }
        // The three quick sliders sit in step 4.
        const auto quick = stepArea(3);
        int y = quick.getY() + 58;
        for (auto [label, control] : { std::pair<juce::Label*, juce::Component*> { &sizeLabel, &sizeSlider },
                                       { &colourLabel, &colourSwatch }, { &energyLabel, &energySlider } })
        {
            const bool show = steps.size() > 3;
            label->setVisible(show);
            control->setVisible(show);
            label->setBounds(quick.getX() + 36, y, 56, 24);
            control->setBounds(quick.getX() + 92, y, juce::jmax(40, quick.getWidth() - 102), 24);
            y += 28;
        }
    }

private:
    juce::AudioProcessorValueTreeState& parameters;
    std::vector<Step> steps;
    std::vector<bool> done;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    juce::TextButton closeButton { "Close" };
    juce::Label sizeLabel, colourLabel, energyLabel;
    NonScrollSlider sizeSlider, energySlider;
    ColourSwatchButton colourSwatch;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;

    static constexpr int headerHeight = 40, gap = 8;
    int stepHeight(int index) const { return index == 3 ? 58 + 3 * 28 + 6 : 92; }
    juce::Rectangle<int> stepArea(int index) const
    {
        int y = headerHeight;
        for (int i = 0; i < index; ++i) y += stepHeight(i) + gap;
        return { 8, y, getWidth() - 16, stepHeight(index) };
    }
    int layoutHeight() const
    {
        int y = headerHeight;
        const int count = juce::jmax(1, (int)steps.size());
        for (int i = 0; i < count; ++i) y += stepHeight(i) + gap;
        return y + 8;
    }
};
