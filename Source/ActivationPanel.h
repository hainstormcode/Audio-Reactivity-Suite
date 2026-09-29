#pragma once

#include "LyricLookAndFeel.h"
#include "Licence.h"

// Activating a demo copy (Licence.h, DemoExport.h), over the editor: the
// activation code from the purchase, checked online this one time, or a
// licence file (chosen, or dropped on the panel). The editor removes the
// panel once a licence is installed, or when it is closed ("Not now").
class ActivationPanel final : public juce::Component,
                              public juce::FileDragAndDropTarget,
                              private juce::Timer
{
public:
    ActivationPanel();
    ~ActivationPanel() override;
    // "Not now" or Escape: the editor removes the panel.
    std::function<void()> onClose;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;
    bool keyPressed(const juce::KeyPress& key) override;

    // What the buttons do (also for tests).
    void activate(const juce::String& typedCode);
    void useLicenceText(const juce::String& text);
    // Picks up the server's answer (the panel's timer; tests call it too).
    void update();
    bool isActivating() const { return activation != nullptr; }
    juce::String getStatus() const { return status.getText(); }

private:
    juce::Label title, detail, status;
    juce::TextEditor codeEditor;
    juce::TextButton activateButton { "Activate" }, fileButton { "Use a licence file..." }, closeButton { "Not now" };
    juce::HyperlinkButton buyLink;
    std::unique_ptr<Licence::Activation> activation;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> card;
    bool dragOver = false;

    void timerCallback() override { update(); }
    void showStatus(const juce::String& text, juce::Colour colour);
    void setActivating(bool busy);
    void chooseLicenceFile();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ActivationPanel)
};
