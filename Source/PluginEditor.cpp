#include "PluginProcessor.h"
#include "PluginEditor.h"

LyricVSTAudioProcessorEditor::LyricVSTAudioProcessorEditor(LyricVSTAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p),
      timeline(processor.getLyricManager())
{
    setLookAndFeel(&lookAndFeel);
    setSize(1080, 780);
    setResizable(true, true);
    setResizeLimits(760, 620, 3280, 2340);

    // CRT preview - added directly, no viewport wrapper
    addAndMakeVisible(crtRenderer);

    // Lyric line editor
    addAndMakeVisible(lyricEditor);
    lyricEditor.setLyricManager(&processor.getLyricManager());
    lastSeenStateVersion = processor.getLyricManager().stateVersion.load();
    lyricEditor.onLyricsChanged = [this]
    {
        localLyricChange = true;
        timeline.refreshEvents();
    };

    // Timeline
    addAndMakeVisible(timeline);
    timeline.onEventTimingChanged = [this](int idx, double time) {
        processor.getLyricManager().updateTiming(idx, time);
    };
    timeline.onEventSelected = [this](int idx) {
        lyricEditor.selectRow(idx, false);
    };

    // Inspector inside viewport for scrollable settings
    settingsViewport.setViewedComponent(&inspector, false);
    settingsViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    settingsViewport.setScrollBarThickness(8);
    addAndMakeVisible(settingsViewport);
    inspector.attachToParameters(processor.getAPVTS());
    inspector.onCustomFontSelected = [this](const juce::File& fontFile)
    {
        crtRenderer.setCustomFontFile(fontFile);
    };

    // Export button
    addAndMakeVisible(exportButton);
    exportButton.setButtonText("Export Video");
    exportButton.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
    exportButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
    exportButton.onClick = [this]
    {
        showExportPanel = true;
        exportPanel.setExportData(getCurrentCrtParams(), processor.getAudioSampleRate());
        exportPanel.setProcessor(&processor);
        resized();
        repaint();
    };

    // Export panel
    addAndMakeVisible(exportPanel);
    exportPanel.setVisible(false);
    exportPanel.onBack = [this]
    {
        showExportPanel = false;
        resized();
        repaint();
    };
    exportPanel.setProcessor(&processor);

    // Fullscreen button
    addAndMakeVisible(fullscreenButton);
    fullscreenButton.setButtonText("Focus Preview");
    fullscreenButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    fullscreenButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    fullscreenButton.onClick = [this]
    {
        previewFullscreen = !previewFullscreen;
        fullscreenButton.setButtonText(previewFullscreen ? "Exit Preview" : "Focus Preview");
        resized();
        repaint();
    };

    // Preset controls
    addAndMakeVisible(presetSelector);
    presetSelector.setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
    presetSelector.setColour(juce::ComboBox::textColourId, LyricTheme::text);
    presetSelector.setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
    presetSelector.setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
    presetSelector.addListener(this);
    refreshPresetList();

    addAndMakeVisible(savePresetButton);
    savePresetButton.setButtonText("Save");
    savePresetButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    savePresetButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    savePresetButton.onClick = [this] { openPresetDialog(true); };

    addAndMakeVisible(loadPresetButton);
    loadPresetButton.setButtonText("Browse");
    loadPresetButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    loadPresetButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    loadPresetButton.onClick = [this] { openPresetDialog(false); };

    addAndMakeVisible(deletePresetButton);
    deletePresetButton.setButtonText("Remove");
    deletePresetButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    deletePresetButton.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
    deletePresetButton.onClick = [this]
    {
        auto name = presetSelector.getText();
        presetManager.deletePreset(name);
        refreshPresetList();
    };

    // Status
    addAndMakeVisible(statusLabel);
    statusLabel.setText("Paste lyrics  ·  Play the DAW  ·  Tap ↓ to place each line",
                       juce::dontSendNotification);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    statusLabel.setFont(juce::FontOptions(11.5f));

    // Preview quality slider (top right)
    addAndMakeVisible(previewQualityLabel);
    previewQualityLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    previewQualityLabel.setFont(juce::FontOptions(11.0f));
    previewQualityLabel.setJustificationType(juce::Justification::centredRight);

    addAndMakeVisible(previewQualitySlider);
    previewQualitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    previewQualitySlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    previewQualitySlider.setColour(juce::Slider::trackColourId, LyricTheme::accentBlue);
    previewQualitySlider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
    previewQualitySlider.setTooltip("Preview quality: lower = lighter on CPU. 100% matches the exported video exactly.");
    previewQualityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), "render_scale", previewQualitySlider);
    previewQualitySlider.onValueChange = [this]
    {
        float v = (float)previewQualitySlider.getValue();
        previewQualityLabel.setText("Quality " + juce::String((int)std::lround(v * 100.0f)) + "%",
                                    juce::dontSendNotification);
    };
    previewQualitySlider.setValue(renderScaleParam.load(), juce::dontSendNotification);
    previewQualityLabel.setText("Quality " + juce::String((int)std::lround(renderScaleParam.load() * 100.0f)) + "%",
                                juce::dontSendNotification);

    // Clear all timing button (subtle, bottom-left)
    addAndMakeVisible(clearTimingButton);
    clearTimingButton.setButtonText("Clear Timing");
    clearTimingButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    clearTimingButton.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
    clearTimingButton.setColour(juce::TextButton::buttonOnColourId, LyricTheme::raised);
    clearTimingButton.setColour(juce::TextButton::textColourOnId, LyricTheme::muted);
    clearTimingButton.setTooltip("Clear all timing assignments on the timeline");
    clearTimingButton.onClick = [this]
    {
        juce::NativeMessageBox::showOkCancelBox(
            juce::AlertWindow::WarningIcon,
            "Clear All Timing?",
            "This will remove the timing assignments for all words.\nThe lyrics themselves will not be deleted.",
            this,
            juce::ModalCallbackFunction::create([this](int result)
            {
                if (result == 1)
                {
                    processor.getLyricManager().clearAllTiming();
                    timeline.refreshEvents();
                    lyricEditor.rebuild();
                    statusLabel.setText("All timing cleared", juce::dontSendNotification);
                }
            }));
    };

    wireParameters();
    startTimerHz(15);
    setWantsKeyboardFocus(true);
}

LyricVSTAudioProcessorEditor::~LyricVSTAudioProcessorEditor()
{
    auto& apvts = processor.getAPVTS();
    const juce::StringArray paramIds = {"glow","bloom","scanlines","warp","noise","chromatic",
                                        "bg_brightness","text_size","text_brightness","opacity","shake","sensitivity",
                                        "crt_static","static_brightness","font_choice","text_hue","text_saturation",
                                        "render_scale",
                                         "bg_rotation","bg_scale","bg_blur","tracking",
                                        "camera_zoom","camera_rotation","spectrum_influence",
                                        "bass_sens","mid_sens","treble_sens","color_tint",
                                        "shadow_offset_x","shadow_offset_y","shadow_blur","shadow_brightness",
                                        "film_grain","light_leak","light_leak_hue",
                                        "line_spacing",
                                        "resonance_amount","resonance_node_size","resonance_line_width","resonance_spring","resonance_damping"};
    for (auto& id : paramIds)
        apvts.removeParameterListener(id, this);

    inspector.detachFromParameters();
    setLookAndFeel(nullptr);
}

void LyricVSTAudioProcessorEditor::openPresetDialog(bool saveMode)
{
    class PresetNameDialog : public juce::Component, public juce::ListBoxModel
    {
    public:
        PresetNameDialog(LyricVSTAudioProcessorEditor* ed, bool isSaveMode)
            : editor(ed), saveMode(isSaveMode)
        {
            auto& presets = editor->presetManager.getPresets();
            for (const auto& p : presets)
            {
                if (p.isFactory)
                    factoryNames.add(p.name);
                else
                    userNames.add(p.name);
            }
            buildFlatList();

            if (saveMode)
            {
                addAndMakeVisible(nameEditor);
                nameEditor.setText("My Preset");
                nameEditor.selectAll();
                nameEditor.onReturnKey = [this] { dismiss(true); };

                addAndMakeVisible(okBtn);
                okBtn.setButtonText("Save");
                okBtn.onClick = [this] { dismiss(true); };

                addAndMakeVisible(cancelBtn);
                cancelBtn.setButtonText("Cancel");
                cancelBtn.onClick = [this] { dismiss(false); };
            }
            else
            {
                addAndMakeVisible(presetNameLabel);
                presetNameLabel.setColour(juce::Label::textColourId, LyricTheme::text);

                addAndMakeVisible(createdLabel);
                createdLabel.setColour(juce::Label::textColourId, LyricTheme::muted);

                addAndMakeVisible(openInFinderBtn);
                openInFinderBtn.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
                openInFinderBtn.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
                openInFinderBtn.onClick = [this]
                {
                    int row = listBox.getSelectedRow();
                    if (row < 0 || row >= flatItems.size() || flatItems.getReference(row).isHeader) return;
                    auto name = flatItems.getReference(row).text;
                    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                        .getChildFile("Hainstorm").getChildFile("LyricVST").getChildFile("Presets");
                    auto file = dir.getChildFile(name + ".xml");
                    if (file.existsAsFile()) file.revealToUser();
                };

                addAndMakeVisible(loadPresetBtn);
                loadPresetBtn.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
                loadPresetBtn.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
                loadPresetBtn.onClick = [this] { loadSelectedPreset(); };

                addAndMakeVisible(placeholderLabel);
                placeholderLabel.setText("Select a preset", juce::dontSendNotification);
                placeholderLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
                placeholderLabel.setJustificationType(juce::Justification::centred);
                presetNameLabel.setVisible(false);
                createdLabel.setVisible(false);
                openInFinderBtn.setVisible(false);
                loadPresetBtn.setVisible(false);
            }

            addAndMakeVisible(listBox);
            listBox.setModel(this);
            listBox.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff0d131d));
            listBox.setColour(juce::ListBox::textColourId, LyricTheme::text);
            listBox.setMultipleSelectionEnabled(false);
        }

        int getNumRows() override { return flatItems.size(); }

        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool rowIsSelected) override
        {
            if (row < 0 || row >= flatItems.size()) return;
            const auto& item = flatItems.getReference(row);
            if (rowIsSelected && !item.isHeader)
            {
                g.setColour(LyricTheme::accentBlue.withAlpha(0.35f));
                g.fillRect(0, 0, width, height);
            }
            g.setColour(item.isHeader ? LyricTheme::accent : LyricTheme::text.withAlpha(0.9f));
            g.setFont(item.isHeader ? juce::Font(juce::FontOptions(14.0f, juce::Font::bold))
                                    : juce::Font(juce::FontOptions(13.0f)));
            int indent = item.isHeader ? 10 : 25;
            g.drawText(item.text, indent, 0, width - indent - 10, height, juce::Justification::centredLeft);
        }

        void selectedRowsChanged(int) override
        {
            if (saveMode)
            {
                int row = listBox.getSelectedRow();
                if (row >= 0 && row < flatItems.size() && !flatItems.getReference(row).isHeader)
                    nameEditor.setText(flatItems.getReference(row).text, juce::dontSendNotification);
                return;
            }
            int row = listBox.getSelectedRow();
            if (row < 0 || row >= flatItems.size() || flatItems.getReference(row).isHeader)
            {
                presetNameLabel.setVisible(false);
                createdLabel.setVisible(false);
                openInFinderBtn.setVisible(false);
                loadPresetBtn.setVisible(false);
                placeholderLabel.setVisible(true);
                return;
            }

            auto name = flatItems.getReference(row).text;
            presetNameLabel.setText(name, juce::dontSendNotification);
            presetNameLabel.setVisible(true);
            loadPresetBtn.setVisible(true);
            placeholderLabel.setVisible(false);

            auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                .getChildFile("Hainstorm").getChildFile("LyricVST").getChildFile("Presets");
            auto file = dir.getChildFile(name + ".xml");

            if (file.existsAsFile())
            {
                auto modTime = file.getLastModificationTime();
                createdLabel.setText("Modified: " + modTime.formatted("%b %d, %Y"), juce::dontSendNotification);
                createdLabel.setVisible(true);
                openInFinderBtn.setVisible(true);
            }
            else
            {
                createdLabel.setText("Built-in preset", juce::dontSendNotification);
                createdLabel.setVisible(true);
                openInFinderBtn.setVisible(false);
            }
        }

        void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
        {
            if (!saveMode && row >= 0 && row < flatItems.size() && !flatItems.getReference(row).isHeader)
                loadSelectedPreset();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(LyricTheme::canvas.withAlpha(0.92f));
            auto panel = getLocalBounds().reduced(40).withSizeKeepingCentre(550, 520);
            g.setColour(LyricTheme::panel);
            g.fillRoundedRectangle(panel.toFloat(), 12.0f);
            g.setColour(LyricTheme::border);
            g.drawRoundedRectangle(panel.toFloat(), 12.0f, 1.5f);

            g.setColour(LyricTheme::text);
            g.setFont(18.0f);
            g.drawText(saveMode ? "Save Preset" : "Load Preset",
                       panel.getX(), panel.getY() + 12, panel.getWidth(), 28, juce::Justification::centred);

            if (saveMode)
            {
                g.setFont(14.0f);
                g.drawText("Name:", panel.getX() + 20, panel.getY() + 52, 50, 24, juce::Justification::centredRight);
            }
            else
            {
                g.setColour(LyricTheme::border);
                int dividerX = panel.getX() + 280;
                g.drawLine((float)dividerX, (float)(panel.getY() + 50),
                           (float)dividerX, (float)(panel.getBottom() - 15), 1.0f);
            }
        }

        void resized() override
        {
            auto panel = getLocalBounds().reduced(40).withSizeKeepingCentre(550, 520);
            if (saveMode)
            {
                nameEditor.setBounds(panel.getX() + 75, panel.getY() + 52, 230, 24);
                okBtn.setBounds(panel.getX() + 100, panel.getY() + 84, 160, 26);
                cancelBtn.setBounds(panel.getX() + 290, panel.getY() + 84, 160, 26);
                listBox.setBounds(panel.getX() + 15, panel.getY() + 120, panel.getWidth() - 30, panel.getHeight() - 140);
            }
            else
            {
                auto listArea = juce::Rectangle<int>(panel.getX() + 15, panel.getY() + 50, 260, panel.getHeight() - 65);
                auto detailArea = juce::Rectangle<int>(panel.getX() + 295, panel.getY() + 50, 240, panel.getHeight() - 65);

                listBox.setBounds(listArea);

                presetNameLabel.setBounds(detailArea.getX(), detailArea.getY() + 10, detailArea.getWidth(), 24);
                createdLabel.setBounds(detailArea.getX(), detailArea.getY() + 40, detailArea.getWidth(), 18);
                openInFinderBtn.setBounds(detailArea.getX() + 10, detailArea.getY() + 75, detailArea.getWidth() - 20, 28);
                loadPresetBtn.setBounds(detailArea.getX() + 10, detailArea.getY() + 115, detailArea.getWidth() - 20, 32);
                placeholderLabel.setBounds(detailArea.getX(), detailArea.getY() + 70, detailArea.getWidth(), 30);
            }
        }

        void mouseUp(const juce::MouseEvent& e) override
        {
            auto panel = getLocalBounds().reduced(40).withSizeKeepingCentre(550, 520);
            if (!panel.toFloat().contains(e.getPosition().toFloat()))
                dismiss(false);
        }

        void dismiss(bool confirmed)
        {
            if (confirmed && saveMode)
            {
                auto name = nameEditor.getText();
                if (name.isNotEmpty())
                {
                    bool exists = false;
                    for (const auto& p : editor->presetManager.getPresets())
                    {
                        if (p.name == name) { exists = true; break; }
                    }

                    if (exists)
                    {
                        juce::NativeMessageBox::showOkCancelBox(
                            juce::AlertWindow::WarningIcon,
                            "Overwrite Preset?",
                            "A preset named \"" + name + "\" already exists.\nDo you want to overwrite it?",
                            editor,
                            juce::ModalCallbackFunction::create([this, name](int result)
                            {
                                if (result == 1)
                                {
                                    performSave(name);
                                    editor->showCrt();
                                }
                                delete this;
                            }));
                        return;
                    }

                    performSave(name);
                }
            }
            editor->showCrt();
            delete this;
        }

        void performSave(const juce::String& name)
        {
            VisualPreset p;
            p.name = name;
            p.glow = editor->glowParam.load(); p.bloom = editor->bloomParam.load();
            p.scanlines = editor->scanlinesParam.load(); p.warp = editor->warpParam.load();
            p.noise = editor->noiseParam.load(); p.chromatic = editor->chromaticParam.load();
            p.bgBrightness = editor->bgBrightnessParam.load(); p.textSize = editor->textSizeParam.load();
            p.opacity = editor->opacityParam.load(); p.shake = editor->shakeParam.load();
            p.sensitivity = editor->sensitivityParam.load();
            p.textHue = editor->textHueParam.load(); p.textSaturation = editor->textSaturationParam.load();
            p.textBrightness = editor->textBrightnessParam.load();
            p.tracking = editor->trackingParam.load();
            p.crtStatic = editor->crtStaticParam.load(); p.staticBrightness = editor->staticBrightnessParam.load();
            p.cameraZoom = editor->cameraZoomParam.load(); p.cameraRotation = editor->cameraRotationParam.load();
            p.bassSens = editor->bassSensParam.load(); p.midSens = editor->midSensParam.load();
            p.trebleSens = editor->trebleSensParam.load(); p.spectrumInfluence = editor->spectrumInfluenceParam.load();
            p.bgRotation = editor->bgRotationParam.load(); p.bgScale = editor->bgScaleParam.load();
            p.bgBlur = editor->bgBlurParam.load();
            p.shadowOffsetX = editor->shadowOffsetXParam.load(); p.shadowOffsetY = editor->shadowOffsetYParam.load();
            p.shadowBlur = editor->shadowBlurParam.load(); p.shadowBrightness = editor->shadowBrightnessParam.load();
            p.filmGrain = editor->filmGrainParam.load();
            p.lightLeak = editor->lightLeakParam.load(); p.lightLeakHue = editor->lightLeakHueParam.load();
            p.colorTint = editor->colorTintParam.load(); p.lineSpacing = editor->lineSpacingParam.load();
            p.resonanceAmount = editor->resonanceAmountParam.load();
            p.resonanceNodeSize = editor->resonanceNodeSizeParam.load();
            p.resonanceLineWidth = editor->resonanceLineWidthParam.load();
            p.resonanceSpring = editor->resonanceSpringParam.load();
            p.resonanceDamping = editor->resonanceDampingParam.load();
            editor->presetManager.savePreset(p);
            editor->refreshPresetList();
            int id = 1;
            for (const auto& preset : editor->presetManager.getPresets())
            {
                if (preset.name == name) { editor->presetSelector.setSelectedId(id, juce::dontSendNotification); break; }
                ++id;
            }
        }

    private:
        struct FlatItem { juce::String text; bool isHeader = false; };
        juce::Array<FlatItem> flatItems;
        juce::StringArray factoryNames, userNames;
        bool saveMode;

        void buildFlatList()
        {
            flatItems.clear();
            if (factoryNames.size() > 0)
            {
                flatItems.add({ "Factory Presets", true });
                for (const auto& n : factoryNames)
                    flatItems.add({ n, false });
            }
            if (userNames.size() > 0)
            {
                flatItems.add({ "User Presets", true });
                for (const auto& n : userNames)
                    flatItems.add({ n, false });
            }
        }

        void loadSelectedPreset()
        {
            int row = listBox.getSelectedRow();
            if (row < 0 || row >= flatItems.size() || flatItems.getReference(row).isHeader) return;
            auto name = flatItems.getReference(row).text;
            auto preset = editor->presetManager.getPresetByName(name);
            editor->loadPreset(preset);
            int id = 1;
            for (const auto& p : editor->presetManager.getPresets())
            {
                if (p.name == name) { editor->presetSelector.setSelectedId(id, juce::dontSendNotification); break; }
                ++id;
            }
            editor->showCrt();
            delete this;
        }

        juce::TextEditor nameEditor;
        juce::TextButton okBtn, cancelBtn;
        juce::ListBox listBox;
        juce::Label presetNameLabel, createdLabel, placeholderLabel;
        juce::TextButton openInFinderBtn{"Open in Finder"};
        juce::TextButton loadPresetBtn{"Load Preset"};
        LyricVSTAudioProcessorEditor* editor;
    };

    auto* dialog = new PresetNameDialog(this, saveMode);
    dialog->setBounds(getLocalBounds());
    crtRenderer.setVisible(false);
    addAndMakeVisible(dialog);
    dialog->toFront(true);
}

void LyricVSTAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas);

    if (previewFullscreen || showExportPanel)
        return;

    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(58);
    auto footer = bounds.removeFromBottom(46);

    g.setColour(LyricTheme::panel);
    g.fillRect(header);
    g.setColour(LyricTheme::border.withAlpha(0.7f));
    g.drawLine(0.0f, (float)header.getBottom() - 0.5f,
               (float)getWidth(), (float)header.getBottom() - 0.5f, 1.0f);

    g.setColour(LyricTheme::accent);
    g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
    g.drawText("LYRIC//MOTION", 18, 10, 170, 20, juce::Justification::centredLeft, false);
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(9.5f));
    g.drawText("AUDIO-REACTIVE VIDEO INSTRUMENT", 18, 30, 180, 16,
               juce::Justification::centredLeft, false);

    auto body = bounds.reduced(12, 10);
    const int gap = 10;
    auto top = body.removeFromTop((int)(body.getHeight() * 0.56f));
    body.removeFromTop(gap);
    auto bottom = body;

    const int lyricWidth = juce::jlimit(225, 350, (int)(top.getWidth() * 0.32f));
    auto lyricCard = top.removeFromLeft(lyricWidth);
    top.removeFromLeft(gap);
    auto previewCard = top;

    const int inspectorWidth = juce::jlimit(230, 285, (int)(bottom.getWidth() * 0.27f));
    auto inspectorCard = bottom.removeFromRight(inspectorWidth);
    bottom.removeFromRight(gap);
    auto timelineCard = bottom;

    auto drawCard = [&g](juce::Rectangle<int> card, const juce::String& title,
                         const juce::String& hint)
    {
        g.setColour(LyricTheme::panel);
        g.fillRoundedRectangle(card.toFloat(), 10.0f);
        g.setColour(LyricTheme::border.withAlpha(0.8f));
        g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 10.0f, 1.0f);
        g.setColour(LyricTheme::accent);
        g.fillRoundedRectangle((float)card.getX() + 12.0f, (float)card.getY() + 11.0f,
                               3.0f, 14.0f, 1.5f);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(title, card.getX() + 22, card.getY() + 8, card.getWidth() - 32, 20,
                   juce::Justification::centredLeft, false);
        if (hint.isNotEmpty() && card.getWidth() > 360)
        {
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(9.5f));
            g.drawText(hint, card.getX() + 128, card.getY() + 8,
                       card.getWidth() - 142, 20, juce::Justification::centredRight, true);
        }
    };

    drawCard(lyricCard, "LYRIC SCRIPT", "");
    drawCard(previewCard, "LIVE PREVIEW", "audio-reactive output");
    drawCard(timelineCard, "TIMING", "drag to refine  ·  ⌘/ctrl + scroll to zoom");
    drawCard(inspectorCard, "LOOK", "");

    g.setColour(LyricTheme::panel);
    g.fillRect(footer);
    g.setColour(LyricTheme::border.withAlpha(0.65f));
    g.drawLine(0.0f, (float)footer.getY() + 0.5f,
               (float)getWidth(), (float)footer.getY() + 0.5f, 1.0f);
}

void LyricVSTAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();

    if (previewFullscreen)
    {
        crtRenderer.setVisible(true);
        fullscreenButton.setVisible(true);
        crtRenderer.setBounds(bounds);
        fullscreenButton.setBounds(bounds.getWidth() - 142, 12, 128, 30);
        lyricEditor.setVisible(false);
        timeline.setVisible(false);
        settingsViewport.setVisible(false);
        presetSelector.setVisible(false);
        savePresetButton.setVisible(false);
        loadPresetButton.setVisible(false);
        deletePresetButton.setVisible(false);
        statusLabel.setVisible(false);
        clearTimingButton.setVisible(false);
        exportButton.setVisible(false);
        exportPanel.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        return;
    }

    if (showExportPanel)
    {
        crtRenderer.setVisible(false);
        lyricEditor.setVisible(false);
        timeline.setVisible(false);
        settingsViewport.setVisible(false);
        presetSelector.setVisible(false);
        savePresetButton.setVisible(false);
        loadPresetButton.setVisible(false);
        deletePresetButton.setVisible(false);
        statusLabel.setVisible(false);
        exportButton.setVisible(false);
        fullscreenButton.setVisible(false);
        clearTimingButton.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        exportPanel.setVisible(true);
        exportPanel.setBounds(bounds);
        return;
    }

    crtRenderer.setVisible(true);
    lyricEditor.setVisible(true);
    timeline.setVisible(true);
    settingsViewport.setVisible(true);
    presetSelector.setVisible(true);
    savePresetButton.setVisible(true);
    loadPresetButton.setVisible(true);
    deletePresetButton.setVisible(true);
    statusLabel.setVisible(true);
    clearTimingButton.setVisible(true);
    exportButton.setVisible(true);
    fullscreenButton.setVisible(true);
    exportPanel.setVisible(false);
    previewQualitySlider.setVisible(true);
    previewQualityLabel.setVisible(true);

    auto header = bounds.removeFromTop(58).reduced(12, 10);
    header.removeFromLeft(190);
    auto qualityArea = header.removeFromRight(188);
    previewQualitySlider.setBounds(qualityArea.removeFromRight(104));
    previewQualityLabel.setBounds(qualityArea);
    header.removeFromRight(10);

    deletePresetButton.setBounds(header.removeFromRight(68));
    header.removeFromRight(6);
    loadPresetButton.setBounds(header.removeFromRight(68));
    header.removeFromRight(6);
    savePresetButton.setBounds(header.removeFromRight(56));
    header.removeFromRight(8);
    presetSelector.setBounds(header);

    auto footer = bounds.removeFromBottom(46).reduced(12, 8);
    clearTimingButton.setBounds(footer.removeFromLeft(104));
    footer.removeFromLeft(10);
    exportButton.setBounds(footer.removeFromRight(132));
    footer.removeFromRight(8);
    fullscreenButton.setBounds(footer.removeFromRight(126));
    footer.removeFromRight(10);
    statusLabel.setBounds(footer);

    auto body = bounds.reduced(12, 10);
    const int gap = 10;
    auto top = body.removeFromTop((int)(body.getHeight() * 0.56f));
    body.removeFromTop(gap);
    auto bottom = body;

    const int lyricWidth = juce::jlimit(225, 350, (int)(top.getWidth() * 0.32f));
    auto lyricCard = top.removeFromLeft(lyricWidth);
    top.removeFromLeft(gap);
    auto previewCard = top;

    const int inspectorWidth = juce::jlimit(230, 285, (int)(bottom.getWidth() * 0.27f));
    auto inspectorCard = bottom.removeFromRight(inspectorWidth);
    bottom.removeFromRight(gap);
    auto timelineCard = bottom;

    lyricEditor.setBounds(lyricCard.reduced(7).withTrimmedTop(26));
    crtRenderer.setBounds(previewCard.reduced(7).withTrimmedTop(26));
    timeline.setBounds(timelineCard.reduced(7).withTrimmedTop(26));
    settingsViewport.setBounds(inspectorCard.reduced(5).withTrimmedTop(28));
    const int viewportContentWidth = juce::jmax(100, settingsViewport.getWidth() - 8);
    inspector.setSize(viewportContentWidth, inspector.getContentHeight());
}

void LyricVSTAudioProcessorEditor::timerCallback()
{
    // Check if LyricManager state changed (e.g. from setStateInformation)
    int currentVersion = processor.getLyricManager().stateVersion.load();
    if (currentVersion != lastSeenStateVersion)
    {
        lastSeenStateVersion = currentVersion;
        if (!localLyricChange)
            lyricEditor.rebuild();
        localLyricChange = false;
        timeline.refreshEvents();
    }

    auto& analyzer = processor.getAnalyzer();
    float bass = analyzer.getBassLevel();
    float mid = analyzer.getMidLevel();
    float treble = analyzer.getTrebleLevel();
    float rms = analyzer.getRMS();

    crtRenderer.setAudioData(bass, mid, treble, rms);

    const auto& events = processor.getLyricManager().getEvents();
    bool isPlaying = false;
    double currentTime = 0.0;

    if (auto* playHead = processor.getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            isPlaying = position->getIsPlaying();
            auto timeInSeconds = position->getTimeInSeconds();
            if (timeInSeconds.hasValue())
            {
                currentTime = *timeInSeconds;
                timeline.setPlayheadPosition(currentTime);
            }
        }
    }

    crtRenderer.setAnimationActive(isPlaying);

    // If this editor was created while an export is already running (window
    // closed and reopened mid-export), open the export panel automatically so
    // the current progress is visible and keeps updating.
    if (!showExportPanel && !exportPanelAutoShown && processor.isExporting())
    {
        exportPanelAutoShown = true;
        showExportPanel = true;
        exportPanel.setExportData(getCurrentCrtParams(), processor.getAudioSampleRate());
        exportPanel.setProcessor(&processor);
        resized();
        repaint();
    }

    // Keep the initial export snapshot current while the panel is open. Once
    // the DAW bounce begins, parameter automation is sampled per audio block
    // directly by the processor.
    if (showExportPanel)
        exportPanel.updateCrtParams(getCurrentCrtParams());

    // Poll for down arrow - works regardless of which component has focus
    bool isDownNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::downKey);
    if (isDownNow && !wasDownArrowDown && isPlaying && !events.empty())
    {
        int idx = processor.getLyricManager().getFirstUnassignedIndex();
        if (idx >= 0)
        {
            processor.getLyricManager().updateTiming(idx, currentTime);
            timeline.refreshEvents();
            timeline.selectEvent(idx);
            lyricEditor.selectRow(idx, false);
            statusLabel.setText("Recorded word " + juce::String(idx + 1) + "/" +
                               juce::String((int)events.size()),
                               juce::dontSendNotification);
        }
    }
    wasDownArrowDown = isDownNow;

    // Poll for backspace/delete - clears the time assignment of the selected word.
    // Ignored while typing in a text editor.
    bool isDeleteNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::backspaceKey)
                    || juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::deleteKey);
    if (isDeleteNow && !wasDeleteDown)
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        bool typingInTextEditor = (dynamic_cast<juce::TextEditor*>(focused) != nullptr);
        if (!typingInTextEditor)
        {
            int idx = lyricEditor.getSelectedRow();
            if (idx >= 0 && idx < (int)events.size() && events[idx].startTime >= 0.0)
            {
                processor.getLyricManager().clearTiming(idx);
                timeline.refreshEvents();
                statusLabel.setText("Cleared timing for word " + juce::String(idx + 1) + "/" +
                                   juce::String((int)events.size()),
                                   juce::dontSendNotification);
            }
        }
    }
    wasDeleteDown = isDeleteNow;

    if (isPlaying && !events.empty())
    {
        int idx = processor.getLyricManager().getActiveLyricIndex(currentTime);
        if (idx >= 0 && idx < (int)events.size())
        {
            lastLyricText = events[idx].text;
            crtRenderer.setLyricText(events[idx].text);
        }
        else
        {
            lastLyricText.clear();
            crtRenderer.setLyricText("");
        }
    }
    else
    {
        // Frozen on last lyric, or placeholder if no lyrics yet
        if (lastLyricText.isNotEmpty())
            crtRenderer.setLyricText(lastLyricText);
        else if (!events.empty())
            crtRenderer.setLyricText(events[0].text);
        else
            crtRenderer.setLyricText("LYRIC VST");
    }

    if (exportPanel.isExportActive())
    {
        auto progress = processor.getExportProgress();
        statusLabel.setText(progress.statusText,
                           juce::dontSendNotification);
        exportButton.setEnabled(false);
        exportButton.setButtonText("Export Active");
    }
    else
    {
        exportButton.setEnabled(true);
        exportButton.setButtonText("Export Video");
    }

    updateCrtParams();

    // Resonance animation: extract nodes when text changes, update physics
    float resAmount = resonanceAmountParam.load();
    if (resAmount > 0.01f && lastLyricText.isNotEmpty())
    {
        if (lastLyricText != lastResonanceText)
        {
            lastResonanceText = lastLyricText;
            int rw = std::max((int)(crtRenderer.getBounds().getWidth() * crtRenderer.getRenderScale()), 32);
            int rh = std::max((int)(crtRenderer.getBounds().getHeight() * crtRenderer.getRenderScale()), 32);
            auto textImg = CrtRenderer::renderTextToImage(lastLyricText, rw, rh, getCurrentCrtParams());
            resonanceEngine.extractNodesFromText(textImg, rw, rh);
        }
        resonanceEngine.update(bass, mid, treble, 1.0f / 15.0f,
                               resonanceSpringParam.load(), resonanceDampingParam.load(),
                               resonanceNodeSizeParam.load());
        crtRenderer.setResonanceData(resonanceEngine.getNodes(), resonanceEngine.getEdges(),
                                     resAmount, resonanceNodeSizeParam.load(), resonanceLineWidthParam.load());
    }
    else
    {
        crtRenderer.setResonanceData({}, {}, 0.0f, 0.0f, 0.0f);
        lastResonanceText.clear();
    }
}

void LyricVSTAudioProcessorEditor::parameterChanged(const juce::String& parameterID, float newValue)
{
    if (parameterID == "glow") glowParam.store(newValue);
    else if (parameterID == "bloom") bloomParam.store(newValue);
    else if (parameterID == "scanlines") scanlinesParam.store(newValue);
    else if (parameterID == "warp") warpParam.store(newValue);
    else if (parameterID == "noise") noiseParam.store(newValue);
    else if (parameterID == "chromatic") chromaticParam.store(newValue);
    else if (parameterID == "bg_brightness") bgBrightnessParam.store(newValue);
    else if (parameterID == "text_size") textSizeParam.store(newValue);
    else if (parameterID == "opacity") opacityParam.store(newValue);
    else if (parameterID == "shake") shakeParam.store(newValue);
    else if (parameterID == "sensitivity") sensitivityParam.store(newValue);
    else if (parameterID == "crt_static") crtStaticParam.store(newValue);
    else if (parameterID == "static_brightness") staticBrightnessParam.store(newValue);
    else if (parameterID == "text_brightness") textBrightnessParam.store(newValue);
    else if (parameterID == "font_choice") fontChoiceParam.store(newValue);
    else if (parameterID == "text_hue")
    {
        // APVTS delivers the denormalised value here, which for a 0..360
        // range is degrees. Never convertFrom0to1 that again: it clamps any
        // degree value >= 1 to 1.0 and maps it to 360 (i.e. red).
        textHueParam.store(newValue);
    }
    else if (parameterID == "text_saturation") textSaturationParam.store(newValue);
    else if (parameterID == "render_scale")
    {
        renderScaleParam.store(newValue);
        crtRenderer.setRenderScale(newValue);
    }
    else if (parameterID == "bg_rotation") bgRotationParam.store(newValue);
    else if (parameterID == "bg_scale") bgScaleParam.store(newValue);
    else if (parameterID == "bg_blur") bgBlurParam.store(newValue);
    else if (parameterID == "tracking") trackingParam.store(newValue);
    else if (parameterID == "camera_zoom") cameraZoomParam.store(newValue);
    else if (parameterID == "camera_rotation") cameraRotationParam.store(newValue);
    else if (parameterID == "spectrum_influence") spectrumInfluenceParam.store(newValue);
    else if (parameterID == "bass_sens") bassSensParam.store(newValue);
    else if (parameterID == "mid_sens") midSensParam.store(newValue);
    else if (parameterID == "treble_sens") trebleSensParam.store(newValue);
    else if (parameterID == "color_tint") colorTintParam.store(newValue);
    else if (parameterID == "shadow_offset_x") shadowOffsetXParam.store(newValue);
    else if (parameterID == "shadow_offset_y") shadowOffsetYParam.store(newValue);
    else if (parameterID == "shadow_blur") shadowBlurParam.store(newValue);
    else if (parameterID == "shadow_brightness") shadowBrightnessParam.store(newValue);
    else if (parameterID == "film_grain") filmGrainParam.store(newValue);
    else if (parameterID == "light_leak") lightLeakParam.store(newValue);
    else if (parameterID == "light_leak_hue")
    {
        lightLeakHueParam.store(newValue);
    }
    else if (parameterID == "line_spacing") lineSpacingParam.store(newValue);
    else if (parameterID == "resonance_amount") resonanceAmountParam.store(newValue);
    else if (parameterID == "resonance_node_size") resonanceNodeSizeParam.store(newValue);
    else if (parameterID == "resonance_line_width") resonanceLineWidthParam.store(newValue);
    else if (parameterID == "resonance_spring") resonanceSpringParam.store(newValue);
    else if (parameterID == "resonance_damping") resonanceDampingParam.store(newValue);
}

void LyricVSTAudioProcessorEditor::comboBoxChanged(juce::ComboBox* combo)
{
    auto name = combo->getText();
    if (name.isNotEmpty())
    {
        auto preset = presetManager.getPresetByName(name);
        loadPreset(preset);
    }
}

void LyricVSTAudioProcessorEditor::wireParameters()
{
    auto& apvts = processor.getAPVTS();
    const juce::StringArray paramIds = {"glow","bloom","scanlines","warp","noise","chromatic",
                                        "bg_brightness","text_size","text_brightness","opacity","shake","sensitivity",
                                        "crt_static","static_brightness","font_choice","text_hue","text_saturation",
                                        "render_scale",
                                         "bg_rotation","bg_scale","bg_blur","tracking",
                                        "camera_zoom","camera_rotation","spectrum_influence",
                                        "bass_sens","mid_sens","treble_sens","color_tint",
                                        "shadow_offset_x","shadow_offset_y","shadow_blur","shadow_brightness",
                                        "film_grain","light_leak","light_leak_hue",
                                        "line_spacing",
                                        "resonance_amount","resonance_node_size","resonance_line_width","resonance_spring","resonance_damping"};
    for (auto& id : paramIds)
    {
        apvts.addParameterListener(id, this);
        if (auto* rangedParam = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(id)))
            parameterChanged(id, rangedParam->convertFrom0to1(rangedParam->getValue()));
    }
}

CrtParams LyricVSTAudioProcessorEditor::getCurrentCrtParams()
{
    CrtParams p;
    p.glow = glowParam.load();
    p.bloom = bloomParam.load();
    p.scanlines = scanlinesParam.load();
    p.warp = warpParam.load();
    p.noise = noiseParam.load();
    p.chromatic = chromaticParam.load();
    p.bgBrightness = bgBrightnessParam.load();
    p.textSize = textSizeParam.load();
    p.textBrightness = textBrightnessParam.load();
    p.opacity = opacityParam.load();
    p.shake = shakeParam.load();
    p.sensitivity = sensitivityParam.load();
    p.crtStatic = crtStaticParam.load();
    p.staticBrightness = staticBrightnessParam.load();
    p.fontChoice = (int)fontChoiceParam.load();
    p.textHue = textHueParam.load();
    p.textSaturation = textSaturationParam.load();
    p.bgRotation = bgRotationParam.load();
    p.bgScale = bgScaleParam.load();
    p.bgBlur = bgBlurParam.load();
    p.tracking = trackingParam.load();
    p.cameraZoom = cameraZoomParam.load();
    p.cameraRotation = cameraRotationParam.load();
    p.spectrumInfluence = spectrumInfluenceParam.load();
    p.bassSens = bassSensParam.load();
    p.midSens = midSensParam.load();
    p.trebleSens = trebleSensParam.load();
    p.colorTint = colorTintParam.load();
    p.shadowOffsetX = shadowOffsetXParam.load();
    p.shadowOffsetY = shadowOffsetYParam.load();
    p.shadowBlur = shadowBlurParam.load();
    p.shadowBrightness = shadowBrightnessParam.load();
    p.filmGrain = filmGrainParam.load();
    p.lightLeak = lightLeakParam.load();
    p.lightLeakHue = lightLeakHueParam.load();
    p.lineSpacing = lineSpacingParam.load();
    p.resonanceAmount = resonanceAmountParam.load();
    p.resonanceNodeSize = resonanceNodeSizeParam.load();
    p.resonanceLineWidth = resonanceLineWidthParam.load();
    p.resonanceSpring = resonanceSpringParam.load();
    p.resonanceDamping = resonanceDampingParam.load();
    return p;
}

void LyricVSTAudioProcessorEditor::updateCrtParams()
{
    crtRenderer.setParams(getCurrentCrtParams());
}

void LyricVSTAudioProcessorEditor::refreshPresetList()
{
    presetSelector.clear();
    int id = 1;
    for (auto& p : presetManager.getPresets())
    {
        presetSelector.addItem(p.name, id++);
    }
    if (presetSelector.getNumItems() > 0)
        presetSelector.setSelectedId(1, juce::dontSendNotification);
}

void LyricVSTAudioProcessorEditor::loadPreset(const VisualPreset& preset)
{
    auto& apvts = processor.getAPVTS();

    auto setParam = [&](const juce::String& id, float val)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(val));
    };

    setParam("glow", preset.glow);
    setParam("bloom", preset.bloom);
    setParam("scanlines", preset.scanlines);
    setParam("warp", preset.warp);
    setParam("noise", preset.noise);
    setParam("chromatic", preset.chromatic);
    setParam("bg_brightness", preset.bgBrightness);
    setParam("text_size", preset.textSize);
    setParam("opacity", preset.opacity);
    setParam("shake", preset.shake);
    setParam("sensitivity", preset.sensitivity);
    setParam("text_hue", preset.textHue);
    setParam("text_saturation", preset.textSaturation);
    setParam("text_brightness", preset.textBrightness);
    setParam("tracking", preset.tracking);
    setParam("crt_static", preset.crtStatic);
    setParam("static_brightness", preset.staticBrightness);
    setParam("camera_zoom", preset.cameraZoom);
    setParam("camera_rotation", preset.cameraRotation);
    setParam("bass_sens", preset.bassSens);
    setParam("mid_sens", preset.midSens);
    setParam("treble_sens", preset.trebleSens);
    setParam("spectrum_influence", preset.spectrumInfluence);
    setParam("bg_rotation", preset.bgRotation);
    setParam("bg_scale", preset.bgScale);
    setParam("bg_blur", preset.bgBlur);
    setParam("shadow_offset_x", preset.shadowOffsetX);
    setParam("shadow_offset_y", preset.shadowOffsetY);
    setParam("shadow_blur", preset.shadowBlur);
    setParam("shadow_brightness", preset.shadowBrightness);
    setParam("film_grain", preset.filmGrain);
    setParam("light_leak", preset.lightLeak);
    setParam("light_leak_hue", preset.lightLeakHue);
    setParam("color_tint", preset.colorTint);
    setParam("line_spacing", preset.lineSpacing);
    setParam("resonance_amount", preset.resonanceAmount);
    setParam("resonance_node_size", preset.resonanceNodeSize);
    setParam("resonance_line_width", preset.resonanceLineWidth);
    setParam("resonance_spring", preset.resonanceSpring);
    setParam("resonance_damping", preset.resonanceDamping);
}
