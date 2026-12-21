#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LyricLookAndFeel.h"

// Timing Lab's quick start (TIMING_LAB.md, "Quick start"): the guided first
// run, in the right column, in the order a video is made: the clips, cutting
// them into pieces, the song, timing the clips, the words, a transition, a
// look, the export. Each
// step's button does the step (or takes you to it), and the step ticks
// itself off when the project shows it done; the next step not done is
// highlighted. An optional step not done is passed over once a step after it
// is done. Help > Quick Start (or Project > Quick start) opens it again.
class TimingQuickStart final : public juce::Component
{
public:
    struct Step
    {
        juce::String title, detail, action;
        std::function<bool()> done;
        std::function<void()> run;
        // The button's words now, when they follow the project (else `action`).
        std::function<juce::String()> actionNow;
        // Not needed by every video (shown as "optional"): passed once a later step is done.
        bool optional = false;
    };

    TimingQuickStart()
    {
        setTitle("Quick start");
        LyricTheme::setStyle(closeButton, LyricTheme::ButtonStyle::quiet);
        closeButton.setTooltip("Close the quick start (Help > Quick Start opens it again)");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeButton);
    }

    std::function<void()> onClose;

    void setSteps(std::vector<Step> newSteps)
    {
        steps = std::move(newSteps);
        buttons.clear();
        for (size_t i = 0; i < steps.size(); ++i)
        {
            auto button = std::make_unique<juce::TextButton>(steps[i].action);
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::secondary);
            button->setWantsKeyboardFocus(false);
            button->onClick = [this, i]
            {
                if (steps[i].run) steps[i].run();
                refresh();
            };
            addAndMakeVisible(*button);
            buttons.push_back(std::move(button));
        }
        done.clear();
        refresh(true);
        resized();
    }

    // Checks every step against the project (the window's timer calls it).
    void refresh(bool force = false)
    {
        std::vector<bool> nowDone;
        for (const auto& step : steps) nowDone.push_back(step.done && step.done());
        // An optional step left behind counts as done.
        for (int i = (int)steps.size() - 2; i >= 0; --i)
            if (steps[(size_t)i].optional && !nowDone[(size_t)i])
                for (size_t later = (size_t)i + 1; later < steps.size(); ++later)
                    if (nowDone[later] && !steps[later].optional) { nowDone[(size_t)i] = true; break; }
        bool relabelled = false;
        for (size_t i = 0; i < steps.size(); ++i)
            if (steps[i].actionNow)
                if (const auto words = steps[i].actionNow(); words != buttons[i]->getButtonText())
                {
                    buttons[i]->setButtonText(words);
                    relabelled = true;
                }
        if (!force && !relabelled && nowDone == done) return;
        done = nowDone;
        const int next = nextStep();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            LyricTheme::setStyle(*buttons[i], (int)i == next ? LyricTheme::ButtonStyle::primary : LyricTheme::ButtonStyle::secondary);
            buttons[i]->repaint();
        }
        repaint();
    }

    // The first step not done (-1: all of them are).
    int nextStep() const
    {
        for (size_t i = 0; i < done.size(); ++i)
            if (!done[i]) return (int)i;
        return -1;
    }
    bool isDone(int step) const { return step >= 0 && step < (int)done.size() && done[(size_t)step]; }
    int getNumSteps() const { return (int)steps.size(); }
    juce::TextButton* getButton(int step) { return step >= 0 && step < (int)buttons.size() ? buttons[(size_t)step].get() : nullptr; }
    const Step& getStep(int step) const { return steps[(size_t)step]; }

    int getContentHeight() const
    {
        return headerHeight + juce::jmax(1, (int)steps.size()) * (stepHeight + gap) + 8;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(LyricTheme::panel);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(14.0f, true));
        g.drawText("Quick start", 12, 8, getWidth() - 96, 20, juce::Justification::centredLeft, true);
        const int finished = (int)std::count(done.begin(), done.end(), true);
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::ui(11.0f));
        g.drawFittedText(finished == (int)steps.size() && !steps.empty()
                             ? juce::String("Every step is done: your video is out. Close this to carry on.")
                             : juce::String((int)steps.size()) + " steps from your clips to a finished video. Each button does the step for you.",
                         12, 28, getWidth() - 24, 30, juce::Justification::topLeft, 2, 0.9f);
        const int next = nextStep();
        for (size_t i = 0; i < steps.size(); ++i)
        {
            const auto area = stepArea((int)i);
            const bool isDoneNow = i < done.size() && done[i];
            const bool isNext = (int)i == next;
            g.setColour(isNext ? LyricTheme::raised.overlaidWith(LyricTheme::accent.withAlpha(0.1f)) : LyricTheme::raised.withAlpha(0.6f));
            g.fillRoundedRectangle(area.toFloat(), 7.0f);
            g.setColour(isNext ? LyricTheme::accent.withAlpha(0.7f) : LyricTheme::borderSoft);
            g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 7.0f, 1.0f);
            const auto badge = juce::Rectangle<float>(20.0f, 20.0f).withPosition((float)area.getX() + 8.0f, (float)area.getY() + 9.0f);
            g.setColour(isDoneNow ? LyricTheme::success : isNext ? LyricTheme::accent : LyricTheme::elevated);
            g.fillEllipse(badge);
            g.setColour(isDoneNow || isNext ? LyricTheme::onAccent : LyricTheme::muted);
            g.setFont(LyricTheme::ui(10.5f, true));
            g.drawText(isDoneNow ? juce::String::charToString(0x2713) : juce::String((int)i + 1), badge, juce::Justification::centred, false);
            auto text = area.withTrimmedLeft(36).withTrimmedRight(8).withTrimmedTop(7);
            g.setColour(isDoneNow ? LyricTheme::muted : LyricTheme::text);
            g.setFont(LyricTheme::ui(12.0f, true));
            auto titleRow = text.removeFromTop(18);
            g.drawText(steps[i].title, titleRow, juce::Justification::centredLeft, true);
            if (steps[i].optional)
            {
                const int titleWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), steps[i].title);
                g.setColour(LyricTheme::subtle);
                g.setFont(LyricTheme::ui(10.0f));
                g.drawText("optional", titleRow.withTrimmedLeft(titleWidth + 8), juce::Justification::centredLeft, true);
            }
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::ui(10.5f));
            g.drawFittedText(steps[i].detail, text.removeFromTop(42), juce::Justification::topLeft, 3, 0.9f);
        }
    }

    void resized() override
    {
        closeButton.setBounds(getWidth() - 72, 8, 60, 24);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const auto area = stepArea((int)i);
            buttons[i]->setBounds(area.getX() + 36, area.getBottom() - 34, juce::jmin(180, area.getWidth() - 46), 26);
        }
    }

private:
    std::vector<Step> steps;
    std::vector<bool> done;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    juce::TextButton closeButton { "Close" };

    static constexpr int headerHeight = 64, stepHeight = 104, gap = 8;
    juce::Rectangle<int> stepArea(int index) const
    {
        return { 8, headerHeight + index * (stepHeight + gap), getWidth() - 16, stepHeight };
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimingQuickStart)
};
