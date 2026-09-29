#include "ActivationPanel.h"
#include "Edition.h"

ActivationPanel::ActivationPanel()
{
    setTitle(juce::String("Activate ") + Edition::productName);
    setWantsKeyboardFocus(true);

    addAndMakeVisible(title);
    title.setText(juce::String("Activate ") + Edition::productName, juce::dontSendNotification);
    title.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, LyricTheme::text);
    title.setJustificationType(juce::Justification::centred);

    addAndMakeVisible(detail);
    detail.setText(juce::String("Enter the activation code from your purchase to export without the watermark, "
                                "with every setting. ") + Edition::productName
                       + " checks it online this one time; after that it works offline, for good.",
                   juce::dontSendNotification);
    detail.setFont(juce::FontOptions(13.0f));
    detail.setColour(juce::Label::textColourId, LyricTheme::muted);
    detail.setJustificationType(juce::Justification::centred);

    addAndMakeVisible(codeEditor);
    codeEditor.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.0f, juce::Font::plain));
    codeEditor.setJustification(juce::Justification::centred);
    codeEditor.setIndents(12, 10);
    codeEditor.setTextToShowWhenEmpty(juce::String(Edition::audioLab ? "ALAB" : "LYRC") + "-XXXXX-XXXXX-XXXXX-XXXXX",
                                      LyricTheme::subtle);
    codeEditor.setColour(juce::TextEditor::backgroundColourId, LyricTheme::canvas);
    codeEditor.setColour(juce::TextEditor::textColourId, LyricTheme::text);
    codeEditor.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
    codeEditor.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    codeEditor.onReturnKey = [this] { activate(codeEditor.getText()); };
    codeEditor.onEscapeKey = [this] { if (onClose) onClose(); };
    codeEditor.onTextChange = [this] { status.setText({}, juce::dontSendNotification); };

    addAndMakeVisible(activateButton);
    activateButton.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
    activateButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
    activateButton.onClick = [this] { activate(codeEditor.getText()); };

    addAndMakeVisible(status);
    status.setFont(juce::FontOptions(12.5f));
    status.setJustificationType(juce::Justification::centred);

    addAndMakeVisible(fileButton);
    fileButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    fileButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    fileButton.setTooltip("Activate with a licence file: one saved from another computer, or sent by support");
    fileButton.onClick = [this] { chooseLicenceFile(); };

    addAndMakeVisible(closeButton);
    closeButton.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    closeButton.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
    closeButton.setTooltip("Keep using the demo (exports with the watermark)");
    closeButton.onClick = [this] { if (onClose) onClose(); };

    if (const auto shop = Licence::purchaseUrl(); shop.isNotEmpty())
    {
        addAndMakeVisible(buyLink);
        buyLink.setButtonText(juce::String("Buy ") + Edition::productName);
        buyLink.setURL(juce::URL(shop));
        buyLink.setFont(juce::FontOptions(13.0f), false);
        buyLink.setColour(juce::HyperlinkButton::textColourId, LyricTheme::accentBlue);
    }
}

ActivationPanel::~ActivationPanel()
{
    stopTimer();
    activation.reset(); // Cancels a request still under way.
}

void ActivationPanel::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas.withAlpha(0.92f));
    const auto area = card.toFloat();
    g.setGradientFill(juce::ColourGradient(LyricTheme::accent.withAlpha(0.08f), area.getCentreX(), area.getY(),
                                           LyricTheme::panel, area.getCentreX(), area.getBottom(), false));
    g.fillRoundedRectangle(area, 10.0f);
    g.setColour(dragOver ? LyricTheme::accent : LyricTheme::border);
    g.drawRoundedRectangle(area.reduced(0.5f), 10.0f, dragOver ? 2.0f : 1.0f);

    // The wordmark's bars, as on the welcome panel.
    const float heights[] { 8, 14, 24, 33, 20, 29, 17, 11, 6 };
    const float y = (float)title.getY() - 24.0f;
    for (int i = 0; i < 9; ++i)
    {
        g.setColour(LyricTheme::accent.withAlpha(0.32f + 0.06f * (float)(4 - std::abs(4 - i))));
        g.fillRoundedRectangle(area.getCentreX() - 30.0f + (float)i * 7.0f, y - heights[i] * 0.5f, 3.0f, heights[i], 1.5f);
    }
}

void ActivationPanel::resized()
{
    card = getLocalBounds().withSizeKeepingCentre(juce::jmin(480, getWidth() - 32), juce::jmin(356, getHeight() - 32));
    closeButton.setBounds(card.getRight() - 96, card.getY() + 10, 86, 26);
    auto area = card.reduced(28, 24);
    area.removeFromTop(44); // The wordmark.
    title.setBounds(area.removeFromTop(30));
    area.removeFromTop(6);
    detail.setBounds(area.removeFromTop(56));
    area.removeFromTop(14);
    codeEditor.setBounds(area.removeFromTop(40));
    area.removeFromTop(10);
    activateButton.setBounds(area.removeFromTop(36));
    status.setBounds(area.removeFromTop(38));
    auto links = area.removeFromTop(30);
    if (buyLink.isVisible())
        buyLink.setBounds(links.removeFromRight(links.getWidth() / 2).reduced(4, 0));
    fileButton.setBounds(buyLink.isVisible() ? links.reduced(4, 0) : links.withSizeKeepingCentre(200, links.getHeight()));
}

bool ActivationPanel::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1 && juce::File(files[0]).hasFileExtension("licence");
}

void ActivationPanel::fileDragEnter(const juce::StringArray&, int, int)
{
    dragOver = true;
    repaint();
}

void ActivationPanel::fileDragExit(const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

void ActivationPanel::filesDropped(const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    useLicenceText(juce::File(files[0]).loadFileAsString());
}

bool ActivationPanel::keyPressed(const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey) return false;
    if (onClose) onClose();
    return true;
}

void ActivationPanel::activate(const juce::String& typedCode)
{
    if (activation != nullptr) return;
    const auto code = Licence::tidyCode(typedCode);
    if (code.isEmpty())
    {
        showStatus("That does not look like an activation code. Copy it from your purchase email.", LyricTheme::danger);
        return;
    }
    activation = std::make_unique<Licence::Activation>(code);
    setActivating(true);
    startTimerHz(10);
}

void ActivationPanel::useLicenceText(const juce::String& text)
{
    const auto result = Licence::install(text);
    if (result.failed())
        showStatus(result.getErrorMessage(), LyricTheme::danger);
    else
        showStatus("Activated. Thank you!", LyricTheme::success);
}

void ActivationPanel::update()
{
    if (activation == nullptr || !activation->isFinished()) return;
    const auto result = activation->getResult();
    activation.reset();
    stopTimer();
    setActivating(false);
    if (result.failed())
        showStatus(result.getErrorMessage(), LyricTheme::danger);
    else
        showStatus("Activated. Thank you!", LyricTheme::success);
}

void ActivationPanel::showStatus(const juce::String& text, juce::Colour colour)
{
    status.setColour(juce::Label::textColourId, colour);
    status.setText(text, juce::dontSendNotification);
}

void ActivationPanel::setActivating(bool busy)
{
    codeEditor.setEnabled(!busy);
    activateButton.setEnabled(!busy);
    fileButton.setEnabled(!busy);
    activateButton.setButtonText(busy ? "Activating..." : "Activate");
    if (busy) showStatus("Checking the code with the activation server...", LyricTheme::muted);
}

void ActivationPanel::chooseLicenceFile()
{
    // Where a licence from support usually lands.
    auto start = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
    if (!start.isDirectory()) start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser>("Choose your licence file", start, "*.licence");
    juce::Component::SafePointer<ActivationPanel> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe](const juce::FileChooser& fc)
                         {
                             if (safe != nullptr && fc.getResult().existsAsFile())
                                 safe->useLicenceText(fc.getResult().loadFileAsString());
                         });
}
