#pragma once

#include "LyricLookAndFeel.h"
#include <functional>
#include <vector>

// A guided tour over the editor: each step dims everything except one area,
// explains it in a small card, and can prepare the editor (e.g. open a Design
// page). The highlighted area stays clickable so people can try it right away.
class NewcomerTour final : public juce::Component
{
public:
    struct Step
    {
        juce::String title, body;
        std::function<juce::Rectangle<int>()> target; // In the tour's coordinates; empty = centred card.
        std::function<void()> onEnter;
    };

    explicit NewcomerTour(std::vector<Step> tourSteps) : steps(std::move(tourSteps))
    {
        setTitle("Newcomer Demo");
        setWantsKeyboardFocus(true);
        for (auto* button : { &back, &next, &skip })
        {
            addAndMakeVisible(button);
            button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
            button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        }
        next.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
        next.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
        skip.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        back.onClick = [this] { show(index - 1); };
        next.onClick = [this] { if (index + 1 < (int)steps.size()) show(index + 1); else finish(); };
        skip.onClick = [this] { finish(); };
    }

    std::function<void()> onFinished;

    void start() { show(0); grabKeyboardFocus(); }
    int getStepIndex() const { return index; }
    int getNumSteps() const { return (int)steps.size(); }

    void show(int step)
    {
        if (steps.empty()) return;
        index = juce::jlimit(0, (int)steps.size() - 1, step);
        if (steps[(size_t)index].onEnter) steps[(size_t)index].onEnter();
        back.setEnabled(index > 0);
        // The last step hands over to the quick start.
        next.setButtonText(index + 1 < (int)steps.size() ? "Next" : "Open the quick start");
        skip.setVisible(index + 1 < (int)steps.size());
        layoutCard();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto hole = targetBounds().toFloat();
        juce::Path shade;
        shade.addRectangle(getLocalBounds().toFloat());
        if (!hole.isEmpty())
        {
            shade.addRoundedRectangle(hole.expanded(6.0f), 9.0f);
            shade.setUsingNonZeroWinding(false);
        }
        g.setColour(LyricTheme::canvas.withAlpha(0.72f));
        g.fillPath(shade);
        if (!hole.isEmpty())
        {
            g.setColour(LyricTheme::accent.withAlpha(0.9f));
            g.drawRoundedRectangle(hole.expanded(6.0f), 9.0f, 2.0f);
            g.setColour(LyricTheme::accent.withAlpha(0.18f));
            g.drawRoundedRectangle(hole.expanded(10.0f), 12.0f, 4.0f);
        }

        const auto cardArea = card.toFloat();
        g.setColour(LyricTheme::panel);
        g.fillRoundedRectangle(cardArea, 10.0f);
        g.setColour(LyricTheme::accent.withAlpha(0.55f));
        g.drawRoundedRectangle(cardArea.reduced(0.5f), 10.0f, 1.2f);
        auto content = card.reduced(18, 14);
        const auto& step = steps[(size_t)index];
        g.setColour(LyricTheme::accent);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("NEWCOMER DEMO  /  " + juce::String(index + 1) + " OF " + juce::String((int)steps.size()),
                   content.removeFromTop(16), juce::Justification::centredLeft, false);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText(step.title, content.removeFromTop(28), juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(12.5f));
        g.drawFittedText(step.body, content.removeFromTop(content.getHeight() - 44), juce::Justification::topLeft, 7, 1.0f);
        // Progress dots.
        const float dotY = (float)card.getBottom() - 30.0f;
        for (int i = 0; i < (int)steps.size(); ++i)
        {
            g.setColour(i == index ? LyricTheme::accent : LyricTheme::border);
            g.fillEllipse((float)card.getX() + 18.0f + (float)i * 11.0f, dotY, 6.0f, 6.0f);
        }
    }

    void resized() override { layoutCard(); }

    // The highlighted area stays interactive: clicks there reach the editor.
    // The card always wins: with a large highlight (the preview) it has to
    // sit on top of it, and its buttons must stay clickable.
    bool hitTest(int x, int y) override
    {
        return card.contains(x, y) || !targetBounds().expanded(6).contains(x, y);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { finish(); return true; }
        if (key == juce::KeyPress::rightKey || key == juce::KeyPress::returnKey) { next.triggerClick(); return true; }
        if (key == juce::KeyPress::leftKey && index > 0) { show(index - 1); return true; }
        return false;
    }

private:
    std::vector<Step> steps;
    int index = 0;
    juce::Rectangle<int> card;
    juce::TextButton back { "Back" }, next { "Next" }, skip { "Skip to quick start" };

    juce::Rectangle<int> targetBounds() const
    {
        if (steps.empty() || !steps[(size_t)index].target) return {};
        return steps[(size_t)index].target().getIntersection(getLocalBounds());
    }

    void layoutCard()
    {
        const int width = juce::jmin(380, getWidth() - 32), height = 214;
        const auto target = targetBounds();
        const auto hole = target.expanded(14);
        juce::Rectangle<int> placed;
        if (target.isEmpty())
            placed = getLocalBounds().withSizeKeepingCentre(width, height);
        else
        {
            // Beside the highlight where there is room, else above or below it.
            const auto area = getLocalBounds().reduced(16);
            const juce::Rectangle<int> options[] {
                { hole.getRight() + 8, hole.getY(), width, height },
                { hole.getX() - width - 8, hole.getY(), width, height },
                { hole.getX(), hole.getBottom() + 8, width, height },
                { hole.getX(), hole.getY() - height - 8, width, height } };
            for (const auto& option : options)
            {
                auto candidate = option.constrainedWithin(area);
                if (!candidate.intersects(hole)) { placed = candidate; break; }
            }
            if (placed.isEmpty()) placed = juce::Rectangle<int>(width, height).withCentre(area.getCentre());
        }
        card = placed;
        auto buttons = card.reduced(16, 12).removeFromBottom(30);
        next.setBounds(buttons.removeFromRight(index + 1 < (int)steps.size() ? 118 : 160));
        buttons.removeFromRight(6);
        back.setBounds(buttons.removeFromRight(64));
        skip.setBounds(card.getRight() - 150, card.getY() + 10, 136, 24);
    }

    void finish()
    {
        if (onFinished) onFinished();
    }
};
