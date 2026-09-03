#include "ExportPanel.h"

namespace
{
constexpr juce::uint32 pageColour = 0xff090d14;
constexpr juce::uint32 panelColour = 0xff111824;
constexpr juce::uint32 raisedColour = 0xff182231;
constexpr juce::uint32 borderColour = 0xff26344a;
constexpr juce::uint32 textColour = 0xffe8eef7;
constexpr juce::uint32 mutedColour = 0xff8491a6;
constexpr juce::uint32 accentColour = 0xff5de1c1;
constexpr juce::uint32 blueColour = 0xff718cff;
constexpr juce::uint32 dangerColour = 0xffff6b7a;
}

ExportPanel::ExportPanel() : progressBar(progressValue)
{
    auto configureLabel = [this](juce::Label& label, const juce::String& text)
    {
        addAndMakeVisible(label);
        label.setText(text, juce::dontSendNotification);
        label.setColour(juce::Label::textColourId, juce::Colour(textColour));
        label.setFont(juce::FontOptions(12.0f));
    };

    configureLabel(titleLabel, "DAW BOUNCE EXPORT");
    titleLabel.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    titleLabel.setColour(juce::Label::textColourId, juce::Colour(accentColour));

    configureLabel(subtitleLabel,
                   "Arm once, then export your project normally. LyricVSTv2 renders the video from the same offline audio pass.");
    subtitleLabel.setColour(juce::Label::textColourId, juce::Colour(mutedColour));

    configureLabel(stateLabel, "READY TO ARM");
    stateLabel.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    stateLabel.setColour(juce::Label::textColourId, juce::Colour(accentColour));

    configureLabel(stateDetailLabel, "Choose a destination and settings below.");
    stateDetailLabel.setColour(juce::Label::textColourId, juce::Colour(mutedColour));
    stateDetailLabel.setJustificationType(juce::Justification::centredRight);

    configureLabel(resolutionLabel, "Resolution");
    configureLabel(fpsLabel, "Frame rate");
    configureLabel(bitrateLabel, "Video bitrate");
    configureLabel(formatLabel, "Container");
    configureLabel(cpuLabel, "Render CPU");
    configureLabel(outputLabel, "Video destination");
    configureLabel(customResLabel, "Custom size");
    customResLabel.setColour(juce::Label::textColourId, juce::Colour(mutedColour));
    customResLabel.setFont(juce::FontOptions(11.0f));

    auto configureCombo = [this](juce::ComboBox& box)
    {
        addAndMakeVisible(box);
        box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(raisedColour));
        box.setColour(juce::ComboBox::textColourId, juce::Colour(textColour));
        box.setColour(juce::ComboBox::arrowColourId, juce::Colour(accentColour));
        box.setColour(juce::ComboBox::outlineColourId, juce::Colour(borderColour));
    };

    configureCombo(resolutionBox);
    resolutionBox.addItem("HD 720p  ·  1280 × 720", 1);
    resolutionBox.addItem("Full HD  ·  1920 × 1080", 2);
    resolutionBox.addItem("QHD  ·  2560 × 1440", 3);
    resolutionBox.addItem("4K UHD  ·  3840 × 2160", 4);
    resolutionBox.addItem("Custom", 5);
    resolutionBox.setSelectedId(2, juce::dontSendNotification);

    configureCombo(fpsBox);
    fpsBox.addItem("24 fps  ·  cinematic", 1);
    fpsBox.addItem("30 fps  ·  standard", 2);
    fpsBox.addItem("60 fps  ·  smooth", 3);
    fpsBox.setSelectedId(2, juce::dontSendNotification);

    configureCombo(formatBox);
    formatBox.addItem("MP4  ·  H.264", 1);
    formatBox.addItem("MOV  ·  H.264", 2);
    formatBox.setSelectedId(1, juce::dontSendNotification);

    auto configureEditor = [this](juce::TextEditor& editor)
    {
        addAndMakeVisible(editor);
        editor.setColour(juce::TextEditor::textColourId, juce::Colour(textColour));
        editor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(raisedColour));
        editor.setColour(juce::TextEditor::outlineColourId, juce::Colour(borderColour));
        editor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(blueColour));
        editor.setFont(juce::FontOptions(12.0f));
    };

    configureEditor(customWidth);
    customWidth.setText("1920", false);
    customWidth.setInputRestrictions(5, "0123456789");
    configureEditor(customHeight);
    customHeight.setText("1080", false);
    customHeight.setInputRestrictions(5, "0123456789");
    configureEditor(outputPath);
    outputPath.setTooltip("The video is written here while your DAW exports its audio.");

    auto configureSlider = [this](juce::Slider& slider, double minimum,
                                  double maximum, double interval, double initial)
    {
        addAndMakeVisible(slider);
        slider.setRange(minimum, maximum, interval);
        slider.setValue(initial, juce::dontSendNotification);
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
        slider.setColour(juce::Slider::trackColourId, juce::Colour(accentColour));
        slider.setColour(juce::Slider::thumbColourId, juce::Colour(textColour));
        slider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(textColour));
        slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(raisedColour));
        slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(borderColour));
    };

    configureSlider(bitrateSlider, 1.0, 100.0, 0.5, 20.0);
    bitrateSlider.setTextValueSuffix(" Mbps");
    configureSlider(cpuSlider, 10.0, 100.0, 10.0, 100.0);
    cpuSlider.setTextValueSuffix(" %");
    cpuSlider.setTooltip("Higher values make the DAW bounce finish sooner, but use more CPU.");

    addAndMakeVisible(browseButton);
    browseButton.setColour(juce::TextButton::buttonColourId, juce::Colour(raisedColour));
    browseButton.setColour(juce::TextButton::textColourOffId, juce::Colour(textColour));
    browseButton.onClick = [this]
    {
        const auto extension = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";
        auto chooser = std::make_shared<juce::FileChooser>(
            "Choose video destination", juce::File(getOutputPath()), "*" + juce::String(extension));
        chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, chooser, extension](const juce::FileChooser& fileChooser)
            {
                auto file = fileChooser.getResult();
                if (file == juce::File{})
                    return;
                auto path = file.getFullPathName();
                if (!file.getFileExtension().equalsIgnoreCase(extension))
                    path += extension;
                outputPath.setText(path, juce::dontSendNotification);
            });
    };

    addAndMakeVisible(backButton);
    backButton.setColour(juce::TextButton::buttonColourId, juce::Colour(raisedColour));
    backButton.setColour(juce::TextButton::textColourOffId, juce::Colour(textColour));
    backButton.onClick = [this]
    {
        if (onBack)
            onBack();
    };

    addAndMakeVisible(armButton);
    armButton.setColour(juce::TextButton::buttonColourId, juce::Colour(accentColour));
    armButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff07110f));
    armButton.onClick = [this]
    {
        if (processorPtr != nullptr && processorPtr->isExporting())
        {
            processorPtr->requestExportCancel();
            stateDetailLabel.setText("Stopping export safely...", juce::dontSendNotification);
        }
        else
        {
            armExport();
        }
    };

    addAndMakeVisible(progressBar);
    progressBar.setColour(juce::ProgressBar::backgroundColourId, juce::Colour(raisedColour));
    progressBar.setColour(juce::ProgressBar::foregroundColourId, juce::Colour(accentColour));
    progressBar.setVisible(false);

    resolutionBox.onChange = [this]
    {
        const bool custom = resolutionBox.getSelectedId() == 5;
        customResLabel.setVisible(custom);
        customWidth.setVisible(custom);
        customHeight.setVisible(custom);
        resized();
    };

    formatBox.onChange = [this]
    {
        const auto extension = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";
        auto path = outputPath.getText().trim();
        auto currentExtension = juce::File(path).getFileExtension();
        if (currentExtension.equalsIgnoreCase(".mp4") || currentExtension.equalsIgnoreCase(".mov"))
            outputPath.setText(path.dropLastCharacters(currentExtension.length()) + extension,
                               juce::dontSendNotification);
    };

    auto desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
    outputPath.setText(desktop.getChildFile("LyricVSTv2_Video.mp4").getFullPathName(), false);
    resolutionBox.onChange();
    startTimerHz(10);
}

ExportPanel::~ExportPanel()
{
    stopTimer();
}

void ExportPanel::setExportData(const CrtParams& params, double sampleRate)
{
    crtParams = params;
    audioSampleRate = sampleRate;
}

void ExportPanel::updateCrtParams(const CrtParams& params)
{
    crtParams = params;
}

void ExportPanel::setProcessor(LyricVSTAudioProcessor* processor)
{
    processorPtr = processor;
    if (processorPtr != nullptr)
    {
        const auto progress = processorPtr->getExportProgress();
        if (progress.outputPath.isNotEmpty())
            outputPath.setText(progress.outputPath, juce::dontSendNotification);
        updateStateDisplay(progress);
    }
}

bool ExportPanel::isExportActive() const
{
    return processorPtr != nullptr && processorPtr->isExporting();
}

void ExportPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(pageColour));

    auto bounds = getLocalBounds().reduced(26);
    auto header = bounds.removeFromTop(70);
    juce::ignoreUnused(header);

    auto workflow = bounds.removeFromTop(132);
    g.setColour(juce::Colour(panelColour));
    g.fillRoundedRectangle(workflow.toFloat(), 14.0f);
    g.setColour(juce::Colour(borderColour));
    g.drawRoundedRectangle(workflow.toFloat(), 14.0f, 1.0f);

    const int stepY = workflow.getY() + 28;
    const int stepWidth = workflow.getWidth() / 3;
    const juce::String stepTitles[] = { "ARM", "BOUNCE", "DELIVER" };
    const juce::String stepDetails[] = { "Lock export settings", "Export audio in your DAW", "Video finishes automatically" };
    for (int i = 0; i < 3; ++i)
    {
        const int centreX = workflow.getX() + stepWidth * i + stepWidth / 2;
        g.setColour(i == 0 ? juce::Colour(accentColour) : juce::Colour(blueColour));
        g.fillEllipse((float)centreX - 11.0f, (float)stepY - 11.0f, 22.0f, 22.0f);
        g.setColour(juce::Colour(pageColour));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(juce::String(i + 1), centreX - 11, stepY - 11, 22, 22,
                   juce::Justification::centred, false);

        if (i < 2)
        {
            g.setColour(juce::Colour(borderColour));
            g.drawLine((float)centreX + 18.0f, (float)stepY,
                       (float)(centreX + stepWidth - 18), (float)stepY, 1.0f);
        }

        g.setColour(juce::Colour(textColour));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(stepTitles[i], centreX - stepWidth / 2 + 8, stepY + 17,
                   stepWidth - 16, 18, juce::Justification::centred, false);
        g.setColour(juce::Colour(mutedColour));
        g.setFont(juce::FontOptions(10.0f));
        g.drawFittedText(stepDetails[i], centreX - stepWidth / 2 + 12, stepY + 35,
                         stepWidth - 24, 30, juce::Justification::centred, 2);
    }

    bounds.removeFromTop(14);
    auto settings = bounds;
    settings.removeFromBottom(66);
    g.setColour(juce::Colour(panelColour));
    g.fillRoundedRectangle(settings.toFloat(), 14.0f);
    g.setColour(juce::Colour(borderColour));
    g.drawRoundedRectangle(settings.toFloat(), 14.0f, 1.0f);
    g.setColour(juce::Colour(accentColour));
    g.fillRoundedRectangle((float)settings.getX() + 18.0f, (float)settings.getY() + 18.0f,
                           3.0f, 18.0f, 1.5f);
    g.setColour(juce::Colour(textColour));
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText("EXPORT SETTINGS", settings.getX() + 30, settings.getY() + 16,
               settings.getWidth() - 48, 22, juce::Justification::centredLeft, false);

    const auto progress = processorPtr != nullptr ? processorPtr->getExportProgress()
                                                  : VideoExporter::ExportProgress{};
    if (progress.state == VideoExporter::State::error)
    {
        g.setColour(juce::Colour(dangerColour));
        g.drawRoundedRectangle(workflow.toFloat().reduced(1.0f), 14.0f, 1.5f);
    }
}

void ExportPanel::resized()
{
    auto bounds = getLocalBounds().reduced(26);
    auto header = bounds.removeFromTop(70);
    titleLabel.setBounds(header.removeFromTop(30));
    subtitleLabel.setBounds(header.removeFromTop(24));

    auto workflow = bounds.removeFromTop(132);
    auto stateRow = workflow.removeFromBottom(32).reduced(18, 0);
    stateLabel.setBounds(stateRow.removeFromLeft(170));
    stateDetailLabel.setBounds(stateRow);

    bounds.removeFromTop(14);
    auto footer = bounds.removeFromBottom(66);
    auto settings = bounds.reduced(18);
    settings.removeFromTop(38);

    const int columnGap = 28;
    auto leftColumn = settings.removeFromLeft((settings.getWidth() - columnGap) / 2);
    settings.removeFromLeft(columnGap);
    auto rightColumn = settings;

    auto placeRow = [](juce::Rectangle<int>& column, juce::Label& label,
                       juce::Component& control, int height = 30)
    {
        auto row = column.removeFromTop(46);
        label.setBounds(row.removeFromLeft(106));
        control.setBounds(row.withHeight(height).withCentre(row.getCentre()));
    };

    placeRow(leftColumn, resolutionLabel, resolutionBox);
    if (resolutionBox.getSelectedId() == 5)
    {
        auto row = leftColumn.removeFromTop(42);
        customResLabel.setBounds(row.removeFromLeft(106));
        customWidth.setBounds(row.removeFromLeft((row.getWidth() - 10) / 2).withHeight(28));
        row.removeFromLeft(10);
        customHeight.setBounds(row.withHeight(28));
    }
    placeRow(leftColumn, fpsLabel, fpsBox);
    placeRow(leftColumn, formatLabel, formatBox);

    placeRow(rightColumn, bitrateLabel, bitrateSlider);
    placeRow(rightColumn, cpuLabel, cpuSlider);

    auto outputRow = rightColumn.removeFromTop(46);
    outputLabel.setBounds(outputRow.removeFromLeft(106));
    auto chooseArea = outputRow.removeFromRight(102);
    outputRow.removeFromRight(8);
    outputPath.setBounds(outputRow.withHeight(30));
    browseButton.setBounds(chooseArea.withHeight(30));

    progressBar.setBounds(rightColumn.removeFromTop(30));

    footer.reduce(0, 14);
    backButton.setBounds(footer.removeFromLeft(150));
    armButton.setBounds(footer.removeFromRight(210));
}

void ExportPanel::armExport()
{
    if (processorPtr == nullptr)
        return;

    auto settings = collectSettings();
    outputPath.setText(settings.outputPath, juce::dontSendNotification);
    if (!processorPtr->armDawExport(settings, crtParams))
    {
        stateLabel.setText("COULD NOT ARM", juce::dontSendNotification);
        stateLabel.setColour(juce::Label::textColourId, juce::Colour(dangerColour));
        stateDetailLabel.setText("Check the destination and try again.", juce::dontSendNotification);
        return;
    }

    updateStateDisplay(processorPtr->getExportProgress());
}

void ExportPanel::timerCallback()
{
    if (processorPtr != nullptr)
        updateStateDisplay(processorPtr->getExportProgress());
}

void ExportPanel::updateStateDisplay(const VideoExporter::ExportProgress& progress)
{
    const bool active = progress.state == VideoExporter::State::armed
                     || progress.state == VideoExporter::State::capturing
                     || progress.state == VideoExporter::State::finalizing;
    setControlsEnabled(!active);
    armButton.setButtonText(active ? "Cancel Export"
                                   : progress.state == VideoExporter::State::complete
                                       ? "Arm Another Export" : "Arm for DAW Export");
    armButton.setColour(juce::TextButton::buttonColourId,
                        active ? juce::Colour(dangerColour) : juce::Colour(accentColour));

    progressValue = progress.progress;
    progressBar.setVisible(progress.state == VideoExporter::State::capturing
                           || progress.state == VideoExporter::State::finalizing);

    juce::String stateText = "READY TO ARM";
    juce::Colour stateColour(accentColour);
    switch (progress.state)
    {
        case VideoExporter::State::armed:      stateText = "WAITING FOR DAW"; break;
        case VideoExporter::State::capturing:  stateText = "RENDERING LIVE"; break;
        case VideoExporter::State::finalizing: stateText = "FINALIZING"; break;
        case VideoExporter::State::complete:   stateText = "EXPORT COMPLETE"; break;
        case VideoExporter::State::error:      stateText = "EXPORT NEEDS ATTENTION"; stateColour = juce::Colour(dangerColour); break;
        case VideoExporter::State::idle:        break;
    }
    stateLabel.setText(stateText, juce::dontSendNotification);
    stateLabel.setColour(juce::Label::textColourId, stateColour);

    auto detail = progress.hasError ? progress.errorText : progress.statusText;
    if (detail.isEmpty())
        detail = "Choose a destination and settings below.";
    if (progress.state == VideoExporter::State::complete && progress.outputPath.isNotEmpty())
        detail += "  ·  " + progress.outputPath;
    stateDetailLabel.setText(detail, juce::dontSendNotification);
    repaint();
}

void ExportPanel::setControlsEnabled(bool enabled)
{
    resolutionBox.setEnabled(enabled);
    customWidth.setEnabled(enabled);
    customHeight.setEnabled(enabled);
    fpsBox.setEnabled(enabled);
    bitrateSlider.setEnabled(enabled);
    formatBox.setEnabled(enabled);
    cpuSlider.setEnabled(enabled);
    outputPath.setEnabled(enabled);
    browseButton.setEnabled(enabled);
}

VideoExporter::ExportSettings ExportPanel::collectSettings() const
{
    VideoExporter::ExportSettings settings;
    settings.fps = fpsBox.getSelectedId() == 1 ? 24
                 : fpsBox.getSelectedId() == 3 ? 60 : 30;
    settings.bitrate = (int)std::lround(bitrateSlider.getValue() * 1000000.0);

    switch (resolutionBox.getSelectedId())
    {
        case 1: settings.width = 1280; settings.height = 720; break;
        case 3: settings.width = 2560; settings.height = 1440; break;
        case 4: settings.width = 3840; settings.height = 2160; break;
        case 5:
            settings.width = juce::jlimit(64, 7680, customWidth.getText().getIntValue());
            settings.height = juce::jlimit(64, 4320, customHeight.getText().getIntValue());
            break;
        default: settings.width = 1920; settings.height = 1080; break;
    }

    // YUV420 requires even dimensions.
    settings.width += settings.width & 1;
    settings.height += settings.height & 1;
    settings.outputPath = getOutputPath();

    int cores = (int)std::thread::hardware_concurrency();
    if (cores < 1)
        cores = 4;
    settings.renderThreads = juce::jmax(1, (int)std::lround(cores * cpuSlider.getValue() / 100.0));
    return settings;
}

juce::String ExportPanel::getOutputPath() const
{
    const auto wantedExtension = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";
    auto path = outputPath.getText().trim();
    if (path.isEmpty())
    {
        auto desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
        auto timestamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
        path = desktop.getChildFile("LyricVSTv2_" + timestamp + wantedExtension).getFullPathName();
    }

    auto extension = juce::File(path).getFileExtension();
    if (extension.equalsIgnoreCase(".mp4") || extension.equalsIgnoreCase(".mov"))
        return path.dropLastCharacters(extension.length()) + wantedExtension;
    return path + wantedExtension;
}

juce::String ExportPanel::formatTime(double seconds)
{
    const int wholeSeconds = juce::jmax(0, (int)seconds);
    return juce::String(wholeSeconds / 60) + ":"
         + juce::String(wholeSeconds % 60).paddedLeft('0', 2);
}
