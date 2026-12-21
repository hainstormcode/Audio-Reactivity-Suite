#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookControls.h"
#include "LyricLookAndFeel.h"
#include <array>

// Lyric Video Maker's quick macros (Energy, Grit, Chaos: each one knob that
// moves several controls at once), in the app bar. Each slider is its host
// parameter (one gesture per drag; automation moves it) and every edit goes
// to the entered snapshot, as the Design panel's controls do (onEdit). A
// right-click opens the control's menu (onMenu); a double-click puts it back
// to 0%, the look as set. Without room for all three in a row, a "Quick"
// button opens them in a call-out.
class QuickMacros final : public juce::Component, private juce::Timer
{
public:
    // The width the three take side by side.
    static constexpr int blockWidth = 116, blockGap = 14;
    static constexpr int rowWidth = 3 * blockWidth + 2 * blockGap;

    explicit QuickMacros(bool callOutLayout = false) : stacked(callOutLayout)
    {
        setTitle("Quick macros");
        size_t next = 0;
        for (const auto& control : lookControls)
            if (control.page == LookPage::quick && juce::String(control.id).startsWith("macro_") && next < macros.size())
            {
                auto& macro = macros[next++];
                macro.control = &control;
                macro.slider.setTitle(control.name);
                macro.slider.setComponentID(juce::String("quick_") + control.id);
                macro.slider.setTooltip(control.tooltip);
                macro.slider.setDescription(control.tooltip);
                macro.slider.setSliderStyle(juce::Slider::LinearHorizontal);
                macro.slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
                macro.slider.getProperties().set("bipolar", true);
                macro.slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
                macro.slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
                macro.slider.onContextMenu = [this, id = juce::String(control.id)] { if (onMenu) onMenu(id); };
                // (Values shown by showValues use dontSendNotification: only edits land here.)
                macro.slider.onValueChange = [this, &macro]
                {
                    if (onEdit) onEdit(macro.control->id, (float)macro.slider.getValue());
                    repaint();
                };
                addAndMakeVisible(macro.slider);
            }
        quickButton.setButtonText("Quick");
        quickButton.setTooltip("Energy, Grit and Chaos: three knobs that each move several controls at once");
        quickButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        quickButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        quickButton.onClick = [this] { openCallOut(); };
        addChildComponent(quickButton);
        if (stacked) setSize(236, 3 * stackedRowHeight + 12);
    }

    ~QuickMacros() override
    {
        // A call-out still open lets go of the parameters now: it is deleted
        // later, possibly after the processor that owns them.
        if (callOutContent != nullptr) { callOutContent->detach(); callOutContent->onEdit = nullptr; callOutContent->onMenu = nullptr; }
        if (callOut != nullptr) callOut->dismiss();
        detach();
    }

    bool hasMacros() const { return macros[0].control != nullptr; }

    void attach(juce::AudioProcessorValueTreeState& apvts)
    {
        parameters = &apvts;
        for (auto& macro : macros)
        {
            if (macro.control == nullptr) continue;
            auto* parameter = apvts.getParameter(macro.control->id);
            if (parameter == nullptr) continue;
            macro.slider.setDoubleClickReturnValue(true, parameter->convertFrom0to1(parameter->getDefaultValue()));
            macro.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, macro.control->id,
                                                                                                    macro.slider);
        }
        repaint();
    }

    void detach()
    {
        for (auto& macro : macros) macro.attachment.reset();
        parameters = nullptr;
    }

    // Values that changed without a host parameter change (the processor's
    // look layer after entering a snapshot). Nothing is sent.
    void showValues(const std::function<float(const juce::String&)>& valueFor)
    {
        for (auto& macro : macros)
            if (macro.control != nullptr)
                if (const float value = valueFor(macro.control->id); std::isfinite(value))
                    macro.slider.setValue(value, juce::dontSendNotification);
        if (callOutContent != nullptr) callOutContent->showValues(valueFor);
        repaint();
    }

    // Shows one macro (chosen from the control search): outlined for a few
    // seconds, in the call-out when they do not fit in the app bar.
    void reveal(const juce::String& id)
    {
        if (compact())
        {
            openCallOut();
            if (callOutContent != nullptr) callOutContent->reveal(id);
            return;
        }
        highlighted = id;
        highlightStart = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(30);
        repaint();
    }

    bool hasMacro(const juce::String& id) const
    {
        for (const auto& macro : macros)
            if (macro.control != nullptr && id == macro.control->id) return true;
        return false;
    }

    bool compact() const { return !stacked && getWidth() < rowWidth; }

    std::function<void(const juce::String& id, float value)> onEdit;
    std::function<void(const juce::String& id)> onMenu;

    void resized() override
    {
        quickButton.setVisible(compact());
        if (compact())
        {
            for (auto& macro : macros) macro.slider.setVisible(false);
            const int width = juce::jmin(getWidth(), 88);
            quickButton.setBounds(getLocalBounds().removeFromLeft(width).withSizeKeepingCentre(width, juce::jmin(getHeight(), 30)));
            return;
        }
        for (size_t i = 0; i < macros.size(); ++i)
        {
            auto block = blockBounds(i);
            block.removeFromTop(labelHeight);
            macros[i].slider.setVisible(macros[i].control != nullptr);
            macros[i].slider.setBounds(block.withSizeKeepingCentre(block.getWidth(), juce::jmin(block.getHeight(), 20)));
        }
    }

    void paint(juce::Graphics& g) override
    {
        if (compact()) return;
        const double elapsed = (juce::Time::getMillisecondCounterHiRes() - highlightStart) / 1000.0;
        for (size_t i = 0; i < macros.size(); ++i)
        {
            const auto& macro = macros[i];
            if (macro.control == nullptr) continue;
            const auto block = blockBounds(i);
            auto label = block.withHeight(labelHeight).reduced(2, 0);
            g.setFont(LyricTheme::ui(11.0f, true));
            g.setColour(LyricTheme::muted);
            g.drawText(macro.control->name, label, juce::Justification::centredLeft, true);
            const double value = macro.slider.getValue();
            g.setColour(std::abs(value) >= 0.005 ? LyricTheme::text : LyricTheme::subtle);
            g.setFont(LyricTheme::ui(11.0f));
            g.drawText(formatControlValue(*macro.control, value), label, juce::Justification::centredRight, false);
            if (highlighted == macro.control->id && elapsed < highlightSeconds)
            {
                // Pulses, then fades out.
                const float fade = 1.0f - (float)(elapsed / highlightSeconds);
                const float pulse = 0.55f + 0.45f * std::sin((float)elapsed * juce::MathConstants<float>::twoPi * 1.2f);
                g.setColour(LyricTheme::accent.withAlpha(juce::jlimit(0.0f, 1.0f, fade * pulse)));
                g.drawRoundedRectangle(block.toFloat().expanded(4.0f, 2.0f), 6.0f, 1.6f);
            }
        }
    }

private:
    class MacroSlider final : public juce::Slider
    {
    public:
        std::function<void()> onContextMenu;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onContextMenu) { onContextMenu(); return; }
            juce::Slider::mouseDown(e);
        }
    };

    struct Macro
    {
        const LookControl* control = nullptr;
        MacroSlider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    static constexpr int labelHeight = 15, stackedRowHeight = 42;
    static constexpr double highlightSeconds = 3.0;
    const bool stacked;
    std::array<Macro, 3> macros;
    juce::TextButton quickButton;
    juce::AudioProcessorValueTreeState* parameters = nullptr;
    juce::Component::SafePointer<juce::CallOutBox> callOut;
    juce::Component::SafePointer<QuickMacros> callOutContent;
    juce::String highlighted;
    double highlightStart = 0.0;

    juce::Rectangle<int> blockBounds(size_t index) const
    {
        if (stacked)
            return { 10, 6 + (int)index * stackedRowHeight, getWidth() - 20, stackedRowHeight - 6 };
        return { (int)index * (blockWidth + blockGap), 0, blockWidth, getHeight() };
    }

    void openCallOut()
    {
        if (parameters == nullptr || callOut != nullptr) return;
        // Inside the editor (not a window of its own): it takes the editor's
        // look, and a host's plug-in window keeps it.
        juce::Component* host = findParentComponentOfClass<juce::AudioProcessorEditor>();
        if (host == nullptr) host = getTopLevelComponent();
        if (host == nullptr || host == this) return;
        auto content = std::make_unique<QuickMacros>(true);
        content->attach(*parameters);
        content->onEdit = onEdit;
        content->onMenu = onMenu;
        callOutContent = content.get();
        auto& box = juce::CallOutBox::launchAsynchronously(std::move(content),
                                                          host->getLocalArea(&quickButton, quickButton.getLocalBounds()), host);
        callOut = &box;
    }

    void timerCallback() override
    {
        if ((juce::Time::getMillisecondCounterHiRes() - highlightStart) / 1000.0 > highlightSeconds)
        {
            stopTimer();
            highlighted.clear();
        }
        repaint();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuickMacros)
};
