#include "ExportPanel.h"

ExportPanel::ExportPanel() : progressBar(progressValue)
{
    // Cache controls
    addAndMakeVisible(cacheButton);
    cacheButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a5a2a));
    cacheButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffaaffaa));
    cacheButton.onClick = [this]
    {
        if (state == CacheState::Idle || state == CacheState::Ready)
        {
            startCaching();
        }
        else if (state == CacheState::Caching)
        {
            state = CacheState::Ready;
            cacheButton.setButtonText("Re-Cache");
            cacheButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff444444));
            cacheButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcccccc));
            cacheStatusLabel.setText("Cached " + juce::String(processorPtr ? (int)processorPtr->getAudioCache().size() : 0) + " samples (" +
                                    formatTime(processorPtr ? processorPtr->getCacheStartTime() : 0.0) + " - " +
                                    formatTime(processorPtr ? processorPtr->getCacheEndTime() : 0.0) + ")",
                                    juce::dontSendNotification);
            showCacheControls(true);
            showExportControls(true);
            stopTimer();
            repaint();
        }
    };

    addAndMakeVisible(cacheStatusLabel);
    cacheStatusLabel.setText("Click Start, then play in your DAW", juce::dontSendNotification);
    cacheStatusLabel.setColour(juce::Label::textColourId, juce::Colour(0xff888888));
    cacheStatusLabel.setFont(juce::FontOptions(12.0f));
    cacheStatusLabel.setJustificationType(juce::Justification::centred);

    addAndMakeVisible(cacheTimeLabel);
    cacheTimeLabel.setText("", juce::dontSendNotification);
    cacheTimeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff666666));
    cacheTimeLabel.setFont(juce::FontOptions(10.0f));
    cacheTimeLabel.setJustificationType(juce::Justification::centred);

    // Resolution
    addAndMakeVisible(resolutionLabel);
    resolutionLabel.setText("Resolution", juce::dontSendNotification);
    resolutionLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    resolutionLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(resolutionBox);
    resolutionBox.addItem("720p (1280x720)", 1);
    resolutionBox.addItem("1080p (1920x1080)", 2);
    resolutionBox.addItem("1440p (2560x1440)", 3);
    resolutionBox.addItem("4K (3840x2160)", 4);
    resolutionBox.addItem("Custom", 5);
    resolutionBox.setSelectedId(2, juce::dontSendNotification);
    resolutionBox.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff333333));
    resolutionBox.setColour(juce::ComboBox::textColourId, juce::Colour(0xffcccccc));
    resolutionBox.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffaaaaaa));

    addAndMakeVisible(customResLabel);
    customResLabel.setText("W x H:", juce::dontSendNotification);
    customResLabel.setColour(juce::Label::textColourId, juce::Colour(0xff888888));
    customResLabel.setFont(juce::FontOptions(10.0f));

    addAndMakeVisible(customWidth);
    customWidth.setText("1920");
    customWidth.setColour(juce::TextEditor::textColourId, juce::Colour(0xffcccccc));
    customWidth.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff333333));
    customWidth.setInputRestrictions(5, "0123456789");

    addAndMakeVisible(customHeight);
    customHeight.setText("1080");
    customHeight.setColour(juce::TextEditor::textColourId, juce::Colour(0xffcccccc));
    customHeight.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff333333));
    customHeight.setInputRestrictions(5, "0123456789");

    // FPS
    addAndMakeVisible(fpsLabel);
    fpsLabel.setText("Frame Rate", juce::dontSendNotification);
    fpsLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    fpsLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(fpsBox);
    fpsBox.addItem("24 fps", 1);
    fpsBox.addItem("30 fps", 2);
    fpsBox.addItem("60 fps", 3);
    fpsBox.setSelectedId(2, juce::dontSendNotification);
    fpsBox.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff333333));
    fpsBox.setColour(juce::ComboBox::textColourId, juce::Colour(0xffcccccc));
    fpsBox.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffaaaaaa));

    // Bitrate
    addAndMakeVisible(bitrateLabel);
    bitrateLabel.setText("Bitrate (Mbps)", juce::dontSendNotification);
    bitrateLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    bitrateLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(bitrateSlider);
    bitrateSlider.setRange(1.0, 100.0, 0.5);
    bitrateSlider.setValue(20.0, juce::dontSendNotification);
    bitrateSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    bitrateSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, 18);
    bitrateSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xff4488cc));
    bitrateSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xffdddddd));
    bitrateSlider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffcccccc));
    bitrateSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff333333));

    addAndMakeVisible(bitrateValueLabel);
    bitrateValueLabel.setText("20 Mbps", juce::dontSendNotification);
    bitrateValueLabel.setColour(juce::Label::textColourId, juce::Colour(0xff888888));
    bitrateValueLabel.setFont(juce::FontOptions(10.0f));
    bitrateSlider.onValueChange = [this]
    {
        double val = bitrateSlider.getValue();
        bitrateValueLabel.setText(juce::String(val, 1) + " Mbps", juce::dontSendNotification);
    };

    // Format
    addAndMakeVisible(formatLabel);
    formatLabel.setText("Format", juce::dontSendNotification);
    formatLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    formatLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(formatBox);
    formatBox.addItem("MP4 (H.264)", 1);
    formatBox.addItem("MOV (H.264)", 2);
    formatBox.setSelectedId(1, juce::dontSendNotification);
    formatBox.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff333333));
    formatBox.setColour(juce::ComboBox::textColourId, juce::Colour(0xffcccccc));
    formatBox.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffaaaaaa));

    // CPU usage
    addAndMakeVisible(cpuLabel);
    cpuLabel.setText("% of CPU to use", juce::dontSendNotification);
    cpuLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    cpuLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(cpuSlider);
    cpuSlider.setRange(10.0, 100.0, 10.0);
    cpuSlider.setValue(100.0, juce::dontSendNotification);
    cpuSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    cpuSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    cpuSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xffcc8844));
    cpuSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xffdddddd));
    cpuSlider.setTooltip("Higher = faster export, but makes your computer slower while rendering.");

    addAndMakeVisible(cpuValueLabel);
    cpuValueLabel.setText("100%", juce::dontSendNotification);
    cpuValueLabel.setColour(juce::Label::textColourId, juce::Colour(0xff888888));
    cpuValueLabel.setFont(juce::FontOptions(10.0f));
    cpuSlider.onValueChange = [this]
    {
        cpuValueLabel.setText(juce::String((int)cpuSlider.getValue()) + "%", juce::dontSendNotification);
    };

    // Buttons
    addAndMakeVisible(backButton);
    backButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff444444));
    backButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcccccc));
    backButton.onClick = [this]
    {
        if (state == CacheState::Caching)
        {
            state = CacheState::Idle;
            if (processorPtr) processorPtr->clearAudioCache();
            cacheButton.setButtonText("Start Caching");
            cacheButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a5a2a));
            cacheButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffaaffaa));
            cacheStatusLabel.setText("Click Start, then play in your DAW", juce::dontSendNotification);
            cacheTimeLabel.setText("", juce::dontSendNotification);
            showCacheControls(true);
            showExportControls(false);
            stopTimer();
        }
        else
        {
            // If an export is still running (e.g. user backed out mid-export),
            // ask it to stop so it doesn't keep running in the background and
            // block re-entering the panel.
            if (processorPtr && processorPtr->isExporting())
                processorPtr->requestExportCancel();
            if (onBack)
                onBack();
        }
    };

    addAndMakeVisible(exportButton);
    exportButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a5a2a));
    exportButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffaaffaa));
    exportButton.onClick = [this] { startExport(); };

    addAndMakeVisible(browseButton);
    browseButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff444444));
    browseButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcccccc));
    browseButton.onClick = [this]
    {
        auto ext = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";
        auto current = getOutputPath();
        juce::FileChooser chooser("Choose Export Location", juce::File(current), juce::String("*") + ext);
        chooser.launchAsync(juce::FileBrowserComponent::saveMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, ext](const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (file != juce::File{})
                {
                    auto path = file.getFullPathName();
                    if (!file.getFileExtension().equalsIgnoreCase(ext))
                        path += ext;
                    outputPath.setText(path, juce::dontSendNotification);
                }
            });
    };

    addAndMakeVisible(outputLabel);
    outputLabel.setText("Save to", juce::dontSendNotification);
    outputLabel.setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));
    outputLabel.setFont(juce::FontOptions(12.0f));

    addAndMakeVisible(outputPath);
    outputPath.setText(getOutputPath(), juce::dontSendNotification);
    outputPath.setColour(juce::TextEditor::textColourId, juce::Colour(0xffcccccc));
    outputPath.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff333333));
    outputPath.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff4488cc));
    outputPath.setFont(juce::FontOptions(11.0f));
    outputPath.setTooltip("Full path where the video will be saved. You can edit the file name here.");

    addAndMakeVisible(progressBar);
    progressBar.setVisible(false);

    auto updateCustomVisibility = [this]
    {
        bool isCustom = resolutionBox.getSelectedId() == 5;
        customResLabel.setVisible(isCustom);
        customWidth.setVisible(isCustom);
        customHeight.setVisible(isCustom);
    };
    resolutionBox.onChange = updateCustomVisibility;
    updateCustomVisibility();

    formatBox.onChange = [this]
    {
        auto ext = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";
        auto path = outputPath.getText().trim();
        if (path.isNotEmpty())
        {
            auto f = juce::File(path);
            auto curExt = f.getFileExtension();
            if (curExt.equalsIgnoreCase(".mp4") || curExt.equalsIgnoreCase(".mov"))
            {
                auto withoutExt = path.dropLastCharacters(curExt.length());
                outputPath.setText(withoutExt + ext, juce::dontSendNotification);
            }
        }
    };

    showCacheControls(true);
    showExportControls(false);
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

void ExportPanel::setProcessor(LyricVSTAudioProcessor* processor)
{
    processorPtr = processor;

    // If the window was closed and reopened while an export was still running
    // on the processor, resume showing its progress instead of starting fresh.
    if (processorPtr && processorPtr->isExporting() && state != CacheState::Exporting)
    {
        state = CacheState::Exporting;
        showCacheControls(false);
        showExportControls(false);
        progressBar.setVisible(true);
        progressValue = processorPtr->getExportProgress().progress;
        startTimerHz(10);
        repaint();
    }
}

void ExportPanel::updateCrtParams(const CrtParams& params)
{
    if (!(crtParams == params))
        crtParams = params;
}

bool ExportPanel::isExportActive() const
{
    return processorPtr != nullptr && processorPtr->isExporting();
}

void ExportPanel::feedAudioData(double time, float bass, float mid, float treble, float rms)
{
    if (state != CacheState::Caching || processorPtr == nullptr) return;

    processorPtr->feedAudioCache(time, bass, mid, treble, rms);

    cacheTimeLabel.setText(formatTime(processorPtr->getCacheStartTime()) + " -> " + formatTime(processorPtr->getCacheEndTime()) +
                           "  (" + juce::String((int)processorPtr->getAudioCache().size()) + " samples)",
                           juce::dontSendNotification);
}

void ExportPanel::feedRawAudio(const std::vector<float>& samples)
{
    if (state != CacheState::Caching) return;
    if (processorPtr) processorPtr->feedRawAudioSamples(samples);
}

void ExportPanel::resetCache()
{
    if (processorPtr) processorPtr->clearAudioCache();
    state = CacheState::Idle;
    cacheButton.setButtonText("Start Caching");
    cacheButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a5a2a));
    cacheButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffaaffaa));
    cacheStatusLabel.setText("Click Start, then play in your DAW", juce::dontSendNotification);
    cacheTimeLabel.setText("", juce::dontSendNotification);
    showCacheControls(true);
    showExportControls(false);
}

void ExportPanel::showCacheControls(bool show)
{
    cacheButton.setVisible(show);
    cacheStatusLabel.setVisible(show);
    cacheTimeLabel.setVisible(show);
}

void ExportPanel::showExportControls(bool show)
{
    resolutionLabel.setVisible(show);
    resolutionBox.setVisible(show);
    fpsLabel.setVisible(show);
    fpsBox.setVisible(show);
    bitrateLabel.setVisible(show);
    bitrateSlider.setVisible(show);
    bitrateValueLabel.setVisible(show);
    formatLabel.setVisible(show);
    formatBox.setVisible(show);
    cpuLabel.setVisible(show);
    cpuSlider.setVisible(show);
    cpuValueLabel.setVisible(show);
    outputLabel.setVisible(show);
    browseButton.setVisible(show);
    outputPath.setVisible(show);
    exportButton.setVisible(show);

    bool isCustom = resolutionBox.getSelectedId() == 5;
    customResLabel.setVisible(show && isCustom);
    customWidth.setVisible(show && isCustom);
    customHeight.setVisible(show && isCustom);
}

void ExportPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1a1a1a));

    g.setColour(juce::Colour(0xff00aaff));
    g.setFont(juce::FontOptions(16.0f));
    g.drawText("EXPORT VIDEO", 10, 10, getWidth() - 20, 24, juce::Justification::centredLeft, false);

    g.setColour(juce::Colour(0xff444444));
    g.drawLine(10.0f, 36.0f, (float)(getWidth() - 10), 36.0f, 1.0f);

    // Draw waveform
    auto waveBounds = juce::Rectangle<int>(15, 45, getWidth() - 30, getHeight() / 3);
    drawWaveform(g, waveBounds);

    if (state == CacheState::Caching)
    {
        // Animated recording indicator
        float pulse = 0.5f + 0.5f * std::sin(juce::Time::getMillisecondCounterHiRes() * 0.005f);
        g.setColour(juce::Colour::fromFloatRGBA(1.0f, 0.2f, 0.2f, pulse));
        g.fillEllipse((float)(getWidth() / 2 - 5), 38.0f, 10.0f, 10.0f);
    }

    if (state == CacheState::Exporting)
    {
        g.setColour(juce::Colour(0xffffb444));
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("EXPORTING - You may close this window; the export will finish in the background",
                   10, getHeight() - 40, getWidth() - 20, 24,
                   juce::Justification::centred, false);
    }
}

void ExportPanel::drawWaveform(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    g.setColour(juce::Colour(0xff222222));
    g.fillRect(bounds);

    g.setColour(juce::Colour(0xff333333));
    g.drawRect(bounds.toFloat(), 1.0f);

    if (processorPtr == nullptr || !processorPtr->hasAudioCache())
    {
        g.setColour(juce::Colour(0xff555555));
        g.setFont(juce::FontOptions(11.0f));
        g.drawText(state == CacheState::Caching ? "Listening..." : "No cached audio",
                   bounds, juce::Justification::centred, true);
        return;
    }

    const auto& audioCache = processorPtr->getAudioCache();
    double cacheStartTime = processorPtr->getCacheStartTime();
    double cacheEndTime = processorPtr->getCacheEndTime();

    float w = (float)bounds.getWidth();
    float h = (float)bounds.getHeight();
    float x0 = (float)bounds.getX();
    float y0 = (float)bounds.getY();
    double duration = cacheEndTime - cacheStartTime;
    if (duration <= 0.0) return;

    float midY = y0 + h * 0.5f;

    // Find max peak across all channels to auto-scale
    float maxPeak = 0.001f;
    for (auto& s : audioCache)
    {
        maxPeak = juce::jmax(maxPeak, s.bass, s.mid, s.treble);
    }
    float scale = (h * 0.45f) / maxPeak;

    // Draw center line
    g.setColour(juce::Colour(0xff3a3a3a));
    g.drawLine(x0, midY, x0 + w, midY, 1.0f);

    // Draw bass (red)
    g.setColour(juce::Colour::fromFloatRGBA(0.8f, 0.2f, 0.2f, 0.7f));
    juce::Path bassPath;
    bool started = false;
    for (int i = 0; i < (int)audioCache.size(); ++i)
    {
        float frac = (float)((audioCache[i].time - cacheStartTime) / duration);
        float x = x0 + frac * w;
        float y = midY - audioCache[i].bass * scale;
        if (!started) { bassPath.startNewSubPath(x, y); started = true; }
        else bassPath.lineTo(x, y);
    }
    g.strokePath(bassPath, juce::PathStrokeType(1.5f));

    // Draw mid (green)
    g.setColour(juce::Colour::fromFloatRGBA(0.2f, 0.8f, 0.3f, 0.7f));
    juce::Path midPath;
    started = false;
    for (int i = 0; i < (int)audioCache.size(); ++i)
    {
        float frac = (float)((audioCache[i].time - cacheStartTime) / duration);
        float x = x0 + frac * w;
        float y = midY - audioCache[i].mid * scale;
        if (!started) { midPath.startNewSubPath(x, y); started = true; }
        else midPath.lineTo(x, y);
    }
    g.strokePath(midPath, juce::PathStrokeType(1.5f));

    // Draw treble (blue)
    g.setColour(juce::Colour::fromFloatRGBA(0.3f, 0.5f, 1.0f, 0.7f));
    juce::Path treblePath;
    started = false;
    for (int i = 0; i < (int)audioCache.size(); ++i)
    {
        float frac = (float)((audioCache[i].time - cacheStartTime) / duration);
        float x = x0 + frac * w;
        float y = midY - audioCache[i].treble * scale;
        if (!started) { treblePath.startNewSubPath(x, y); started = true; }
        else treblePath.lineTo(x, y);
    }
    g.strokePath(treblePath, juce::PathStrokeType(1.5f));

    // RMS envelope fill
    g.setColour(juce::Colour::fromFloatRGBA(0.4f, 0.6f, 0.8f, 0.15f));
    juce::Path rmsFill;
    rmsFill.startNewSubPath(x0, midY);
    for (int i = 0; i < (int)audioCache.size(); ++i)
    {
        float frac = (float)((audioCache[i].time - cacheStartTime) / duration);
        float x = x0 + frac * w;
        rmsFill.lineTo(x, midY - audioCache[i].rms * scale);
    }
    for (int i = (int)audioCache.size() - 1; i >= 0; --i)
    {
        float frac = (float)((audioCache[i].time - cacheStartTime) / duration);
        float x = x0 + frac * w;
        rmsFill.lineTo(x, midY + audioCache[i].rms * scale);
    }
    rmsFill.closeSubPath();
    g.fillPath(rmsFill);

    // Time labels
    g.setColour(juce::Colour(0xff888888));
    g.setFont(juce::FontOptions(9.0f));
    g.drawText(formatTime(cacheStartTime), bounds.reduced(4).removeFromLeft(60), juce::Justification::centredLeft, false);
    g.drawText(formatTime(cacheEndTime), bounds.reduced(4).removeFromRight(60), juce::Justification::centredRight, false);

    // Legend
    auto legend = bounds.withTop(bounds.getBottom() - 16).reduced(4);
    g.setFont(juce::FontOptions(9.0f));
    int lx = legend.getX();
    g.setColour(juce::Colour::fromFloatRGBA(0.8f, 0.2f, 0.2f, 0.9f));
    g.drawText("BASS", lx, legend.getY(), 30, 14, juce::Justification::centredLeft, false);
    lx += 32;
    g.setColour(juce::Colour::fromFloatRGBA(0.2f, 0.8f, 0.3f, 0.9f));
    g.drawText("MID", lx, legend.getY(), 25, 14, juce::Justification::centredLeft, false);
    lx += 28;
    g.setColour(juce::Colour::fromFloatRGBA(0.3f, 0.5f, 1.0f, 0.9f));
    g.drawText("TREBLE", lx, legend.getY(), 35, 14, juce::Justification::centredLeft, false);
}

void ExportPanel::resized()
{
    auto bounds = getLocalBounds().reduced(15);
    int y = 45;
    int labelW = 120;
    int controlW = bounds.getWidth() - labelW - 10;
    int waveH = getHeight() / 3;

    // Cache controls (always at top)
    auto waveArea = juce::Rectangle<int>(bounds.getX(), y, bounds.getWidth(), waveH);
    y += waveH + 8;

    cacheButton.setBounds(bounds.getX(), y, 150, 24);
    cacheStatusLabel.setBounds(bounds.getX() + 160, y, controlW - 140, 24);
    y += 28;
    cacheTimeLabel.setBounds(bounds.getX(), y, bounds.getWidth(), 16);
    y += 24;

    // Export controls
    resolutionLabel.setBounds(bounds.getX(), y, labelW, 20);
    resolutionBox.setBounds(bounds.getX() + labelW + 10, y, controlW, 20);
    y += 28;

    customResLabel.setBounds(bounds.getX() + labelW + 10, y, 40, 18);
    customWidth.setBounds(bounds.getX() + labelW + 55, y, 70, 18);
    customHeight.setBounds(bounds.getX() + labelW + 135, y, 70, 18);
    y += 26;

    fpsLabel.setBounds(bounds.getX(), y, labelW, 20);
    fpsBox.setBounds(bounds.getX() + labelW + 10, y, controlW, 20);
    y += 32;

    bitrateLabel.setBounds(bounds.getX(), y, labelW, 20);
    bitrateSlider.setBounds(bounds.getX() + labelW + 10, y, controlW - 90, 20);
    bitrateValueLabel.setBounds(bounds.getX() + labelW + controlW - 75, y, 80, 20);
    y += 32;

    formatLabel.setBounds(bounds.getX(), y, labelW, 20);
    formatBox.setBounds(bounds.getX() + labelW + 10, y, controlW, 20);
    y += 32;

    cpuLabel.setBounds(bounds.getX(), y, labelW, 20);
    cpuSlider.setBounds(bounds.getX() + labelW + 10, y, controlW - 90, 20);
    cpuValueLabel.setBounds(bounds.getX() + labelW + controlW - 75, y, 80, 20);
    y += 32;

    outputLabel.setBounds(bounds.getX(), y, labelW, 20);
    browseButton.setBounds(bounds.getX() + labelW + 10, y, 70, 20);
    outputPath.setBounds(bounds.getX() + labelW + 85, y, controlW - 70, 20);
    y += 30;

    progressBar.setBounds(bounds.getX(), y, bounds.getWidth(), 20);
    y += 30;

    int btnW = (bounds.getWidth() - 10) / 2;
    backButton.setBounds(bounds.getX(), y, btnW, 30);
    exportButton.setBounds(bounds.getX() + btnW + 10, y, btnW, 30);
}

void ExportPanel::startCaching()
{
    if (state == CacheState::Caching) return;

    state = CacheState::Caching;
    if (processorPtr) processorPtr->startAudioCache();
    if (onCacheStart) onCacheStart();
    cacheButton.setButtonText("Stop Caching");
    cacheButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff6a3a2a));
    cacheButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffffaa88));
    cacheStatusLabel.setText("Playing... cache audio as you go", juce::dontSendNotification);
    cacheTimeLabel.setText("", juce::dontSendNotification);
    showCacheControls(true);
    showExportControls(false);
    startTimerHz(15);
}

void ExportPanel::startExport()
{
    if (processorPtr == nullptr || processorPtr->isExporting()) return;

    VideoExporter::ExportSettings settings;
    settings.fps = fpsBox.getSelectedId() == 1 ? 24 : (fpsBox.getSelectedId() == 3 ? 60 : 30);
    settings.bitrate = (int)(bitrateSlider.getValue() * 1000000.0);

    int resId = resolutionBox.getSelectedId();
    if (resId == 1) { settings.width = 1280; settings.height = 720; }
    else if (resId == 2) { settings.width = 1920; settings.height = 1080; }
    else if (resId == 3) { settings.width = 2560; settings.height = 1440; }
    else if (resId == 4) { settings.width = 3840; settings.height = 2160; }
    else
    {
        settings.width = juce::jlimit(64, 7680, customWidth.getText().getIntValue());
        settings.height = juce::jlimit(64, 4320, customHeight.getText().getIntValue());
    }

    settings.outputPath = getOutputPath();
    if (settings.outputPath.isEmpty()) return;

    int cores = (int)std::thread::hardware_concurrency();
    if (cores < 1) cores = 4;
    int cpuPct = (int)cpuSlider.getValue();
    settings.renderThreads = juce::jmax(1, (int)std::lround(cores * cpuPct / 100.0));

    state = CacheState::Exporting;
    showCacheControls(false);
    showExportControls(false);
    progressBar.setVisible(true);
    progressValue = 0.0;
    startTimerHz(10);

    processorPtr->startExport(settings, crtParams, audioSampleRate);
}

juce::String ExportPanel::getOutputPath()
{
    auto ext = formatBox.getSelectedId() == 2 ? ".mov" : ".mp4";

    auto path = outputPath.getText().trim();
    if (path.isEmpty())
    {
        auto desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
        auto timestamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
        return desktop.getFullPathName() + "/LyricVST_" + timestamp + ext;
    }

    auto f = juce::File(path);
    auto curExt = f.getFileExtension();
    if (curExt.equalsIgnoreCase(".mp4") || curExt.equalsIgnoreCase(".mov"))
    {
        if (!curExt.equalsIgnoreCase(ext))
            path = path.dropLastCharacters(curExt.length()) + ext;
    }
    else
    {
        path += ext;
    }
    return path;
}

juce::String ExportPanel::formatTime(double seconds)
{
    int mins = (int)(seconds / 60.0);
    double secs = seconds - mins * 60.0;
    return juce::String(mins) + ":" + juce::String(secs, 2);
}

void ExportPanel::timerCallback()
{
    if (state == CacheState::Exporting)
    {
        if (processorPtr == nullptr || !processorPtr->isExporting())
        {
            stopTimer();
            progressBar.setVisible(false);
            progressValue = 0.0;
            state = CacheState::Ready;
            cacheStatusLabel.setText("Export complete!", juce::dontSendNotification);
            showCacheControls(true);
            showExportControls(true);
        }
        else
        {
            progressValue = processorPtr->getExportProgress().progress;
        }
    }
    else if (state == CacheState::Caching)
    {
        repaint();
    }
}
