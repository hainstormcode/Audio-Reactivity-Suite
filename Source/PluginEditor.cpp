#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FrameRenderer.h"
#include "FontBrowser.h"
#include "FontLibrary.h"
#include "Transparency.h"
#include "AboutNotices.h"
#include "LyricTextEditor.h"
#include "AppProject.h"

namespace
{
// The window (DESIGN.md): the app bar, the panels docked edge to edge with
// hair dividers (Script | Stage | Design over the Timeline) and the status bar.
constexpr int appBarHeight = 52;
constexpr int statusBarHeight = 34;
constexpr int panelHeaderHeight = 40;
constexpr int toolRowHeight = 36;
constexpr int stripHeight = 48;     // The snapshot strip, at the top of the stage.
constexpr int stageBarHeight = 40;  // Under the preview: the transport and the view options.
constexpr int divider = 1;

struct EditorRegions
{
    juce::Rectangle<int> appBar, statusBar;
    juce::Rectangle<int> scriptPanel, stage, lookPanel, timelinePanel;
    // Inside the stage: the snapshot strip, the preview and the stage bar.
    juce::Rectangle<int> strip, preview, stageBar;
    bool compact = false; // Script and Design share the left rail.
};

// `showLook`: in a narrow window, the rail shows Design instead of the script.
EditorRegions makeEditorRegions(juce::Rectangle<int> bounds, bool showLook = false)
{
    EditorRegions regions;
    regions.appBar = bounds.removeFromTop(appBarHeight);
    bounds.removeFromTop(divider);
    regions.statusBar = bounds.removeFromBottom(statusBarHeight);
    bounds.removeFromBottom(divider);
    auto body = bounds;
    const bool app = AppMode::isStandalone();
    // Room for the section band and cues (in the app, also the Blend lane and
    // the song's audio track). Audio Playground's timeline is the app's only.
    int timelineHeight = 0;
    if constexpr (Edition::audioLab)
        timelineHeight = app ? juce::jlimit(150, 220, (int)std::lround(body.getHeight() * 0.27)) : 0;
    else
        timelineHeight = app ? juce::jlimit(190, 290, (int)std::lround(body.getHeight() * 0.34))
                             : juce::jlimit(150, 236, (int)std::lround(body.getHeight() * 0.29));
    if (timelineHeight > 0)
    {
        regions.timelinePanel = body.removeFromBottom(timelineHeight);
        body.removeFromBottom(divider);
    }
    if constexpr (Edition::audioLab)
    {
        juce::ignoreUnused(showLook);
        regions.lookPanel = body.removeFromRight(juce::jlimit(290, 360, (int)std::lround(body.getWidth() * 0.27)));
        body.removeFromRight(divider);
    }
    else
    {
        regions.compact = bounds.getWidth() < 1100;
        if (regions.compact)
        {
            const auto rail = body.removeFromLeft(juce::jlimit(264, 300, (int)std::lround(body.getWidth() * 0.34)));
            (showLook ? regions.lookPanel : regions.scriptPanel) = rail;
            body.removeFromLeft(divider);
        }
        else
        {
            regions.scriptPanel = body.removeFromLeft(juce::jlimit(240, 300, (int)std::lround(body.getWidth() * 0.21)));
            body.removeFromLeft(divider);
            regions.lookPanel = body.removeFromRight(juce::jlimit(284, 360, (int)std::lround(body.getWidth() * 0.25)));
            body.removeFromRight(divider);
        }
    }
    regions.stage = body;
    regions.strip = body.removeFromTop(stripHeight);
    body.removeFromTop(divider);
    regions.stageBar = body.removeFromBottom(stageBarHeight);
    body.removeFromBottom(divider);
    regions.preview = body;
    return regions;
}

// A panel's content under its header (and tool row, when it has one).
juce::Rectangle<int> panelContent(juce::Rectangle<int> panel, bool withToolRow)
{
    panel.removeFromTop(panelHeaderHeight + (withToolRow ? toolRowHeight : 0));
    return panel;
}

// A panel's title (and a detail on the right) in its header.
void drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> panel, const juce::String& title,
                    const juce::String& detail = {}, juce::Colour detailColour = LyricTheme::subtle)
{
    auto header = panel.withHeight(panelHeaderHeight).reduced(14, 0);
    const auto titleFont = LyricTheme::Type::panelTitle();
    g.setColour(LyricTheme::text);
    g.setFont(titleFont);
    const int titleWidth = juce::GlyphArrangement::getStringWidthInt(titleFont, title) + 12;
    g.drawText(title, header.removeFromLeft(titleWidth), juce::Justification::centredLeft, true);
    if (detail.isNotEmpty())
    {
        g.setColour(detailColour);
        g.setFont(LyricTheme::Type::caption());
        g.drawText(detail, header, juce::Justification::centredRight, true);
    }
}
}

void AudioMeterStrip::setLevels(float bass, float mid, float treble)
{
    constexpr float attack = 0.32f;
    constexpr float release = 0.13f;
    auto follow = [=](float current, float target)
    {
        const float amount = target > current ? attack : release;
        return current + (juce::jlimit(0.0f, 1.0f, target) - current) * amount;
    };
    bassLevel = follow(bassLevel, bass);
    midLevel = follow(midLevel, mid);
    trebleLevel = follow(trebleLevel, treble);
    // Repaint only when a bar would move by at least half a pixel.
    const float meterPixels = juce::jmax(1.0f, (float)(getWidth() - 24) / 3.0f - 34.0f);
    const float levels[] = { bassLevel, midLevel, trebleLevel };
    for (size_t i = 0; i < 3; ++i)
        if (std::abs(levels[i] - paintedLevels[i]) * meterPixels >= 0.5f)
        {
            repaint();
            return;
        }
}

void AudioMeterStrip::setTransportRunning(bool running)
{
    if (transportRunning != running)
    {
        transportRunning = running;
        repaint();
    }
}

void AudioMeterStrip::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    const float levels[] = { bassLevel, midLevel, trebleLevel };
    paintedLevels = { bassLevel, midLevel, trebleLevel };
    const juce::String labels[] = { "LOW", "MID", "HIGH" };
    const int gap = 12;
    const int segmentWidth = (bounds.getWidth() - gap * 2) / 3;

    for (int i = 0; i < 3; ++i)
    {
        auto segment = bounds.removeFromLeft(segmentWidth);
        if (i < 2)
            bounds.removeFromLeft(gap);

        auto label = segment.removeFromLeft(32);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::overline().withHeight(9.0f));
        g.drawText(labels[i], label, juce::Justification::centredLeft, false);

        // The sound the plug-in hears, in the audio colour.
        auto meter = segment.withSizeKeepingCentre(segment.getWidth(), 4).toFloat();
        g.setColour(LyricTheme::border);
        g.fillRoundedRectangle(meter, 2.0f);
        g.setColour((transportRunning ? LyricTheme::audio : LyricTheme::subtle).withAlpha(0.9f));
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * levels[i]), 2.0f);
    }
}

LyricVSTAudioProcessorEditor::LyricVSTAudioProcessorEditor(LyricVSTAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p),
      timeline(processor.getLyricManager())
{
    setLookAndFeel(&lookAndFeel);
    setResizable(true, true);
    setResizeLimits(760, 620, 3280, 2340);
    const auto& editorState = processor.getAPVTS().state;
    const int savedWidth = (int)editorState.getProperty("editor_width", 1280);
    const int savedHeight = (int)editorState.getProperty("editor_height", 820);
    setSize(juce::jlimit(760, 3280, savedWidth), juce::jlimit(620, 2340, savedHeight));

    // CRT preview - added directly, no viewport wrapper
    // An empty project shows the preview too (the wordmark in the look).
    addAndMakeVisible(lyricPreview);

    // Lyric line editor
    addAndMakeVisible(lyricEditor);
    lyricEditor.setLyricManager(&processor.getLyricManager());
    lastSeenStateVersion = processor.getLyricManager().stateVersion.load();
    lyricEditor.onLyricsChanged = [this]
    {
        // These widgets already reflect the local edit. Any later version is
        // external (including host undo) and must rebuild them unconditionally.
        lastSeenStateVersion = processor.getLyricManager().stateVersion.load();
        timeline.refreshEvents();
        updatePreviewVisibility();
        if (!transportPlaying)
        {
            const auto& events = processor.getLyricManager().getEvents();
            const int selected = lyricEditor.getSelectedRow();
            lastLyricText = events.empty() ? juce::String{}
                : events[juce::jlimit(0, (int)events.size() - 1, selected)].text;
            lyricPreview.setLyricText(lastLyricText.isEmpty() && events.empty()
                                       ? previewPlaceholder() : lastLyricText);
        }
        repaint();
    };
    lyricEditor.onNotice = [this](const juce::String& text) { hoverHelp.showNotice(text); };
    lyricEditor.onSelectionChanged = [this](int index)
    {
        timeline.selectEvent(index);
        timeline.setSelectedEvents(lyricEditor.getSelectedRows());
        const auto& events = processor.getLyricManager().getEvents();
        if (!transportPlaying && index >= 0 && index < (int)events.size())
        {
            lastLyricText = events[index].text;
            lyricPreview.setLyricText(lastLyricText);
        }
    };

    // Timeline
    addAndMakeVisible(timeline);
    timeline.onEventTimingChanged = [this](int idx, double time) {
        processor.getLyricManager().updateTiming(idx, time);
    };
    timeline.onEventSelected = [this](int idx) {
        lyricEditor.selectRow(idx, false);
        timeline.setSelectedEvents(lyricEditor.getSelectedRows());
    };
    // Command or Shift on a cue, and a rectangle dragged over cues: the
    // script's lines selected as the script selects them.
    timeline.onEventClicked = [this](int idx, const juce::ModifierKeys& mods) {
        lyricEditor.clickRow(idx, mods);
        timeline.selectEvent(lyricEditor.getSelectedRow());
        timeline.setSelectedEvents(lyricEditor.getSelectedRows());
    };
    timeline.onEventsSelected = [this](const std::vector<int>& rows) {
        lyricEditor.selectRows(rows);
        timeline.selectEvent(lyricEditor.getSelectedRow());
        timeline.setSelectedEvents(lyricEditor.getSelectedRows());
    };
    timeline.onEventMenu = [this](int idx) { lyricEditor.showLineMenu(idx); };
    timeline.beatGrid = [this] { return processor.getBeatGrid(); };
    timeline.onNotice = [this](const juce::String& text) { hoverHelp.showNotice(text); };
    timeline.onSnapshotPerSection = [this] { makeSnapshotPerSection(); };
    timeline.onTransitionHover = [this](int index)
    {
        transitionPreview = index;
        transitionPreviewStartMs = juce::Time::getMillisecondCounterHiRes();
    };
    timeline.onTransitionClick = [this](int index) { blendBar.showTransitionMenu(index); };

    // Inspector inside viewport for scrollable settings
    settingsViewport.setViewedComponent(&inspector, false);
    settingsViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    settingsViewport.setScrollBarThickness(6);
    addAndMakeVisible(settingsViewport);
    inspector.attachToParameters(processor.getAPVTS());
    inspector.onEdit = [this](const juce::String& id, float value) { processor.setLayerValue(id, value); };
    // The quick macros in the app bar edit like the Design panel's controls.
    if (quickMacros.hasMacros())
    {
        addAndMakeVisible(quickMacros);
        quickMacros.attach(processor.getAPVTS());
        quickMacros.onEdit = [this](const juce::String& id, float value) { processor.setLayerValue(id, value); };
        quickMacros.onMenu = [this](const juce::String& id) { inspector.showMenuFor(id); };
        inspector.onRevealToolbarControl = [this](const juce::String& id) { quickMacros.reveal(id); };
    }
    inspector.onLayoutChanged = [this]
    {
        const int contentWidth = juce::jmax(100, settingsViewport.getMaximumVisibleWidth());
        inspector.setSize(contentWidth, inspector.getContentHeight());
        settingsViewport.setViewPosition(0, inspector.getScrollTarget());
    };
    inspector.onHeightChanged = [this]
    {
        // Same page, different height (hints appeared): keep the scroll.
        const auto position = settingsViewport.getViewPosition();
        const int contentWidth = juce::jmax(100, settingsViewport.getMaximumVisibleWidth());
        inspector.setSize(contentWidth, inspector.getContentHeight());
        settingsViewport.setViewPosition(position);
    };
    // The processor loads the font; the preview gets it with the look.
    inspector.onCustomFontSelected = [this](const juce::File& fontFile)
    {
        processor.setCustomFontPath(fontFile.getFullPathName());
    };
    inspector.onBrowseFonts = [this](int) { openFontBrowser(); };
    inspector.onBrowseSpamFonts = [this] { openFontBrowser(true); };
    inspector.onNotice = [this](const juce::String& text) { hoverHelp.showNotice(text); };
    inspector.onDifferentPerSection = [this] { makeSnapshotPerSection(); };
    inspector.onPickColour = [this](const ColourSpec& spec) { openColourPicker(spec); };
    inspector.onLoadLut = [this] { chooseLut(); };
    inspector.onClearLut = [this]
    {
        processor.setLutPath({});
        hoverHelp.showNotice("Removed the LUT from this project");
    };

    // Export button
    addAndMakeVisible(exportButton);
    exportButton.setButtonText("Export video");
    LyricTheme::setStyle(exportButton, LyricTheme::ButtonStyle::primary, "export");
    exportButton.onClick = [this]
    {
        setTimingArmed(false);
        showExportPanel = true;
        exportPanel.setExportData(processor.getCurrentLook(), processor.getAudioSampleRate());
        exportPanel.setFrameFormat(frameFormat());
        exportPanel.setProcessor(&processor);
        updateExportChecklist();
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
    fullscreenButton.setButtonText("Focus");
    LyricTheme::setStyle(fullscreenButton, LyricTheme::ButtonStyle::quiet, "focus", true);
    fullscreenButton.setTooltip("Focus: the preview alone, as large as the window allows (Exit focus comes back)");
    fullscreenButton.onClick = [this]
    {
        previewFullscreen = !previewFullscreen;
        fullscreenButton.setButtonText(previewFullscreen ? "Exit focus" : "Focus");
        resized();
        repaint();
    };

    // Project (app bar: projects' snapshots, looks, banks, the demo) and
    // Looks (on top of Design: the library of single looks: browse, apply, save).
    for (auto* button : { &projectButton, &looksButton })
        addAndMakeVisible(button);
    LyricTheme::setStyle(projectButton, LyricTheme::ButtonStyle::quiet, "project");
    LyricTheme::setStyle(looksButton, LyricTheme::ButtonStyle::secondary, "looks");
    projectButton.setTooltip(AppMode::pick("Project: import every snapshot of a project at once, save this one as a project file, import looks, share your library as a preset bank, or start the Newcomer Demo.",
                                           "Project: open a recent save, import every snapshot of another project at once, import looks, share your library as a preset bank, or start the Newcomer Demo."));
    projectButton.onClick = [this] { showProjectMenu(); };
    looksButton.setTooltip("Looks: browse the library with a preview of each look, apply one to the snapshot you are editing, or save yours.");
    looksButton.onClick = [this] { openLooksLibrary(false); };

    addAndMakeVisible(controlSearch);
    controlSearch.setTextToShowWhenEmpty("Search controls...", LyricTheme::subtle);
    controlSearch.setColour(juce::TextEditor::backgroundColourId, LyricTheme::canvas);
    controlSearch.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
    controlSearch.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    controlSearch.setColour(juce::TextEditor::textColourId, LyricTheme::text);
    controlSearch.setFont(LyricTheme::ui(13.0f));
    controlSearch.setIndents(12, 0);
    controlSearch.setJustification(juce::Justification::centredLeft);
    controlSearch.setTitle("Search controls");
    controlSearch.setTooltip("Type a control's name (glow, blur, color...) to find it on any Design page");
    controlSearch.onTextChange = [this]
    {
        // Results show on the look stack in the Design column.
        if (controlSearch.getText().isNotEmpty())
        {
            if (showQuickStart) setQuickStartOpen(false);
            if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) { compactDesignPage = true; resized(); }
        }
        inspector.setSearchText(controlSearch.getText().trim());
    };
    controlSearch.onEscapeKey = [this] { grabKeyboardFocus(); }; // Leaves the search as it is.
    controlSearch.onReturnKey = [this] { controlSearch.moveCaretToEnd(); };
    inspector.onSearchCleared = [this] { controlSearch.setText({}, false); };

    quickStartViewport.setViewedComponent(&quickStart, false);
    quickStartViewport.setScrollBarThickness(6);
    quickStartViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addChildComponent(quickStartViewport);
    quickStart.onClose = [this] { setQuickStartOpen(false); };
    quickStart.onPickColour = [this](const ColourSpec& spec) { openColourPicker(spec); };
    quickStart.valueOf = [this](const juce::String& id) { return processor.getLayerValue(id); };
    quickStart.onEdit = [this](const juce::String& id, float value) { processor.setLayerValue(id, value); };
    quickStart.setSteps({
        { "Add your lyrics", "Paste the whole song into Script: each line becomes a cue, and repeated lines are tagged as the chorus.",
          "Add lyrics", [this] { return !processor.getLyricManager().getEvents().empty(); },
          [this] { focusScriptForNewLine(); } },
        { "Tap the timing", AppMode::pick("Play your DAW and press Down Arrow as each line starts.",
                                          "Add the song, press Space to play and press Down Arrow as each line starts."),
          "Arm timing", [this]
          {
              const auto& events = processor.getLyricManager().getEvents();
              if (events.empty()) return false;
              for (const auto& event : events) if (event.startTime < 0.0) return false;
              return true;
          },
          [this] { setTimingArmed(true); resized(); } },
        { "Pick a look", "Browse the Looks library: each look shows a preview; apply one to this snapshot.",
          "Browse looks", [this] { return quickStartLookPicked; }, [this] { openLooksLibrary(false); } },
        { "Make it yours", "The three quickest changes: how big, what color, how lively.",
          {}, [this] { return quickStart.tweaked; }, {} },
        { "A look per section",
          AppMode::pick("Give the chorus and verses their own snapshots; automate Blend in your DAW to move between them.",
                        "Give the chorus and verses their own snapshots; the timeline's Blend lane moves between them."),
          "One look per section", [this]
          {
              // In the app the Blend lane it draws; in a DAW, the snapshots themselves.
              return AppMode::isStandalone() ? !processor.getLyricManager().getBlendLane().empty() : snapshotsPerSectionMade;
          },
          [this] { makeSnapshotPerSection(); } },
        { "Preview and export", AppMode::pick("Play the song through once to check it, then export: the video renders while your DAW bounces.",
                                              "Play the song through once to check it, then export the video."),
          "Export video", [this] { return processor.getExportProgress().state == VideoExporter::State::complete; },
          [this] { if (exportButton.onClick) exportButton.onClick(); } },
    });

    // Status
    addAndMakeVisible(statusLabel);
    addAndMakeVisible(aboutButton);
    LyricTheme::setStyle(aboutButton, LyricTheme::ButtonStyle::quiet);
    aboutButton.setTooltip("Version, third-party notices and the license agreement");
    aboutButton.onClick = [] { AboutNotices::showAbout(); };
    addAndMakeVisible(hoverHelp);
    hoverHelp.setDefaultText("Hover over a control to learn what it does.");
    addAndMakeVisible(blendBar);
    blendBar.onTransitionHover = [this](int index)
    {
        transitionPreview = index;
        transitionPreviewStartMs = juce::Time::getMillisecondCounterHiRes();
    };
    blendBar.onNotice = [this](const juce::String& text) { hoverHelp.showNotice(text); };
    blendBar.onSlotWarning = [this](bool warn)
    {
        hoverHelp.setWarningText(warn ? "6+ snapshots: many snapshots can significantly increase CPU usage and lag, especially with heavy effects and transitions. Use fewer snapshots if playback slows." : "");
    };
    blendBar.onSlotWarning(processor.getBlendBank()->slots.size() >= 6);
    statusLabel.setText("Add lyrics to begin",
                       juce::dontSendNotification);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
    statusLabel.setFont(LyricTheme::Type::caption());
    statusLabel.setBorderSize({ 0, 0, 0, 0 });
    statusLabel.setMinimumHorizontalScale(1.0f);

    // Preview quality slider (top right)
    addAndMakeVisible(previewQualityLabel);
    // Named like a quick macro: over its slider, in the app bar.
    previewQualityLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    previewQualityLabel.setFont(LyricTheme::ui(11.0f, true));
    previewQualityLabel.setBorderSize(juce::BorderSize<int>(0, 2, 0, 2));
    previewQualityLabel.setJustificationType(juce::Justification::centredLeft);
    previewQualityLabel.setText("Preview quality", juce::dontSendNotification);

    addAndMakeVisible(previewQualitySlider);
    previewQualitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    previewQualitySlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    previewQualitySlider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
    previewQualitySlider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
    previewQualitySlider.setTitle("Preview quality");
    previewQualitySlider.setTooltip("Preview quality: lower = lighter on CPU. Export not affected by preview quality.");
    previewQualityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getAPVTS(), "render_scale", previewQualitySlider);
    addAndMakeVisible(autoQualityButton);
    autoQualityButton.setClickingTogglesState(true);
    autoQualityButton.setToggleState((bool)processor.getAPVTS().state.getProperty("auto_quality", false), juce::dontSendNotification);
    LyricTheme::setStyle(autoQualityButton, LyricTheme::ButtonStyle::toggle);
    autoQualityButton.setTooltip("Auto quality: the preview drops to a light draft while you drag a control or scrub, and returns to your quality when you stop.");
    autoQualityButton.onClick = [this]
    {
        processor.getAPVTS().state.setProperty("auto_quality", autoQualityButton.getToggleState(), nullptr);
        processor.projectSettingChanged();
        updatePreviewQuality();
    };
    addAndMakeVisible(safeArea);
    addAndMakeVisible(formatButton);
    LyricTheme::setStyle(formatButton, LyricTheme::ButtonStyle::quiet, "frame");
    formatButton.setTooltip("Frame: the video's shape (16:9, 9:16 vertical, 1:1, 4:5) and platform safe areas. Export sizes follow it.");
    formatButton.onClick = [this] { showFormatMenu(); };
    formatButton.setButtonText(FrameFormats::shortName(frameFormat()));
    addAndMakeVisible(costMeter);
    costMeter.onShowPart = [this](int part)
    {
        const auto on = [this](LookPage page) { return LookAdvice::pageOn(pageInfo(page), [this](const juce::String& id) { return inspector.valueOf(id); }); };
        LookPage page = LookPage::type;
        if (part == RenderCost::medium) page = on(LookPage::watercolor) ? LookPage::watercolor : LookPage::cutPaper;
        else if (part == RenderCost::light) page = LookPage::light;
        else if (part == RenderCost::finish) page = on(LookPage::crt) ? LookPage::crt : on(LookPage::prism) ? LookPage::prism : LookPage::backdrop;
        else
            for (auto candidate : { LookPage::living, LookPage::spectrum, LookPage::audioViz, LookPage::levelMeters,
                                    LookPage::loudness, LookPage::stereometer, LookPage::ransom, LookPage::decode, LookPage::melisma })
                if (on(candidate)) { page = candidate; break; }
        // Audio Playground has no word or paper pages: fall back to the visualizers.
        if (!EditionDetail::pageInEdition(page)) page = on(LookPage::spectrum) ? LookPage::spectrum : LookPage::audioViz;
        if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) { compactDesignPage = true; resized(); }
        inspector.showPage(DesignPanel::pageId(page));
    };

    addAndMakeVisible(audioMeters);
    audioMeters.setTitle("Low, mid and high audio levels");
    audioMeters.setTooltip("Logarithmic band levels: -60 to 0 dBFS. Each band uses the same scale.");

    addAndMakeVisible(clearTimingButton);
    LyricTheme::setStyle(clearTimingButton, LyricTheme::ButtonStyle::quiet);
    clearTimingButton.setTooltip(AppMode::pick("Remove the timing of every line (the lyrics stay). Host undo puts it back.",
                                               "Remove the timing of every line (the lyrics stay). Undo puts it back."));
    clearTimingButton.onClick = [this] { confirmClearTiming(); };

    addAndMakeVisible(timingModeButton);
    timingModeButton.setClickingTogglesState(true);
    LyricTheme::setStyle(timingModeButton, LyricTheme::ButtonStyle::record, "record");
    timingModeButton.setTooltip("Arm the Down Arrow key for recording lyric timing");
    timingModeButton.onClick = [this]
    {
        setTimingArmed(timingModeButton.getToggleState());
        if (timingModeActive)
        {
            grabKeyboardFocus();
            statusLabel.setText(AppMode::pick("Armed: play the DAW, then tap Down Arrow for each line",
                                              "Armed: press Space, then tap Down Arrow for each line"),
                                juce::dontSendNotification);
        }
    };

    auto configureTimelineTool = [this](juce::TextButton& button, const juce::String& tooltip, const char* icon)
    {
        addAndMakeVisible(button);
        LyricTheme::setStyle(button, LyricTheme::ButtonStyle::quiet, icon, true);
        button.setTooltip(tooltip);
    };
    configureTimelineTool(timelineZoomOutButton, "Zoom timeline out", "minus");
    configureTimelineTool(timelineFitButton, Edition::lyrics ? "Fit all timed lyrics in the timeline" : "Fit the timeline", "fit");
    configureTimelineTool(timelineZoomInButton, "Zoom timeline in", "plus");
    timelineZoomOutButton.onClick = [this] { timeline.zoomBy(0.8); };
    timelineFitButton.onClick = [this] { timeline.fitToEvents(); };
    timelineZoomInButton.onClick = [this] { timeline.zoomBy(1.25); };

    // The app's transport: play the song, where it is, and its tempo.
    if (auto* host = processor.getAppHost())
    {
        timeline.setAppHost(host);
        timeline.setShowsCues(Edition::lyrics);
        timelineFitButton.setTooltip("Fit the whole song in the timeline");
        addAndMakeVisible(transportPlayButton);
        LyricTheme::setStyle(transportPlayButton, LyricTheme::ButtonStyle::secondary, "play");
        transportPlayButton.getProperties().set("accentIcon", true);
        transportPlayButton.setTooltip("Play or pause the song (Space). Left and Right arrows step one frame (Shift: ten). Click the ruler or the audio track to move the playhead.");
        transportPlayButton.onClick = [this]
        {
            if (auto* app = processor.getAppHost())
            {
                if (!app->hasAudio()) app->chooseAudioFile();
                else app->setPlaying(!app->isPlaying());
            }
            updateTransportDisplay();
        };
        addAndMakeVisible(transportTimeLabel);
        transportTimeLabel.setColour(juce::Label::textColourId, LyricTheme::text);
        transportTimeLabel.setFont(LyricTheme::Type::button());
        transportTimeLabel.setTitle("Playhead time");
        addAndMakeVisible(tempoLabel);
        tempoLabel.setText("BPM", juce::dontSendNotification);
        tempoLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
        tempoLabel.setFont(LyricTheme::Type::overline());
        tempoLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(tempoEditor);
        tempoEditor.setTitle("Tempo in beats per minute");
        tempoEditor.setTooltip(Edition::lyrics ? "The song's tempo: found when a song is added. The timeline shows its beats, Command-U (Ctrl-U) quantizes "
                                                 "the selected lines to them, and beat effects follow it. Empty: beat effects assume 120 BPM."
                                               : "The song's tempo, for beat effects. Empty: beat effects assume 120 BPM.");
        tempoEditor.setInputRestrictions(6, "0123456789.");
        tempoEditor.setTextToShowWhenEmpty("none", LyricTheme::subtle);
        tempoEditor.setJustification(juce::Justification::centred);
        tempoEditor.setFont(LyricTheme::ui(12.0f));
        tempoEditor.setColour(juce::TextEditor::textColourId, LyricTheme::text);
        tempoEditor.setColour(juce::TextEditor::backgroundColourId, LyricTheme::canvas);
        tempoEditor.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
        tempoEditor.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
        tempoEditor.setText(host->getTempo() > 0.0 ? juce::String(host->getTempo(), 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String(), false);
        tempoEditor.onReturnKey = [this] { applyTempo(); grabKeyboardFocus(); };
        tempoEditor.onFocusLost = [this] { applyTempo(); };
        monitorVolume = std::make_unique<MonitorVolume>(*host);
        addAndMakeVisible(*monitorVolume);
        updateTransportDisplay();
    }

    for (auto* tab : { &scriptTabButton, &designTabButton })
    {
        addAndMakeVisible(tab);
        LyricTheme::setStyle(*tab, LyricTheme::ButtonStyle::tab);
    }
    scriptTabButton.onClick = [this] { compactDesignPage = false; resized(); repaint(); };
    designTabButton.onClick = [this] { compactDesignPage = true; resized(); repaint(); };

    // The script's tool row holds Start timing, with the timing state under it.
    lyricEditor.setToolRow(&timingModeButton, &statusLabel);

    wireParameters();
    resized();
    timeline.fitToEvents();
    timeline.selectEvent(lyricEditor.getSelectedRow());
    startTimerHz(editorTimerHz);
    lyricPreview.onFrame = [this] { feedPreview(); };
    setWantsKeyboardFocus(true);
    addMouseListener(this, true);
    // Once the window is up (a host may show it a moment after creating it).
    juce::Timer::callAfterDelay(600, [safe = juce::Component::SafePointer<LyricVSTAudioProcessorEditor>(this)]
    {
        if (safe != nullptr && safe->isShowing()) safe->runFirstLaunchDemoIfDue();
    });
}

namespace { int firstLaunchDemoAllowed = -1; }

void LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(int allowed)
{
    firstLaunchDemoAllowed = allowed;
}

juce::File LyricVSTAudioProcessorEditor::firstLaunchMarker()
{
    return PresetManager::getLibraryDirectory().getChildFile(".newcomer-demo-shown");
}

bool LyricVSTAudioProcessorEditor::runFirstLaunchDemoIfDue()
{
    if constexpr (!Edition::lyrics) return false; // Audio Playground has no demo.
    const bool allowed = firstLaunchDemoAllowed >= 0 ? firstLaunchDemoAllowed > 0
                                                     : processor.wrapperType != juce::AudioProcessor::wrapperType_Undefined;
    // A restored project can contain a complete look bank with no lyrics.
    if (!allowed || !processor.isPristineForDemo() || lyricEditor.hasKeyboardFocus(true) || processor.isExporting()
        || showExportPanel || presetOverlay != nullptr || tour != nullptr || colourPicker != nullptr)
        return false;
    const auto marker = firstLaunchMarker();
    if (marker.exists()) return false;
    // Recorded first: if the library cannot be written, the demo does not
    // start (it would otherwise start every time).
    if (!marker.getParentDirectory().createDirectory() || !marker.replaceWithText("The Newcomer Demo has been shown.\n"))
        return false;
    startNewcomerDemo();
    return true;
}

LyricVSTAudioProcessorEditor::~LyricVSTAudioProcessorEditor()
{
    lyricEditor.commitPendingText();
    removeMouseListener(this);
    auto& apvts = processor.getAPVTS();
    apvts.state.setProperty("editor_width", getWidth(), nullptr);
    apvts.state.setProperty("editor_height", getHeight(), nullptr);
    apvts.removeParameterListener("render_scale", this);

    inspector.detachFromParameters();
    quickMacros.detach();
    setLookAndFeel(nullptr);
}

void LyricVSTAudioProcessorEditor::openLooksLibrary(bool saveMode)
{
    setTimingArmed(false);

    // The Looks library: every look, factory and yours, with a still preview.
    // In save mode it names the look being edited (an existing name updates it).
    class LooksLibraryDialog : public juce::Component, public juce::ListBoxModel
    {
    public:
        LooksLibraryDialog(LyricVSTAudioProcessorEditor* ed, bool isSaveMode)
            : saveMode(isSaveMode), editor(ed)
        {
            setTitle(saveMode ? "Save your look" : "Looks library");
            buildFlatList();

            if (saveMode)
            {
                addAndMakeVisible(nameEditor);
                nameEditor.setText("My look");
                nameEditor.setFont(LyricTheme::ui(14.0f));
                nameEditor.setIndents(12, 10);
                nameEditor.selectAll();
                nameEditor.onReturnKey = [this] { dismiss(true); };
                nameEditor.onEscapeKey = [this] { dismiss(false); };
                nameEditor.onTextChange = [this] { okBtn.setEnabled(nameEditor.getText().trim().isNotEmpty()); };
                nameEditor.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
                nameEditor.setColour(juce::TextEditor::textColourId, LyricTheme::text);
                nameEditor.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
                nameEditor.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
                setUpButton(okBtn, "Save look", true);
                okBtn.onClick = [this] { dismiss(true); };
                setUpButton(cancelBtn, "Cancel", false);
                cancelBtn.onClick = [this] { dismiss(false); };
            }
            else
            {
                setUpButton(closeBtn, "Close", false);
                closeBtn.setTooltip("Close the Looks library - Escape");
                closeBtn.onClick = [this] { dismiss(false); };

                addAndMakeVisible(presetNameLabel);
                presetNameLabel.setColour(juce::Label::textColourId, LyricTheme::text);
                presetNameLabel.setFont(LyricTheme::ui(22.0f, true));
                presetNameLabel.setBorderSize(juce::BorderSize<int>(0));
                addAndMakeVisible(presetSourceLabel);
                presetSourceLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
                presetSourceLabel.setFont(LyricTheme::Type::overline());
                presetSourceLabel.setBorderSize(juce::BorderSize<int>(0));
                addAndMakeVisible(createdLabel);
                createdLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
                createdLabel.setFont(LyricTheme::ui(11.5f));
                createdLabel.setBorderSize(juce::BorderSize<int>(0));

                setUpButton(saveBtn, "Save current look...", false);
                saveBtn.setTooltip("Save the look you are editing into your library");
                saveBtn.onClick = [this]
                {
                    auto* owner = editor.getComponent();
                    close();
                    if (owner != nullptr)
                    {
                        juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(owner);
                        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->openLooksLibrary(true); });
                    }
                };
                // The look's file, to copy or share (a factory look is
                // written out first: LookLibrary::fileToShow).
                setUpButton(openInFinderBtn, showLookLabel(), false);
                openInFinderBtn.setTooltip("Shows this look's file, to copy or share. Add look files with Project > Import look file.");
                openInFinderBtn.onClick = [this]
                {
                    const auto file = LookLibrary::fileToShow(editor->presetManager.getPresetByName(selectedName()), editor->presetManager);
                    if (file.existsAsFile()) file.revealToUser();
                };
                setUpButton(deleteBtn, "Delete", false);
                deleteBtn.onClick = [this] { confirmDelete(); };
                setUpButton(loadPresetBtn, "Apply look", true);
                loadPresetBtn.onClick = [this] { loadSelectedPreset(); };

                addAndMakeVisible(placeholderLabel);
                placeholderLabel.setText("Select a look", juce::dontSendNotification);
                placeholderLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
                placeholderLabel.setJustificationType(juce::Justification::centred);
                showDetails(false);
            }

            addAndMakeVisible(listBox);
            listBox.setTitle("Looks");
            listBox.setModel(this);
            listBox.setRowHeight(38);
            listBox.setOutlineThickness(0);
            listBox.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            listBox.setColour(juce::ListBox::textColourId, LyricTheme::text);
            listBox.setMultipleSelectionEnabled(false);
            listBox.getViewport()->setScrollBarThickness(5);

            if (saveMode)
                renderPreview(nullptr);
            else
            {
                // Start on the look the edited snapshot is named after.
                const auto bank = editor->processor.getBlendBank();
                const auto currentName = bank->slots[(size_t)bank->activeSlot].name;
                int initialRow = -1;
                for (int row = 0; row < flatItems.size(); ++row)
                {
                    if (flatItems.getReference(row).isHeader) continue;
                    if (initialRow < 0) initialRow = row;
                    if (flatItems.getReference(row).text == currentName) { initialRow = row; break; }
                }
                listBox.selectRow(initialRow);
            }
        }

        void parentSizeChanged() override
        {
            if (auto* parent = getParentComponent())
                setBounds(parent->getLocalBounds());
        }

        void focusInitialControl()
        {
            if (saveMode) nameEditor.grabKeyboardFocus();
            else listBox.grabKeyboardFocus();
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) { dismiss(false); return true; }
            return juce::Component::keyPressed(key);
        }

        int getNumRows() override { return flatItems.size(); }

        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool rowIsSelected) override
        {
            if (row < 0 || row >= flatItems.size()) return;
            const auto& item = flatItems.getReference(row);
            auto rowBounds = juce::Rectangle<int>(width, height).reduced(4, 3);
            if (rowIsSelected && !item.isHeader)
            {
                g.setColour(LyricTheme::accent.withAlpha(0.13f));
                g.fillRoundedRectangle(rowBounds.toFloat(), 6.0f);
                g.setColour(LyricTheme::accent);
                g.fillRoundedRectangle((float)rowBounds.getX() + 1.0f, (float)rowBounds.getY() + 9.0f, 2.5f,
                                       (float)rowBounds.getHeight() - 18.0f, 1.25f);
            }
            g.setColour(item.isHeader ? LyricTheme::subtle : rowIsSelected ? LyricTheme::text : LyricTheme::muted);
            g.setFont(item.isHeader ? juce::Font(LyricTheme::ui(10.0f, true))
                                    : juce::Font(LyricTheme::ui(12.5f)));
            g.drawText(item.isHeader ? item.text.toUpperCase() : item.text,
                       16, item.isHeader ? 5 : 0, width - 36, height - (item.isHeader ? 5 : 0),
                       juce::Justification::centredLeft, true);
        }

        void selectedRowsChanged(int) override
        {
            const auto name = selectedName();
            if (saveMode)
            {
                if (name.isNotEmpty()) nameEditor.setText(name, juce::dontSendNotification);
                return;
            }
            if (name.isEmpty())
            {
                showDetails(false);
                previewImage = {};
                repaint();
                return;
            }
            const auto preset = editor->presetManager.getPresetByName(name);
            presetNameLabel.setText(name, juce::dontSendNotification);
            presetSourceLabel.setText(preset.isFactory ? "HAINSTORM COLLECTION" : "YOUR COLLECTION", juce::dontSendNotification);
            showDetails(true);
            const auto file = editor->presetManager.getPresetFile(name);
            const bool yours = !preset.isFactory && file.existsAsFile();
            createdLabel.setText(yours ? "Saved " + file.getLastModificationTime().formatted("%b %d, %Y")
                                       : "Included with " + juce::String(Edition::productName), juce::dontSendNotification);
            deleteBtn.setVisible(yours);
            renderPreview(&preset);
            repaint();
        }

        void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
        {
            if (!saveMode && row >= 0 && row < flatItems.size() && !flatItems.getReference(row).isHeader)
                loadSelectedPreset();
        }

        void returnKeyPressed(int) override
        {
            if (saveMode) dismiss(true);
            else loadSelectedPreset();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(LyricTheme::canvas.withAlpha(0.84f));
            const auto panel = getPanelBounds();
            g.setColour(LyricTheme::panel);
            g.fillRoundedRectangle(panel.toFloat(), 12.0f);
            g.setColour(LyricTheme::border);
            g.drawRoundedRectangle(panel.toFloat().reduced(0.5f), 12.0f, 1.0f);

            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::ui(23.0f, true));
            g.drawText(saveMode ? "Save your look" : "Looks", panel.getX() + 26, panel.getY() + 20,
                       panel.getWidth() - 130, 31, juce::Justification::centredLeft);
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::ui(12.5f));
            g.drawText(saveMode ? "Keep this design for your next video." : "Find a starting point. Make it yours.",
                       panel.getX() + 26, panel.getY() + 54, panel.getWidth() - 52, 20, juce::Justification::centredLeft);
            g.setColour(LyricTheme::borderSoft);
            g.drawHorizontalLine(panel.getY() + 88, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
            g.drawHorizontalLine(panel.getBottom() - 66, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
            g.drawVerticalLine(listBox.getRight() + 13, (float)panel.getY() + 106.0f, (float)panel.getBottom() - 83.0f);

            const auto detail = getDetailBounds();
            if (saveMode)
            {
                g.setColour(LyricTheme::muted);
                g.setFont(LyricTheme::ui(10.0f, true));
                g.drawText("LOOK NAME", detail.withHeight(16), juce::Justification::centredLeft);
                g.setFont(LyricTheme::ui(11.5f));
                g.drawFittedText("Choose an existing name to update a saved look.",
                                 detail.withY(detail.getY() + 75).withHeight(34), juce::Justification::topLeft, 2);
            }

            if (previewImage.isValid())
            {
                g.setColour(LyricTheme::canvas);
                g.fillRoundedRectangle(previewBounds.toFloat(), 7.0f);
                {
                    juce::Graphics::ScopedSaveState state(g);
                    juce::Path clip;
                    clip.addRoundedRectangle(previewBounds.toFloat(), 7.0f);
                    g.reduceClipRegion(clip);
                    g.drawImageWithin(previewImage, previewBounds.getX(), previewBounds.getY(), previewBounds.getWidth(),
                                      previewBounds.getHeight(), juce::RectanglePlacement::centred);
                }
                g.setColour(LyricTheme::borderSoft);
                g.drawRoundedRectangle(previewBounds.toFloat().reduced(0.5f), 7.0f, 1.0f);
                g.setColour(LyricTheme::subtle);
                g.setFont(LyricTheme::ui(9.5f, true));
                g.drawText(saveMode ? "CURRENT LOOK  /  STILL PREVIEW" : "STILL PREVIEW",
                           previewBounds.withY(previewBounds.getBottom() + 10).withHeight(16), juce::Justification::centredLeft);
            }

            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::ui(11.0f));
            if (saveMode)
                g.drawText("Stored in your Looks library", panel.getX() + 26, panel.getBottom() - 47, listBox.getWidth(), 24,
                           juce::Justification::centredLeft);
        }

        void resized() override
        {
            const auto panel = getPanelBounds();
            const auto detail = getDetailBounds();
            listBox.setBounds(panel.getX() + 18, panel.getY() + 98, getListWidth(), panel.getHeight() - 176);
            // A 16:9 still, as large as the detail column allows.
            const int previewHeight = juce::jmin(juce::jmax(90, detail.getHeight() - (saveMode ? 150 : 150)),
                                                 (int)(detail.getWidth() * 9.0 / 16.0));
            previewBounds = { detail.getX(), detail.getY() + (saveMode ? 121 : 92), previewHeight * 16 / 9, previewHeight };
            const int actionY = panel.getBottom() - 50;
            if (saveMode)
            {
                nameEditor.setBounds(detail.getX(), detail.getY() + 24, detail.getWidth(), 42);
                okBtn.setBounds(panel.getRight() - 154, actionY, 128, 34);
                cancelBtn.setBounds(panel.getRight() - 248, actionY, 84, 34);
            }
            else
            {
                closeBtn.setBounds(panel.getRight() - 98, panel.getY() + 24, 72, 32);
                presetSourceLabel.setBounds(detail.withHeight(16));
                presetNameLabel.setBounds(detail.getX(), detail.getY() + 25, detail.getWidth(), 54);
                createdLabel.setBounds(detail.getX(), previewBounds.getBottom() + 34, detail.getWidth(), 22);
                saveBtn.setBounds(panel.getX() + 26, actionY, 150, 34);
                loadPresetBtn.setBounds(panel.getRight() - 154, actionY, 128, 34);
                const int showWidth = juce::GlyphArrangement::getStringWidthInt(LyricTheme::ui(14.0f), showLookLabel()) + 34;
                openInFinderBtn.setBounds(panel.getRight() - 164 - showWidth, actionY, showWidth, 34);
                deleteBtn.setBounds(openInFinderBtn.getX() - 84, actionY, 74, 34);
                placeholderLabel.setBounds(detail);
            }
        }

        void mouseUp(const juce::MouseEvent& e) override
        {
            if (!getPanelBounds().toFloat().contains(e.getPosition().toFloat()))
                dismiss(false);
        }

        void dismiss(bool confirmed)
        {
            if (closing || editor == nullptr) return;
            if (confirmed && saveMode)
            {
                if (confirmationPending) return;
                // The name is the look's file name too: as it will be saved.
                const auto name = PresetManager::legalName(nameEditor.getText());
                if (name.isEmpty()) { nameEditor.grabKeyboardFocus(); return; }
                // Look files share one folder on a case-insensitive disk:
                // "my look" would replace "My Look" too.
                bool exists = false;
                for (const auto& p : editor->presetManager.getPresets())
                    if (!p.isFactory && p.name.equalsIgnoreCase(name)) { exists = true; break; } // (Factory looks are never replaced.)
                if (exists)
                {
                    confirmationPending = true;
                    juce::Component::SafePointer<LooksLibraryDialog> safeThis(this);
                    juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon, "Overwrite look?",
                        "A look named \"" + name + "\" already exists.\nDo you want to overwrite it?", this,
                        juce::ModalCallbackFunction::create([safeThis, name](int result)
                        {
                            if (safeThis == nullptr || safeThis->closing || safeThis->editor == nullptr) return;
                            safeThis->confirmationPending = false;
                            if (result == 1) { safeThis->performSave(name); safeThis->close(); }
                        }));
                    return;
                }
                performSave(name);
            }
            close();
        }

    private:
        struct FlatItem { juce::String text; bool isHeader = false; };
        juce::Array<FlatItem> flatItems;
        bool saveMode;
        bool closing = false, confirmationPending = false;
        juce::Image previewImage;
        juce::Rectangle<int> previewBounds;
        LyricTextEditor nameEditor;
        juce::TextButton okBtn, cancelBtn, closeBtn, saveBtn, openInFinderBtn, deleteBtn, loadPresetBtn;
        juce::Label presetNameLabel, presetSourceLabel, createdLabel, placeholderLabel;
        juce::ListBox listBox;
        juce::Component::SafePointer<LyricVSTAudioProcessorEditor> editor;

        static juce::String showLookLabel()
        {
           #if JUCE_WINDOWS
            return "Show Look in File Explorer";
           #else
            return "Show Look in Finder";
           #endif
        }

        void setUpButton(juce::TextButton& button, const juce::String& text, bool primary)
        {
            addAndMakeVisible(button);
            button.setButtonText(text);
            button.setColour(juce::TextButton::buttonColourId, primary ? LyricTheme::accent : LyricTheme::raised);
            button.setColour(juce::TextButton::textColourOffId, primary ? LyricTheme::canvas : LyricTheme::text);
        }

        void showDetails(bool shown)
        {
            for (auto* component : std::initializer_list<juce::Component*> { &presetNameLabel, &presetSourceLabel, &createdLabel,
                                                                             &openInFinderBtn, &deleteBtn, &loadPresetBtn })
                component->setVisible(shown);
            placeholderLabel.setVisible(!shown);
        }

        juce::String selectedName() const
        {
            const int row = listBox.getSelectedRow();
            if (row < 0 || row >= flatItems.size() || flatItems.getReference(row).isHeader) return {};
            return flatItems.getReference(row).text;
        }

        juce::Rectangle<int> getPanelBounds() const
        {
            // Covers most of the editor.
            const auto available = getLocalBounds().reduced(24, 32);
            return available.withSizeKeepingCentre(juce::jmin(1000, available.getWidth()), juce::jmin(660, available.getHeight()));
        }
        int getListWidth() const { return juce::jlimit(190, 300, (int)(getPanelBounds().getWidth() * 0.32)); }
        juce::Rectangle<int> getDetailBounds() const
        {
            const auto panel = getPanelBounds();
            const int left = panel.getX() + 18 + getListWidth() + 36;
            return { left, panel.getY() + 107, panel.getRight() - 26 - left, panel.getHeight() - 190 };
        }

        void buildFlatList()
        {
            juce::StringArray factoryNames, userNames;
            for (const auto& p : editor->presetManager.getPresets())
                (p.isFactory ? factoryNames : userNames).add(p.name);
            flatItems.clear();
            if (factoryNames.size() > 0)
            {
                flatItems.add({ "Hainstorm  /  " + juce::String(factoryNames.size()), true });
                for (const auto& n : factoryNames) flatItems.add({ n, false });
            }
            if (userNames.size() > 0)
            {
                flatItems.add({ "Your looks  /  " + juce::String(userNames.size()), true });
                for (const auto& n : userNames) flatItems.add({ n, false });
            }
        }

        void renderPreview(const VisualPreset* preset)
        {
            if (editor == nullptr) return;
            // A still is rendered only when the selection changes, with the
            // project's own lyric (none in Audio Playground) and a fixed moment of
            // music for the visualizers. Nothing in the project changes.
            auto p = editor->processor.getRawLook();
            if (preset != nullptr) PresetBlend::applyPreset(p, *preset);
            juce::String lyric;
            if constexpr (Edition::lyrics)
            {
                lyric = editor->lastLyricText;
                if (lyric.isEmpty() && !editor->processor.getLyricManager().getEvents().empty())
                    lyric = editor->processor.getLyricManager().getEvents().front().text;
                if (lyric.isEmpty()) lyric = "Words in motion";
            }
            previewImage = juce::Image(juce::Image::RGB, 640, 360, true, juce::SoftwareImageType());
            juce::Graphics previewGraphics(previewImage);
            // A transparent look is shown over the checkerboard, as in the preview.
            if (PresetBlend::usesTransparency(p))
                Transparency::drawCheckerboard(previewGraphics, previewImage.getBounds().toFloat());
            LyricRenderContext context;
            context.audio = AudioVisual::demoFrame();
            FrameRenderer::render(previewGraphics, 640, 360, 2.0, lyric, p, 0.45f, 0.3f, 0.2f, 1.0f, 1, false, context);
        }

        void loadSelectedPreset()
        {
            if (closing || editor == nullptr) return;
            const auto name = selectedName();
            if (name.isEmpty()) return;
            editor->loadPreset(editor->presetManager.getPresetByName(name));
            editor->quickStartLookPicked = true;
            editor->hoverHelp.showNotice("Applied " + name + " to this snapshot");
            close();
        }

        void confirmDelete()
        {
            const auto name = selectedName();
            if (name.isEmpty() || editor == nullptr) return;
            juce::Component::SafePointer<LooksLibraryDialog> safeThis(this);
            juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon, "Delete look?",
                "Delete \"" + name + "\" from your library?", this,
                juce::ModalCallbackFunction::create([safeThis, name](int result)
                {
                    if (safeThis == nullptr || result != 1 || safeThis->editor == nullptr) return;
                    safeThis->editor->presetManager.deletePreset(name);
                    safeThis->buildFlatList();
                    safeThis->listBox.updateContent();
                    safeThis->listBox.deselectAllRows();
                    safeThis->showDetails(false);
                    safeThis->previewImage = {};
                    safeThis->repaint();
                }));
        }

        void performSave(const juce::String& wanted)
        {
            if (editor == nullptr) return;
            const auto look = editor->processor.getRawLook();
            // (A factory look's name gives "name (2)": those cannot be changed.)
            const auto name = editor->presetManager.savePreset(PresetBlend::toPreset(look, wanted));
            if (name.isEmpty())
            {
                editor->hoverHelp.showNotice("Could not save that look: is your Looks library folder writable?");
                return;
            }
            // The snapshot that was saved takes the look's name, as when a look is applied.
            auto bank = *editor->processor.getBlendBank();
            if (bank.activeSlot >= 0 && bank.activeSlot < (int)bank.slots.size())
            {
                auto& slot = bank.slots[(size_t)bank.activeSlot];
                slot.name = name;
                slot.look = look;
                slot.look.customFont.reset();
                editor->processor.setBlendBank(std::move(bank));
            }
            editor->hoverHelp.showNotice(name == wanted ? "Saved look \"" + name + "\" to your Looks library"
                                                        : "Factory looks cannot be changed: saved as \"" + name + "\" in your Looks library");
        }

        void close()
        {
            if (closing) return;
            closing = true;
            setVisible(false);
            const auto safeEditor = editor;
            juce::Component::SafePointer<LooksLibraryDialog> safeThis(this);
            // Destruction runs after the callback that requested dismissal has returned.
            juce::MessageManager::callAsync([safeEditor, safeThis]
            {
                if (safeEditor == nullptr || safeThis == nullptr
                    || safeEditor->presetOverlay.get() != safeThis.getComponent())
                    return;
                safeEditor->presetOverlay.reset();
                safeEditor->resized();
                safeEditor->repaint();
                safeEditor->grabKeyboardFocus();
            });
        }
    };

    auto dialogOwner = std::make_unique<LooksLibraryDialog>(this, saveMode);
    auto* dialog = dialogOwner.get();
    presetOverlay = std::move(dialogOwner);
    dialog->setBounds(getLocalBounds());
    dialog->setWantsKeyboardFocus(true);
    updatePreviewVisibility();
    addAndMakeVisible(dialog);
    dialog->toFront(true);
    dialog->focusInitialControl();
}

void LyricVSTAudioProcessorEditor::openFontBrowser(bool spamList)
{
    setTimingArmed(false);
    // The font for the look being edited: its still shows the project's own
    // lyric in that look, or in Tuff if the look hides the words.
    FontBrowser::Setup setup;
    setup.look = processor.getRawLook();
    setup.current = (int)std::lround(inspector.valueOf("font_choice"));
    setup.fallback = setup.look;
    PresetBlend::applyPreset(setup.fallback, presetManager.getPresetByName("Tuff"));
    if (const auto custom = processor.getCustomFont(); custom != nullptr && custom->typeface != nullptr)
        setup.customFontName = custom->file.getFileNameWithoutExtension();
    setup.spamList = spamList;
    setup.subtitle = spamList ? "The typefaces Font spam cycles through, for the snapshot you are editing."
                              : "The typeface of the lyric, for the snapshot you are editing.";
    juce::String lyric = lastLyricText;
    if (lyric.isEmpty() && !processor.getLyricManager().getEvents().empty())
        lyric = processor.getLyricManager().getEvents().front().text;
    if (lyric.isEmpty()) lyric = "Words in motion";
    setup.renderStill = [lyric](const LookParams& look, bool withWords)
    {
        juce::Image image(juce::Image::RGB, 640, 360, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        if (PresetBlend::usesTransparency(look)) Transparency::drawCheckerboard(g, image.getBounds().toFloat());
        LyricRenderContext context;
        context.audio = AudioVisual::demoFrame();
        FrameRenderer::render(g, 640, 360, 2.0, withWords ? lyric : juce::String(), look, 0.45f, 0.3f, 0.2f, 1.0f, 2, false, context);
        return image;
    };
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    setup.onChoose = [safe](int choice)
    {
        if (safe == nullptr) return;
        safe->inspector.chooseFont(choice);
        safe->hoverHelp.showNotice("Typeface: " + FontLibrary::menuName(choice));
    };
    setup.onChooseFile = [safe](const juce::File& file)
    {
        if (safe == nullptr) return;
        safe->inspector.chooseFontFile(file);
        safe->hoverHelp.showNotice("Typeface: " + file.getFileNameWithoutExtension());
    };
    // Font spam's list (the checkboxes), in the look being edited.
    setup.spamLeftOut = FontLibrary::spamMask(inspector.valueOf("fsp_skip_a"), inspector.valueOf("fsp_skip_b"), inspector.valueOf("fsp_skip_c"));
    setup.onSpamFontsChanged = [safe](std::uint64_t leftOut)
    {
        if (safe == nullptr) return;
        int part = 0;
        for (const auto* id : { "fsp_skip_a", "fsp_skip_b", "fsp_skip_c" })
            if (const float value = FontLibrary::spamMaskPart(leftOut, part++); value != safe->inspector.valueOf(id))
                safe->inspector.setControl(id, value);
        const auto count = FontLibrary::spamFonts(leftOut, safe->processor.getCustomFont() != nullptr).size();
        safe->hoverHelp.showNotice("Font spam: " + juce::String((int)count) + (count == 1 ? " font" : " fonts")
                                   + (count == 0 ? " (it keeps the Typeface)" : ""));
        safe->inspector.showSpamFontCount();
    };
    auto owner = std::make_unique<FontBrowser>(std::move(setup));
    auto* browser = owner.get();
    browser->onClose = [safe, browser]
    {
        juce::MessageManager::callAsync([safe, browser]
        {
            if (safe == nullptr || safe->presetOverlay.get() != browser) return;
            safe->presetOverlay.reset();
            safe->resized();
            safe->repaint();
            safe->grabKeyboardFocus();
        });
    };
    presetOverlay = std::move(owner);
    browser->setBounds(getLocalBounds());
    updatePreviewVisibility();
    addAndMakeVisible(browser);
    browser->toFront(true);
    browser->focusInitialControl();
}

void LyricVSTAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (showExportPanel)
    {
        g.fillAll(LyricTheme::canvas);
        return;
    }
    if (previewFullscreen)
    {
        g.fillAll(LyricTheme::stage);
        return;
    }
    // The hair dividers are the gaps left between the panels.
    g.fillAll(LyricTheme::borderSoft);
    const auto regions = makeEditorRegions(getLocalBounds(), compactDesignPage);
    g.setColour(LyricTheme::panel);
    for (const auto& panel : { regions.appBar, regions.scriptPanel, regions.lookPanel, regions.timelinePanel,
                               regions.strip, regions.stageBar })
        if (!panel.isEmpty()) g.fillRect(panel);
    g.setColour(LyricTheme::stage);
    g.fillRect(regions.preview);
    g.setColour(LyricTheme::canvas);
    g.fillRect(regions.statusBar);

    // The mark and the product's short name. The bars carry the icon's
    // colours from top to bottom (orchid to blue, or magenta to plum).
    {
        const auto bar = regions.appBar;
        const float centreY = (float)bar.getCentreY();
        juce::ColourGradient iconColours(LyricTheme::accentTop, 0.0f, centreY - 13.0f,
                                         LyricTheme::accentBottom, 0.0f, centreY + 13.0f, false);
        iconColours.addColour(0.45, LyricTheme::accent);
        g.setGradientFill(iconColours);
        const float heights[] = { 9.0f, 19.0f, 26.0f, 14.0f };
        for (int i = 0; i < 4; ++i)
            g.fillRoundedRectangle(18.0f + (float)i * 5.0f, centreY - heights[i] * 0.5f, 2.6f, heights[i], 1.3f);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::brand());
        g.drawText(Edition::title, 46, bar.getY() + 9, 120, 19, juce::Justification::centredLeft, false);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::overline());
        g.drawText("HAINSTORM", 46, bar.getY() + 28, 120, 13, juce::Justification::centredLeft, false);
    }
    // A hair line between the macros (they change the video) and Preview
    // quality (it changes only the preview).
    if (quickMacros.hasMacros() && quickMacros.isVisible() && previewQualityLabel.isVisible())
    {
        const int x = (quickMacros.getRight() + previewQualityLabel.getX()) / 2;
        g.setColour(LyricTheme::border);
        g.fillRect(x, regions.appBar.getY() + 14, 1, regions.appBar.getHeight() - 28);
    }

    const auto& events = processor.getLyricManager().getEvents();
    int timedCount = 0;
    for (const auto& event : events)
        if (event.startTime >= 0.0)
            ++timedCount;
    if (!regions.scriptPanel.isEmpty() && !regions.compact)
    {
        const bool allTimed = !events.empty() && timedCount == (int)events.size();
        drawPanelTitle(g, regions.scriptPanel, "Script",
                       events.empty() ? juce::String("No lines yet")
                                      : juce::String(timedCount) + " / " + juce::String((int)events.size()) + " timed",
                       allTimed ? LyricTheme::success : LyricTheme::subtle);
    }
    if (!regions.lookPanel.isEmpty() && !regions.compact)
    {
        // The snapshot every Design edit goes to: its colour, number and name.
        const auto bank = processor.getBlendBank();
        const int entered = juce::jlimit(0, juce::jmax(0, (int)bank->slots.size() - 1), bank->activeSlot);
        drawPanelTitle(g, regions.lookPanel, showQuickStart ? "Quick start" : "Design");
        if (!showQuickStart && !bank->slots.empty())
        {
            auto header = regions.lookPanel.withHeight(panelHeaderHeight).reduced(14, 0);
            const auto name = "Editing " + juce::String(entered + 1) + "  " + bank->slots[(size_t)entered].name;
            g.setFont(LyricTheme::Type::caption());
            const int width = juce::jmin(header.getWidth() - 70, juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), name) + 4);
            auto label = header.removeFromRight(juce::jmax(0, width));
            g.setColour(LyricTheme::muted);
            g.drawText(name, label, juce::Justification::centredRight, true);
            g.setColour(LyricTheme::snapshotColour(entered));
            g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ (float)label.getX() - 8.0f, (float)label.getCentreY() }));
        }
    }
    if (!regions.timelinePanel.isEmpty())
        drawPanelTitle(g, regions.timelinePanel, "Timeline");

    // The stage bar, in a DAW: what the DAW is doing (the app has its transport there).
    auto stageBar = regions.stageBar.reduced(14, 0);
    if (processor.getAppHost() == nullptr && !stageBar.isEmpty())
    {
        const int totalSeconds = juce::jmax(0, (int)transportTime);
        const auto time = juce::String(totalSeconds / 60) + ":" + juce::String(totalSeconds % 60).paddedLeft('0', 2);
        auto state = stageBar.removeFromLeft(juce::jmin(150, stageBar.getWidth()));
        g.setColour(transportPlaying ? LyricTheme::accent : LyricTheme::subtle);
        g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre({ (float)state.getX() + 3.0f, (float)state.getCentreY() }));
        g.setColour(transportPlaying ? LyricTheme::text : LyricTheme::muted);
        g.setFont(LyricTheme::Type::label());
        g.drawText((transportPlaying ? "Playing  " : "Standby  ") + time, state.withTrimmedLeft(14), juce::Justification::centredLeft, true);
    }
    // A transition node under the pointer loops in the preview: say which.
    if (transitionPreview >= 0)
    {
        auto middle = regions.stageBar;
        middle = middle.withSizeKeepingCentre(juce::jmin(220, middle.getWidth()), middle.getHeight());
        g.setColour(LyricTheme::info);
        g.setFont(LyricTheme::Type::caption());
        g.drawText("Previewing transition " + juce::String(transitionPreview + 1) + " to " + juce::String(transitionPreview + 2),
                   middle, juce::Justification::centred, true);
    }

    if (timingModeActive && !regions.timelinePanel.isEmpty())
    {
        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - timingGlowStartedMs) * 0.001;
        const float pulse = 0.5f + 0.5f * (float)std::sin(elapsed * juce::MathConstants<double>::twoPi / 2.4);
        const auto outline = regions.timelinePanel.toFloat().reduced(1.5f);
        // A restrained, slowly breathing border; no flashing or moving shapes.
        for (int spread = 4; spread >= 1; --spread)
        {
            g.setColour(LyricTheme::record.withAlpha((0.014f + pulse * 0.014f) * (5 - spread)));
            g.drawRoundedRectangle(outline.reduced((float)spread), 4.0f, 1.5f);
        }
        g.setColour(LyricTheme::record.withAlpha(0.34f + pulse * 0.26f));
        g.drawRoundedRectangle(outline, 4.0f, 1.3f);
    }
}

void LyricVSTAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();
    if (presetOverlay != nullptr)
        presetOverlay->setBounds(bounds);
    if (colourPicker != nullptr)
    {
        colourPicker->setBounds(bounds);
        const auto [panel, clear] = colourPickerAreas();
        colourPicker->setPanelArea(panel, clear);
    }
    hoverHelp.setVisible(!showExportPanel && presetOverlay == nullptr);
    const auto regions = makeEditorRegions(bounds, compactDesignPage);
    blendBar.setVisible(!previewFullscreen && !showExportPanel);
    scriptTabButton.setVisible(!previewFullscreen && !showExportPanel && regions.compact);
    designTabButton.setVisible(!previewFullscreen && !showExportPanel && regions.compact);

    // Everything but the preview (Focus) or the export page.
    const auto hideEditing = [this]
    {
        lyricEditor.setVisible(false);
        timeline.setVisible(false);
        settingsViewport.setVisible(false);
        for (auto* button : { &projectButton, &looksButton, &autoQualityButton })
            button->setVisible(false);
        controlSearch.setVisible(false);
        quickMacros.setVisible(false);
        costMeter.setVisible(false);
        formatButton.setVisible(false);
        quickStartViewport.setVisible(false);
        statusLabel.setVisible(false);
        clearTimingButton.setVisible(false);
        exportButton.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        audioMeters.setVisible(false);
        aboutButton.setVisible(false);
        timingModeButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
        timelineFitButton.setVisible(false);
        timelineZoomInButton.setVisible(false);
        setTransportVisible(false);
    };

    if (previewFullscreen)
    {
        updatePreviewVisibility();
        hideEditing();
        exportPanel.setVisible(false);
        fullscreenButton.setVisible(true);
        LyricTheme::setStyle(fullscreenButton, LyricTheme::ButtonStyle::secondary, "unfocus");
        lyricPreview.setBounds(FrameFormats::fit(bounds.reduced(24, 58), frameFormat()));
        safeArea.setBounds(lyricPreview.getBounds());
        safeArea.setVisible(showSafeAreas());
        hoverHelp.setBounds(24, getHeight() - 46, getWidth() - 48, 36);
        fullscreenButton.setBounds(bounds.getWidth() - 132, 14, 116, 30);
        return;
    }

    if (showExportPanel)
    {
        lyricPreview.setVisible(false);
        hideEditing();
        fullscreenButton.setVisible(false);
        safeArea.setVisible(false);
        exportPanel.setVisible(true);
        exportPanel.setBounds(bounds);
        return;
    }

    updatePreviewVisibility();
    lyricEditor.setVisible(!regions.scriptPanel.isEmpty());
    timeline.setVisible(!regions.timelinePanel.isEmpty());
    const bool railQuickStart = showQuickStart;
    const bool lookShown = !regions.lookPanel.isEmpty();
    settingsViewport.setVisible(lookShown && !railQuickStart);
    quickStartViewport.setVisible(lookShown && railQuickStart);
    controlSearch.setVisible(lookShown);
    looksButton.setVisible(lookShown);
    for (auto* button : { &projectButton, &autoQualityButton, &formatButton })
        button->setVisible(true);
    statusLabel.setVisible(true);
    clearTimingButton.setVisible(true);
    exportButton.setVisible(true);
    fullscreenButton.setVisible(true);
    LyricTheme::setStyle(fullscreenButton, LyricTheme::ButtonStyle::quiet, "focus", true);
    exportPanel.setVisible(false);
    previewQualitySlider.setVisible(true);
    previewQualityLabel.setVisible(true);
    audioMeters.setVisible(true);
    aboutButton.setVisible(true);
    costMeter.setVisible(true);
    timingModeButton.setVisible(true);
    // (Audio Playground in a DAW has no timeline.)
    for (auto* zoom : { &timelineZoomOutButton, &timelineFitButton, &timelineZoomInButton })
        zoom->setVisible(!regions.timelinePanel.isEmpty());
    setTransportVisible(processor.getAppHost() != nullptr);
    if constexpr (Edition::audioLab)
        for (auto* lyricOnly : std::initializer_list<juce::Component*> { &lyricEditor, &statusLabel, &clearTimingButton, &timingModeButton })
            lyricOnly->setVisible(false);
    if (tour != nullptr)
    {
        tour->setBounds(getLocalBounds());
        tour->toFront(false);
    }

    // App bar: the mark and Project; in the middle what changes the whole
    // picture (the quick macros, then Preview quality and Auto); Export video.
    {
        auto bar = regions.appBar.reduced(14, 11);
        bar.removeFromLeft(120);
        projectButton.setBounds(bar.removeFromLeft(96));
        exportButton.setBounds(bar.removeFromRight(136));
        bar.removeFromLeft(16);
        bar.removeFromRight(16);
        // Preview quality is a block like a macro's (its name over the
        // slider), with Auto beside it. Without room for all three macros
        // as well, they fold into a Quick button (a call-out).
        constexpr int autoWidth = 52, autoGap = 8, groupGap = 25, quickButtonWidth = 76;
        constexpr int qualityWidth = QuickMacros::blockWidth + autoGap + autoWidth;
        int macrosWidth = 0;
        if (quickMacros.hasMacros())
            macrosWidth = bar.getWidth() >= QuickMacros::rowWidth + groupGap + qualityWidth ? QuickMacros::rowWidth : quickButtonWidth;
        auto group = bar.withSizeKeepingCentre(juce::jmin(bar.getWidth(), macrosWidth + (macrosWidth > 0 ? groupGap : 0) + qualityWidth), 36);
        if (quickMacros.hasMacros())
        {
            const auto area = group.removeFromLeft(juce::jmin(macrosWidth, group.getWidth()));
            quickMacros.setBounds(area);
            quickMacros.setVisible(!area.isEmpty());
            group.removeFromLeft(groupGap);
        }
        autoQualityButton.setBounds(group.removeFromRight(autoWidth).withSizeKeepingCentre(autoWidth, 26));
        group.removeFromRight(autoGap);
        previewQualityLabel.setBounds(group.removeFromTop(15));
        previewQualitySlider.setBounds(group.withSizeKeepingCentre(group.getWidth(), 20));
    }

    // Script: its tools (Start timing beside the script's own Split words),
    // the timing state under them, then the lines.
    if (!regions.scriptPanel.isEmpty())
        lyricEditor.setBounds(regions.scriptPanel.withTrimmedTop(panelHeaderHeight));
    if (regions.compact)
    {
        // The rail's header switches between Script and Design.
        auto railHeader = (compactDesignPage ? regions.lookPanel : regions.scriptPanel)
            .withHeight(panelHeaderHeight).reduced(10, 6);
        scriptTabButton.setBounds(railHeader.removeFromLeft(railHeader.getWidth() / 2));
        designTabButton.setBounds(railHeader);
        scriptTabButton.setToggleState(!compactDesignPage, juce::dontSendNotification);
        designTabButton.setToggleState(compactDesignPage, juce::dontSendNotification);
    }

    // Design: search and Looks on top of the controls they find and replace.
    if (lookShown)
    {
        auto tools = regions.lookPanel.withTrimmedTop(panelHeaderHeight).withHeight(toolRowHeight).reduced(12, 4);
        looksButton.setBounds(tools.removeFromRight(86));
        tools.removeFromRight(8);
        controlSearch.setBounds(tools);
        settingsViewport.setBounds(panelContent(regions.lookPanel, true).withTrimmedTop(4));
        quickStartViewport.setBounds(settingsViewport.getBounds());
    }
    const int viewportContentWidth = juce::jmax(100, settingsViewport.getMaximumVisibleWidth());
    inspector.setSize(viewportContentWidth, inspector.getContentHeight());
    quickStart.setSize(juce::jmax(100, quickStartViewport.getMaximumVisibleWidth()), quickStart.getContentHeight());

    // The stage: the snapshot strip, the preview, and the stage bar.
    blendBar.setBounds(regions.strip.reduced(12, 6));
    const auto stageBounds = FrameFormats::fit(regions.preview.reduced(18, 14), frameFormat());
    lyricPreview.setBounds(stageBounds);
    safeArea.format = frameFormat();
    safeArea.setBounds(stageBounds);
    safeArea.setVisible(showSafeAreas() && lyricPreview.isVisible());
    safeArea.toFront(false);
    {
        // Left the app's transport, right the frame and Focus. Narrow, the
        // volume and the time tighten, then Play shows its icon only, and
        // last the volume goes.
        auto bar = regions.stageBar.reduced(12, 6);
        const bool app = processor.getAppHost() != nullptr;
        int timeWidth = 120, volumeWidth = 84, playWidth = 80;
        if (app)
        {
            // Wide enough for what Play can say now: Add song (no song yet),
            // or Play and Pause.
            const auto textWidth = [](const char* text)
            { return juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::button(), text); };
            const int text = processor.getAppHost()->hasAudio() ? juce::jmax(textWidth("Play"), textWidth("Pause"))
                                                                : textWidth("Add song");
            playWidth = juce::jmax(80, 20 + 16 + 7 + text + 6);
        }
        const int fullPlayWidth = playWidth;
        const auto leftWidth = [&]
        {
            if (!app) return 150;
            return playWidth + 8 + timeWidth + (monitorVolume != nullptr ? 8 + MonitorVolume::iconWidth + MonitorVolume::iconGap + volumeWidth : 0);
        };
        constexpr int rightWidth = 32 + 10 + 78;
        const int available = bar.getWidth();
        const auto fits = [&] { return leftWidth() + 16 + rightWidth <= available; };
        if (!fits()) volumeWidth = 56;
        if (!fits()) timeWidth = 104;
        if (!fits()) playWidth = 34; // Play shows its icon only.
        transportPlayButton.getProperties().set("iconOnly", playWidth < fullPlayWidth);

        fullscreenButton.setBounds(bar.removeFromRight(32));
        bar.removeFromRight(10);
        formatButton.setBounds(bar.removeFromRight(78));
        if (app)
        {
            transportPlayButton.setBounds(bar.removeFromLeft(playWidth));
            bar.removeFromLeft(8);
            transportTimeLabel.setBounds(bar.removeFromLeft(timeWidth));
            if (monitorVolume != nullptr)
            {
                bar.removeFromLeft(8);
                monitorVolume->setBounds(bar.removeFromLeft(MonitorVolume::iconWidth + MonitorVolume::iconGap + volumeWidth));
                if (!fits()) monitorVolume->setVisible(false);
            }
        }
    }

    // Timeline: the tempo (app) after the title; Clear timing and zoom on the right.
    if (!regions.timelinePanel.isEmpty())
    {
        auto header = regions.timelinePanel.withHeight(panelHeaderHeight).reduced(12, 6);
        header.removeFromLeft(84);
        if (processor.getAppHost() != nullptr)
        {
            tempoLabel.setBounds(header.removeFromLeft(34));
            header.removeFromLeft(4);
            tempoEditor.setBounds(header.removeFromLeft(58));
        }
        timelineZoomInButton.setBounds(header.removeFromRight(28));
        header.removeFromRight(4);
        timelineFitButton.setBounds(header.removeFromRight(44));
        header.removeFromRight(4);
        timelineZoomOutButton.setBounds(header.removeFromRight(28));
        header.removeFromRight(12);
        if constexpr (Edition::lyrics)
            clearTimingButton.setBounds(header.removeFromRight(108));
        timeline.setBounds(panelContent(regions.timelinePanel, false).reduced(8, 0).withTrimmedBottom(6));
    }

    // Status bar: help on the left; the sound, the render load and About on the right.
    {
        auto status = regions.statusBar.reduced(14, 3);
        aboutButton.setBounds(status.removeFromRight(58).reduced(0, 3));
        status.removeFromRight(12);
        const bool roomForMeters = status.getWidth() >= 600;
        costMeter.setVisible(roomForMeters);
        audioMeters.setVisible(roomForMeters);
        if (roomForMeters)
        {
            costMeter.setBounds(status.removeFromRight(92).reduced(0, 6));
            status.removeFromRight(14);
            audioMeters.setBounds(status.removeFromRight(176).reduced(0, 8));
            status.removeFromRight(18);
        }
        hoverHelp.setBounds(status);
    }
}

void LyricVSTAudioProcessorEditor::setTimingArmed(bool armed)
{
    timingModeActive = armed;
    timingPlaybackObserved = armed && transportPlaying;
    timingGlowStartedMs = juce::Time::getMillisecondCounterHiRes();
    timingModeButton.setToggleState(armed, juce::dontSendNotification);
    timingModeButton.setButtonText(armed ? "Timing armed" : "Start timing");
    wasDownArrowDown = false;
    wasDeleteDown = false;
    repaint();
}

// The preview's text when there are no lyrics: the wordmark in Lyric Video Maker,
// nothing in Audio Playground (only the visualizers).
juce::String LyricVSTAudioProcessorEditor::previewPlaceholder()
{
    return Edition::lyrics ? juce::String(Edition::title) : juce::String();
}

void LyricVSTAudioProcessorEditor::updatePreviewVisibility()
{
    // The preview is always shown (an empty project's shows the wordmark in
    // the look). Native preview surfaces must stay hidden for the entire
    // overlay lifetime, including timer refreshes and its deferred dismissal.
    const bool unobstructed = !showExportPanel && presetOverlay == nullptr;
    lyricPreview.setVisible(unobstructed);
    safeArea.setVisible(unobstructed && showSafeAreas() && !showExportPanel);
    hoverHelp.setVisible(unobstructed);
}

void LyricVSTAudioProcessorEditor::mouseDown(const juce::MouseEvent& event)
{
    auto* target = event.originalComponent;
    bool clickedControl = false;
    // (Safe: committing the script's text below can rebuild its rows.)
    juce::Component::SafePointer<juce::Button> clickedButton;
    for (auto* component = target; component != nullptr && component != this;
         component = component->getParentComponent())
    {
        if (dynamic_cast<juce::TextEditor*>(component) != nullptr)
            return;
        if (auto* label = dynamic_cast<juce::Label*>(component); label != nullptr && label->isBeingEdited())
            return;
        if (clickedButton == nullptr)
            if (auto* button = dynamic_cast<juce::Button*>(component)) clickedButton = button;
        clickedControl = clickedControl || dynamic_cast<juce::Button*>(component) != nullptr
            || dynamic_cast<juce::ComboBox*>(component) != nullptr
            || dynamic_cast<juce::Slider*>(component) != nullptr
            || dynamic_cast<juce::ListBox*>(component) != nullptr
            || dynamic_cast<juce::ScrollBar*>(component) != nullptr;
    }

    const bool clickedAButton = clickedButton != nullptr;
    lyricEditor.commitPendingText();

    // A clicked button does not keep the keyboard focus the click gave it
    // (it would stay selected, and Return would press it again): the focus
    // goes back to the panel around it that takes keys (the tour, the colour
    // picker, the Looks window, the script), else the editor, whose
    // shortcuts (Space, the arrows) then work at once. A button that did not
    // take the focus is left to the rule below.
    if (clickedAButton)
    {
        if (clickedButton == nullptr) return; // Removed by the commit above.
        if (clickedButton->hasKeyboardFocus(true))
        {
            juce::Component* owner = this;
            for (auto* c = clickedButton->getParentComponent(); c != nullptr && c != this; c = c->getParentComponent())
                if (c->getWantsKeyboardFocus() && dynamic_cast<juce::Button*>(c) == nullptr)
                {
                    owner = c;
                    break;
                }
            owner->grabKeyboardFocus();
            return;
        }
    }

    // Blank surfaces normally don't take focus, leaving the caret active in
    // the old editor. Explicitly return those clicks to keyboard shortcuts.
    // Interactive controls retain their own native keyboard behavior.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool textStillFocused = dynamic_cast<juce::TextEditor*>(focused) != nullptr
                               && isParentOf(focused);
    if (!clickedControl || textStillFocused)
    {
        if (presetOverlay != nullptr && presetOverlay->isVisible())
            presetOverlay->grabKeyboardFocus();
        else
            grabKeyboardFocus();
    }
}

// Tab moves between the fields, lists and panels that take keys, never onto
// a button (buttons do not keep the keyboard focus: see mouseDown).
std::unique_ptr<juce::ComponentTraverser> LyricVSTAudioProcessorEditor::createKeyboardFocusTraverser()
{
    struct SkipButtons final : juce::KeyboardFocusTraverser
    {
        static bool isButton(juce::Component* c) { return dynamic_cast<juce::Button*>(c) != nullptr; }

        juce::Component* getNextComponent(juce::Component* current) override
        {
            auto* next = juce::KeyboardFocusTraverser::getNextComponent(current);
            for (int guard = 0; next != nullptr && isButton(next) && guard < 4096; ++guard)
                next = juce::KeyboardFocusTraverser::getNextComponent(next);
            return next;
        }

        juce::Component* getPreviousComponent(juce::Component* current) override
        {
            auto* previous = juce::KeyboardFocusTraverser::getPreviousComponent(current);
            for (int guard = 0; previous != nullptr && isButton(previous) && guard < 4096; ++guard)
                previous = juce::KeyboardFocusTraverser::getPreviousComponent(previous);
            return previous;
        }

        std::vector<juce::Component*> getAllComponents(juce::Component* parent) override
        {
            auto all = juce::KeyboardFocusTraverser::getAllComponents(parent);
            all.erase(std::remove_if(all.begin(), all.end(), isButton), all.end());
            return all;
        }
    };
    return std::make_unique<SkipButtons>();
}

// What a preview frame is drawn from. The editor's timer refreshes it 15 times
// a second; a preview that runs faster (a light look: LyricPreview) asks for it
// before each of its frames, so the faster frames show new levels, a new cue
// time and the look as it is now.
void LyricVSTAudioProcessorEditor::feedPreviewAudio()
{
    auto& analyzer = processor.getAnalyzer();
    lyricPreview.setAudioData(analyzer.getBassLevel(), analyzer.getMidLevel(), analyzer.getTrebleLevel());
    // Only copy audio for the preview when some look shows a visualization.
    lyricPreview.setAudioVisual(PresetBlend::showsVisualizers(processor.getCurrentLook())
                                    ? processor.getAudioVisualFrame() : nullptr);
}

void LyricVSTAudioProcessorEditor::feedPreviewLyric(bool isPlaying, bool hasTransportPosition, double currentTime)
{
    const auto& events = processor.getLyricManager().getEvents();
    // Stopped or scrubbing, the preview still shows the cue under the
    // playhead with its full context (Repetition reads the whole script, so a
    // chorus counts as repeated even if its earlier times were not played).
    const int stoppedIndex = !isPlaying && hasTransportPosition
        ? processor.getLyricManager().getActiveLyricIndex(currentTime) : -1;
    if ((isPlaying || stoppedIndex >= 0) && !events.empty())
    {
        int idx = processor.getLyricManager().getActiveLyricIndex(currentTime);
        if (idx >= 0 && idx < (int)events.size())
        {
            lastLyricText = events[idx].text;
            const int scriptVersion = processor.getLyricManager().stateVersion.load();
            if (idx != contextCueIndex || scriptVersion != contextStateVersion)
            {
                if (scriptVersion != contextStateVersion || normalisedLines.size() != events.size())
                    normalisedLines = LyricRenderContext::normalisedLines(events);
                contextCueIndex = idx;
                contextStateVersion = scriptVersion;
                cueContext = LyricRenderContext::atTime(events, currentTime, idx, &normalisedLines);
            }
            auto context = cueContext;
            context.elapsed = currentTime - events[(size_t)idx].startTime;
            context.timelineTime = currentTime;
            context.applyDrops(processor.getLyricManager().getDrops(), currentTime);
            lyricPreview.setLyricFrame(events[idx].text, context);
        }
        else
        {
            lastLyricText.clear();
            lyricPreview.setLyricText("");
        }
    }
    else
    {
        // Frozen on last lyric, or placeholder if no lyrics yet
        if (lastLyricText.isNotEmpty())
            lyricPreview.setLyricText(lastLyricText);
        else if (!events.empty())
            lyricPreview.setLyricText(events[0].text);
        else
            lyricPreview.setLyricText(previewPlaceholder());
    }
}

void LyricVSTAudioProcessorEditor::feedPreview()
{
    if (lyricPreview.getFrameRate() <= editorTimerHz) return; // The editor's own ticks are as often.
    feedPreviewAudio();
    bool isPlaying = false, hasTransportPosition = false;
    double currentTime = 0.0;
    if (auto* playHead = processor.getPlayHead())
        if (auto position = playHead->getPosition())
        {
            hasTransportPosition = true;
            isPlaying = position->getIsPlaying();
            const auto seconds = position->getTimeInSeconds();
            if (seconds.hasValue())
                currentTime = *seconds;
            lyricPreview.setTransportTime(currentTime, seconds.hasValue());
            const auto ppq = position->getPpqPosition();
            lyricPreview.setBeat(ppq.hasValue() ? *ppq : 0.0, ppq.hasValue());
        }
    feedPreviewLyric(isPlaying, hasTransportPosition, currentTime);
    updateLook();
}

void LyricVSTAudioProcessorEditor::timerCallback()
{
    processor.applyPendingContentEdit();
    updateTransportDisplay();
    if (const int layerVersion = processor.getLayerVersion(); layerVersion != lastLayerVersion)
    {
        // A snapshot was entered silently: show its values without telling the host.
        lastLayerVersion = layerVersion;
        inspector.showValues([this](const juce::String& id) { return processor.getLayerValue(id); });
        quickMacros.showValues([this](const juce::String& id) { return processor.getLayerValue(id); });
    }
    inspector.refreshCreativeList();
    // Check if LyricManager state changed (e.g. from setStateInformation)
    int currentVersion = processor.getLyricManager().stateVersion.load();
    if (currentVersion != lastSeenStateVersion)
    {
        lastSeenStateVersion = currentVersion;
        lyricEditor.rebuild();
        timeline.refreshEvents();
        updatePreviewVisibility(); // The script may have become empty or non-empty.
        repaint(); // Line and timed counts in the card headers.
    }

    auto& analyzer = processor.getAnalyzer();
    feedPreviewAudio();
    audioMeters.setLevels(analyzer.getBassMeterLevel(), analyzer.getMidMeterLevel(),
                          analyzer.getTrebleMeterLevel());

    const auto& events = processor.getLyricManager().getEvents();
    bool isPlaying = false;
    bool hasTransportPosition = false;
    double currentTime = 0.0;

    bool transportTimeKnown = false;
    if (auto* playHead = processor.getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            hasTransportPosition = true;
            isPlaying = position->getIsPlaying();
            auto timeInSeconds = position->getTimeInSeconds();
            if (timeInSeconds.hasValue())
            {
                currentTime = *timeInSeconds;
                transportTimeKnown = true;
                timeline.setPlayheadPosition(currentTime);
            }
            const auto ppq = position->getPpqPosition();
            lyricPreview.setBeat(ppq.hasValue() ? *ppq : 0.0, ppq.hasValue());
        }
    }

    if (hasTransportPosition && !isPlaying)
        processor.setPreviewTime(currentTime); // The Blend lane follows the playhead while stopped too.
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        // Scrubbing while stopped also drafts the preview (Auto quality).
        if (!isPlaying && hasTransportPosition)
        {
            if (lastQualityTime >= 0.0 && std::abs(currentTime - lastQualityTime) > 1.0e-3)
                lastInteractionMs = now;
            lastQualityTime = currentTime;
        }
        else if (lastQualityTime < 0.0)
            lastQualityTime = 0.0;
        updatePreviewQuality();
        const auto bank = processor.getBlendBank();
        costMeter.update(lyricPreview.getBusyMs(), lyricPreview.getLastCost(), lyricPreview.getRenderScale(), lyricPreview.getFrameRate());
        if (const auto lut = processor.getLut()) inspector.setLutName(lut->name);
        else inspector.setLutName({});
        if (showQuickStart)
        {
            // Step 1 also tags the chorus from repeated lines, once.
            auto& manager = processor.getLyricManager();
            if (!quickStartSectionsTried && manager.getNumEvents() >= 4)
            {
                quickStartSectionsTried = true;
                bool tagged = false;
                for (const auto& event : manager.getEvents()) tagged = tagged || event.section.isNotEmpty();
                if (!tagged) lyricEditor.suggestSectionsFromRepeats();
            }
            quickStart.refresh();
        }
        if (now - lastTipMs > 1000.0) showCombinationTips();
        // A project load can change the frame while the editor is open.
        if (formatButton.getButtonText() != FrameFormats::shortName(frameFormat()))
        {
            formatButton.setButtonText(FrameFormats::shortName(frameFormat()));
            resized();
        }
        // Arrangement lanes: one row per snapshot.
        juce::StringArray names;
        for (const auto& slot : bank->slots) names.add(slot.name);
        timeline.setSnapshots(names);
        // The preview header names what is being previewed.
        const int previewState = transitionPreview >= 0 ? 4 + transitionPreview * 8 : 0;
        if (previewState != lastPreviewState)
        {
            lastPreviewState = previewState;
            repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).stageBar);
        }
        // The Design header names the snapshot being edited.
        const auto enteredName = juce::String(bank->activeSlot) + ":" + (bank->activeSlot >= 0 && bank->activeSlot < (int)bank->slots.size()
                                                                           ? bank->slots[(size_t)bank->activeSlot].name : juce::String());
        if (enteredName != lastEnteredName)
        {
            lastEnteredName = enteredName;
            repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).lookPanel.withHeight(panelHeaderHeight));
        }
    }

    // Playback starting leaves a temporarily entered snapshot: the snapshot
    // nearest Blend is entered, as when Blend moves.
    if (isPlaying && !transportPlaying && processor.getBlendBank()->activeSlot != processor.getHomeSnapshot())
        processor.enterBlendSlot(processor.getHomeSnapshot());

    if (timingModeActive && hasTransportPosition)
    {
        if (isPlaying)
            timingPlaybackObserved = true;
        else if (timingPlaybackObserved)
            setTimingArmed(false);
    }
    if (timingModeActive && !previewFullscreen && !showExportPanel)
        repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).timelinePanel);

    const bool transportDisplayChanged = transportPlaying != isPlaying
                                      || (int)transportTime != (int)currentTime;
    transportPlaying = isPlaying;
    transportTime = currentTime;
    audioMeters.setTransportRunning(isPlaying);
    lyricPreview.setAnimationActive(isPlaying);
    lyricPreview.setTransportTime(currentTime, transportTimeKnown);
    lyricPreview.setVideoFrameRate((double)exportPanel.getFrameRate());
    if (transportDisplayChanged && !previewFullscreen && !showExportPanel)
    {
        // The stage bar shows the DAW's state and time.
        repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).stageBar);
    }

    // If this editor was created while an export is already running (window
    // closed and reopened mid-export), open the export panel automatically so
    // the current progress is visible and keeps updating.
    if (!showExportPanel && !exportPanelAutoShown && processor.isExporting())
    {
        exportPanelAutoShown = true;
        showExportPanel = true;
        exportPanel.setExportData(processor.getCurrentLook(), processor.getAudioSampleRate());
        exportPanel.setProcessor(&processor);
        resized();
        repaint();
    }

    // Keep the initial export snapshot current while the panel is open. Once
    // the DAW bounce begins, parameter automation is sampled per audio block
    // directly by the processor.
    if (showExportPanel)
    {
        exportPanel.updateLook(processor.getCurrentLook());
        updateExportChecklist();
    }

    const bool timingShortcutHasFocus = timingKeysReachEditor();
    // A tap is recorded as the key goes down (keyStateChanged); this tick
    // only catches one that never reached the editor as a key event.
    bool isDownNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::downKey);
    if (timingModeActive && timingShortcutHasFocus
        && isDownNow && !wasDownArrowDown && isPlaying && !events.empty())
    {
        recordTimingTap(currentTime);
    }
    wasDownArrowDown = isDownNow;

    // Poll for backspace/delete - clears the time assignment of the selected word.
    // Ignored while typing in a text editor.
    bool isDeleteNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::backspaceKey)
                    || juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::deleteKey);
    if (timingModeActive && timingShortcutHasFocus && isDeleteNow && !wasDeleteDown)
    {
        int idx = lyricEditor.getSelectedRow();
        if (idx >= 0 && idx < (int)events.size() && events[idx].startTime >= 0.0)
        {
            processor.getLyricManager().clearTiming(idx);
            timeline.refreshEvents();
            statusLabel.setText("Cleared timing for line " + juce::String(idx + 1) + "/" +
                               juce::String((int)events.size()),
                               juce::dontSendNotification);
            repaint();
        }
    }
    wasDeleteDown = isDeleteNow;

    feedPreviewLyric(isPlaying, hasTransportPosition, currentTime);

    if (exportPanel.isExportActive())
    {
        auto progress = processor.getExportProgress();
        statusLabel.setText(progress.statusText,
                           juce::dontSendNotification);
        exportButton.setEnabled(false);
        exportButton.setButtonText("Export active");
    }
    else
    {
        exportButton.setEnabled(true);
        exportButton.setButtonText("Export video");

        int timedCount = 0;
        for (const auto& event : events)
            if (event.startTime >= 0.0)
                ++timedCount;

        clearTimingButton.setEnabled(!events.empty());
        timelineFitButton.setEnabled(timedCount > 0);

        // One line under the script's tools (the count is in its header).
        juce::String message;
        if (events.empty())
            message = "Add your first line, or paste a whole verse";
        else if (timingModeActive)
        {
            const int next = processor.getLyricManager().getFirstUnassignedIndex();
            if (next < 0 || next >= (int)events.size()) message = "Timing complete";
            else if (!timingShortcutHasFocus) message = "Click the timeline or a line number to go on timing";
            else if (!isPlaying)
                message = AppMode::pick("Armed: play the DAW, then tap Down Arrow for each line",
                                        "Armed: press Space, then tap Down Arrow for each line");
            else
                message = "Down Arrow records the next line: \"" + events[next].text.substring(0, 48) + "\"";
        }
        else if (timedCount == (int)events.size())
            message = "All lines timed: drag cues to refine, then export";
        else
            message = "Start timing records a cue for each line";
        statusLabel.setText(message, juce::dontSendNotification);
    }

    updateLook();

}

void LyricVSTAudioProcessorEditor::parameterChanged(const juce::String& parameterID, float newValue)
{
    // The look itself is read from the processor; only preview quality needs
    // pushing into the renderer.
    if (parameterID == "render_scale")
    {
        juce::ignoreUnused(newValue);
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) updatePreviewQuality();
        else juce::MessageManager::callAsync([safe = juce::Component::SafePointer<LyricVSTAudioProcessorEditor>(this)]
                                             { if (safe != nullptr) safe->updatePreviewQuality(); });
    }
}

void LyricVSTAudioProcessorEditor::wireParameters()
{
    auto& apvts = processor.getAPVTS();
    apvts.addParameterListener("render_scale", this);
    if (auto* rangedParam = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter("render_scale")))
        parameterChanged("render_scale", rangedParam->convertFrom0to1(rangedParam->getValue()));
}

void LyricVSTAudioProcessorEditor::updateLook()
{
    // While the DAW plays, the preview always shows the blend (never a
    // snapshot entered away from Blend on its own).
    auto look = transportPlaying ? processor.getCurrentLook() : processor.getPreviewLook();
    // Auto quality: any change to the look while stopped is an interaction.
    // Only edits count: Blend moving between snapshots (and entering one)
    // keeps the chosen quality.
    if (!transportPlaying)
    {
        auto edited = processor.getRawLook();
        const int layer = processor.getLayerVersion();
        if (!(edited == lastQualityLook))
        {
            if (lastQualityTime >= 0.0 && layer == lastQualityLayer)
                lastInteractionMs = juce::Time::getMillisecondCounterHiRes();
            lastQualityLook = edited;
        }
        lastQualityLayer = layer;
    }
    if (const auto bank = processor.getBlendBank(); bank != nullptr && bank->slots.size() >= 2)
    {
        const int count = (int)bank->slots.size();
        if (transitionPreview >= 0 && transitionPreview + 1 < count)
        {
            // Loop the transition: from one snapshot to the next and back.
            const double seconds = (juce::Time::getMillisecondCounterHiRes() - transitionPreviewStartMs) / 1000.0;
            const float phase = 0.5f - 0.5f * (float)std::cos(seconds * juce::MathConstants<double>::twoPi / 2.6);
            auto looping = processor.getCurrentLook(); // The whole bank, even while another snapshot is entered.
            looping.blendPosition = ((float)transitionPreview + phase) / (float)(count - 1);
            lyricPreview.setParams(looping);
            return;
        }
    }
    // Preview-only view from the look stack: solo an effect.
    auto view = inspector.getPreviewOverride();
    if (view.soloPage >= 0)
    {
        const auto adjust = [&view](LookParams& params) { LookAdvice::soloPage(params, (LookPage)view.soloPage); };
        adjust(look);
        if (look.blendBank != nullptr)
        {
            // Keep the adjusted bank while nothing changes: a new pointer re-renders.
            if (previewBankSource != look.blendBank || previewBankView != view)
            {
                auto bank = *look.blendBank;
                for (auto& slot : bank.slots) adjust(slot.look);
                previewBankSource = look.blendBank;
                previewBankView = view;
                previewBank = std::make_shared<const PresetBlendBank>(std::move(bank));
            }
            look.blendBank = previewBank;
        }
    }
    lyricPreview.setParams(look);
}

void LyricVSTAudioProcessorEditor::loadPreset(const VisualPreset& preset)
{
    auto look = preset.look;
    PresetBlend::keepTransparency(look, processor.getRawLook());
    applyLook(look, "Applied look " + preset.name, preset.name);
}

void LyricVSTAudioProcessorEditor::applyLook(const LookParams& look, const juce::String& historyLabel,
                                             const juce::String& snapshotName)
{
    juce::ignoreUnused(historyLabel);
    auto& apvts = processor.getAPVTS();
    for (const auto& control : lookControls)
        if (auto* param = apvts.getParameter(control.id))
        {
            const auto normalized = param->convertTo0to1(control.get(look));
            if (param->getValue() != normalized)
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost(normalized);
                param->endChangeGesture();
            }
        }
    // A host value may already equal the look's while the layer (the entered
    // snapshot) differs; make sure the whole look reaches the edited snapshot.
    auto edited = processor.getRawLook();
    for (const auto& control : lookControls)
        control.ref(edited) = control.get(look);
    processor.loadLayer(edited);
    if (snapshotName.isNotEmpty())
    {
        // The snapshot takes the look's name.
        auto bank = *processor.getBlendBank();
        if (bank.activeSlot >= 0 && bank.activeSlot < (int)bank.slots.size())
        {
            bank.slots[(size_t)bank.activeSlot].name = snapshotName;
            bank.slots[(size_t)bank.activeSlot].look = edited;
            bank.slots[(size_t)bank.activeSlot].look.customFont.reset();
            processor.setBlendBank(std::move(bank));
        }
    }
}

void LyricVSTAudioProcessorEditor::commitPendingEdits()
{
    lyricEditor.commitPendingText();
}

void LyricVSTAudioProcessorEditor::updatePreviewQuality()
{
    const float chosen = processor.getAPVTS().getRawParameterValue("render_scale")->load();
    const bool drafting = autoQualityButton.getToggleState()
                       && juce::Time::getMillisecondCounterHiRes() - lastInteractionMs < 450.0;
    const float scale = drafting ? juce::jmin(chosen, 0.3f) : chosen;
    if (std::abs(lyricPreview.getRenderScale() - scale) > 1.0e-4f)
        lyricPreview.setRenderScale(scale);
}

void LyricVSTAudioProcessorEditor::showProjectMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    // Menu ids: fixed items below 20; recent projects (at most maxProjects)
    // to open from 20, to import snapshots from at 40.
    enum { maxProjects = 12, recentProjectId = 20, importRecentId = 40 };
    enum { importProjectId = 1, saveProjectId = 2, importLookId = 3, exportBankId = 4, importBankId = 5, libraryId = 6, demoId = 7, shareId = 8 };
    juce::Array<juce::File> projects;
    if (const auto* host = processor.getAppHost())
        for (const auto& file : host->getRecentProjects())
            if (file.existsAsFile() && projects.size() < maxProjects) projects.add(file);
    if (processor.getAppHost() != nullptr)
    {
        // The app: open a recent project itself (script, looks, song), newest first.
        juce::PopupMenu recent;
        for (int i = 0; i < projects.size(); ++i)
            recent.addItem(recentProjectId + i, projects[i].getFileNameWithoutExtension());
        menu.addSubMenu("Load recent saves", recent, !projects.isEmpty());
        menu.addSeparator();
    }
    // Another project's snapshots and settings, without its script, Blend lane or song.
    menu.addSectionHeader("Snapshots from a project");
    menu.addItem(importProjectId, "Import snapshots from a project...");
    if (!projects.isEmpty())
    {
        juce::PopupMenu fromRecent;
        for (int i = 0; i < projects.size(); ++i)
            fromRecent.addItem(importRecentId + i, projects[i].getFileNameWithoutExtension());
        menu.addSubMenu("Import snapshots from a recent save", fromRecent);
    }
    // In a DAW the host saves the project: this writes it as a project file too.
    if (processor.getAppHost() == nullptr)
    {
        menu.addItem(saveProjectId, "Save as project file...");
        menu.addItem(shareId, "Save shareable copy without undo history...");
    }
    menu.addSeparator();
    menu.addSectionHeader("Your looks");
    menu.addItem(importLookId, "Import look file...");
    menu.addItem(exportBankId, "Export preset bank...");
    menu.addItem(importBankId, "Import preset bank...");
    menu.addItem(libraryId, "Show library folder");
    if (Edition::lyrics)
    {
        menu.addSeparator();
        menu.addItem(demoId, LookLibrary::newcomerDemoName);
    }
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&projectButton),
        [safe, projects](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice >= recentProjectId && choice < recentProjectId + projects.size())
            {
                // Asks to save changes first; the new project gets a new editor.
                if (auto* host = safe->processor.getAppHost()) host->openProject(projects[choice - recentProjectId]);
                return;
            }
            if (choice >= importRecentId && choice < importRecentId + projects.size())
            {
                safe->importProjectSnapshots(projects[choice - importRecentId]);
                return;
            }
            switch (choice)
            {
                case importProjectId: safe->chooseProjectToImport(); break;
                case saveProjectId: safe->chooseProjectFileToSave(); break;
                case shareId: safe->chooseProjectFileToSave(true); break;
                case importLookId: safe->chooseLookFilesToImport(); break;
                case exportBankId: safe->exportPresetBank(); break;
                case importBankId: safe->importPresetBank(); break;
                case libraryId:
                {
                    auto folder = PresetManager::getLibraryDirectory();
                    folder.createDirectory();
                    folder.revealToUser();
                    break;
                }
                case demoId: safe->startNewcomerDemo(); break;
                default: break;
            }
        });
}

void LyricVSTAudioProcessorEditor::importProjectSnapshots(const juce::File& project)
{
    juce::String error;
    const auto snapshots = AppProject::readSnapshots(project, error);
    if (!snapshots.isValid())
    {
        hoverHelp.showNotice(error);
        return;
    }
    hoverHelp.showNotice(AppProject::importSnapshots(processor, snapshots));
    // Its settings: the frame, safe areas and preview quality.
    autoQualityButton.setToggleState((bool)processor.getAPVTS().state.getProperty("auto_quality", false), juce::dontSendNotification);
    lastImportFolder = project.getParentDirectory();
    resized();
    repaint();
}

namespace
{
// Where a file chooser for projects starts: the last folder used, the app's
// recent projects, or Documents.
juce::File projectFolderFor(const LyricVSTAudioProcessor& processor, const juce::File& lastFolder)
{
    if (lastFolder.isDirectory()) return lastFolder;
    if (const auto* host = processor.getAppHost(); host != nullptr && !host->getRecentProjects().isEmpty())
        return host->getRecentProjects().getFirst().getParentDirectory();
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
}
}

void LyricVSTAudioProcessorEditor::chooseProjectToImport()
{
    bankChooser = std::make_unique<juce::FileChooser>("Import the snapshots of a project", projectFolderFor(processor, lastImportFolder),
                                                      AppProject::fileWildcard());
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe != nullptr && file.existsAsFile()) safe->importProjectSnapshots(file);
        });
}

void LyricVSTAudioProcessorEditor::chooseProjectFileToSave(bool sharing)
{
    const auto start = projectFolderFor(processor, lastImportFolder)
                           .getChildFile(juce::String("My ") + Edition::productName + (sharing ? " shared project" : " project") + AppProject::fileExtension());
    bankChooser = std::make_unique<juce::FileChooser>(sharing ? "Save shareable copy" : "Save as project file", start, AppProject::fileWildcard());
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, sharing](const juce::FileChooser& chooser)
        {
            auto file = chooser.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (!AppProject::isProjectFile(file))
            {
                file = file.withFileExtension(AppProject::fileExtension());
                if (file.exists())
                {
                    safe->hoverHelp.showNotice("That project already exists. Choose a different name.");
                    return;
                }
            }
            safe->commitPendingEdits();
            const auto saved = sharing ? AppProject::saveShareableCopy(file, safe->processor) : AppProject::save(file, safe->processor);
            safe->lastImportFolder = file.getParentDirectory();
            if (sharing && saved.wasOk())
                safe->hoverHelp.showNotice("Saved without undo history or song. Put any font and LUT beside the copy.");
            else safe->hoverHelp.showNotice(saved.wasOk() ? "Saved " + file.getFileName() + " (without the song)" : saved.getErrorMessage());
        });
}

void LyricVSTAudioProcessorEditor::chooseLookFilesToImport()
{
    bankChooser = std::make_unique<juce::FileChooser>("Import look files", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                      juce::String("*") + LookLibrary::lookExtension);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe](const juce::FileChooser& chooser)
        {
            const auto files = chooser.getResults();
            if (safe == nullptr || files.isEmpty()) return;
            safe->hoverHelp.showNotice(LookLibrary::importLookFiles(files, safe->presetManager));
        });
}

void LyricVSTAudioProcessorEditor::exportPresetBank()
{
    const auto start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                           .getChildFile(juce::String("My Hainstorm bank") + LookLibrary::bankExtension);
    bankChooser = std::make_unique<juce::FileChooser>("Export preset bank", start, juce::String("*") + LookLibrary::bankExtension);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe](const juce::FileChooser& chooser)
        {
            auto file = chooser.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (!file.hasFileExtension(LookLibrary::bankExtension))
                file = file.withFileExtension(LookLibrary::bankExtension);
            safe->hoverHelp.showNotice(LookLibrary::exportBank(file)
                                           ? juce::String("Exported your ") + Edition::productNameOf(false) + " and " + Edition::productNameOf(true)
                                                 + " looks to " + file.getFileName()
                                           : "Could not write that preset bank");
        });
}

void LyricVSTAudioProcessorEditor::importPresetBank()
{
    bankChooser = std::make_unique<juce::FileChooser>("Import preset bank",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), juce::String("*") + LookLibrary::bankExtension);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe == nullptr || !file.existsAsFile()) return;
            safe->hoverHelp.showNotice(LookLibrary::importBank(file, safe->presetManager));
        });
}

void LyricVSTAudioProcessorEditor::focusScriptForNewLine()
{
    previewFullscreen = false;
    fullscreenButton.setButtonText("Focus");
    compactDesignPage = false;
    resized();
    lyricEditor.selectRow(lyricEditor.getNumEventRows());
    repaint();
}

void LyricVSTAudioProcessorEditor::startNewcomerDemo()
{
    hoverHelp.showNotice(LookLibrary::loadNewcomerDemo(processor, presetManager));
    auto& manager = processor.getLyricManager();
    if (manager.getNumEvents() == 0)
    {
        // Give an empty project something to look at.
        LyricManager::ScopedEdit edit(manager);
        for (const auto& line : LookLibrary::newcomerDemoLyrics())
            manager.addEvent(manager.getNumEvents() - 1, line);
    }
    lyricEditor.rebuild();
    timeline.refreshEvents();
    updatePreviewVisibility();
    if (lastLyricText.isEmpty() && manager.getNumEvents() > 0)
        lyricPreview.setLyricText(lastLyricText = manager.getEvents()[0].text);
    startTour();
}

void LyricVSTAudioProcessorEditor::startTour()
{
    setTimingArmed(false);
    // The tour points at the look stack: the rail shows Design.
    if (showQuickStart) setQuickStartOpen(false);
    const auto region = [this](int which)
    {
        return [this, which]
        {
            const auto regions = makeEditorRegions(getLocalBounds(), compactDesignPage);
            return which == 0 ? regions.scriptPanel : which == 1 ? regions.stage
                 : which == 2 ? regions.lookPanel : regions.timelinePanel;
        };
    };
    const auto showScript = [this] { if (compactDesignPage) { compactDesignPage = false; resized(); } };
    const auto showDesign = [this](int page)
    {
        return [this, page]
        {
            if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) { compactDesignPage = true; resized(); }
            inspector.showPage(page);
        };
    };
    std::vector<NewcomerTour::Step> steps {
        { "Welcome to Lyric Video Maker",
          "The demo loaded three looks into snapshots: Tuff, CRT 1 and Night Signal. In a few steps you will see "
          "how lyrics, timing, looks and export fit together. Use the arrow keys or Next.",
          {}, {} },
        { "1. Write the script",
          "Every line becomes one cue on screen: type a line and press Return, or paste a whole verse. Right-click a line to "
          "mark where a section starts, emphasize or hold a word, or split a line that goes by too fast.",
          region(0), showScript },
        { "2. Time it to the song",
          AppMode::pick("Click Start timing above the script, play your DAW and press Down Arrow as each line is sung. Clear "
                        "timing, on the timeline, starts over. Right-click the ruler to add a drop.",
                        "Drop the song on the audio track, click Start timing above the script, press Space to play and press "
                        "Down Arrow as each line is sung. Clear timing, on the timeline, starts over. Right-click the ruler to add a drop."),
          region(3), {} },
        { "3. Watch it live",
          AppMode::pick("The preview shows what you will export. Under it, the frame menu switches to 9:16, 1:1 or 4:5 with "
                        "platform safe areas. Preview quality and Auto, at the top, set how sharp the preview is (Auto drafts it while "
                        "you drag); LOAD, in the status bar, shows how heavy the look is.",
                        "The preview shows what you will export. Under it are Play and the volume, and the frame menu (9:16, 1:1 or 4:5 "
                        "with platform safe areas). Preview quality and Auto, at the top, set how sharp the preview is (Auto drafts it "
                        "while you drag); LOAD, in the status bar, shows how heavy the look is."),
          region(1), {} },
        { "4. The look stack",
          "Design lists every part of a look in the order it is built: Words, Color, Medium, Visualizers, Light, Lens, Scene & "
          "frame, then Movement. A lit dot means that effect is on; click it to bypass, Alt-click to solo. The search above it "
          "finds any control, and the header names the snapshot you are editing.",
          region(2), showDesign(DesignPanel::stackPageId) },
        { "Words",
          "Type & layout sets the typeface, size and wrapping. Controls that currently do nothing say why, and clicking the "
          "hint fixes it. Right-click any control to reset it, pulse it on the beat or make it follow the bass.",
          region(2), showDesign(DesignPanel::pageId(LookPage::type)) },
        { "Color",
          "The palette every medium and effect uses. Click a color to open the picker, or take the colors from your "
          "cover art. Keep readable protects the words.",
          region(2), showDesign(DesignPanel::pageId(LookPage::colour)) },
        { "5. Looks",
          "Looks, above Design, opens the library: scroll through the looks, each with a preview, and apply one to the snapshot you are "
          + AppMode::pick("editing. Save your own looks there too; your DAW's undo takes an applied look back.",
                          "editing. Save your own looks there too; Undo takes an applied look back."),
          [this] { return looksButton.getBounds().expanded(4); }, {} },
        { "6. Snapshots and Blend",
          "Above the preview, each box is a snapshot: a complete look. Right-click one to duplicate, vary or remove it; Cmd- or Shift-click to "
          + AppMode::pick("change several at once. Blend moves between them, from your DAW's automation.",
                          "change several at once. Blend moves between them, following the Blend lane on the timeline."),
          [this] { return blendBar.getBounds(); }, {} },
        { "7. Export",
          AppMode::pick("Export video checks the project before you bounce (timing, readability, frame, render time), then renders the "
                        "video alongside your DAW's offline bounce, frame-perfect.",
                        "Export video checks the project (timing, readability, frame, render time), then renders the video "
                        "of the whole song, frame-perfect."),
          [this] { return exportButton.getBounds(); }, {} },
        { "Now make it yours",
          "Next, the quick start in Design walks through a whole video in six steps, each with a button that does it for "
          "you. Save single looks from Looks; Project > Import snapshots brings every snapshot of another project at once.",
          {}, [this] { inspector.showPage(DesignPanel::stackPageId); } },
    };
    tour = std::make_unique<NewcomerTour>(std::move(steps));
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    // The demo ends in the quick start (also when the tour is skipped).
    tour->onFinished = [safe]
    {
        if (safe == nullptr) return;
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr) return;
            safe->tour.reset();
            safe->setQuickStartOpen(true);
            safe->grabKeyboardFocus();
        });
    };
    addAndMakeVisible(*tour);
    tour->setBounds(getLocalBounds());
    tour->start();
}

void LyricVSTAudioProcessorEditor::makeSnapshotPerSection()
{
    auto& manager = processor.getLyricManager();
    if (manager.getEvents().empty())
    {
        hoverHelp.showNotice("Add your lyrics first: each section of the song gets its own snapshot");
        return;
    }
    bool tagged = false;
    bool guessed = false;
    for (const auto& event : manager.getEvents()) tagged = tagged || event.section.isNotEmpty();
    if (!tagged && !lyricEditor.suggestSectionsFromRepeats())
    {
        // Nothing repeats: alternate verse and chorus every four lines, so
        // there is still something to shape (retag by right-clicking a line).
        juce::StringArray sections;
        for (int i = 0; i < manager.getNumEvents(); ++i) sections.add((i / 4) % 2 == 0 ? "Verse" : "Chorus");
        manager.setSections(sections);
        lyricEditor.rebuild();
        guessed = true;
    }
    // Sections share a snapshot by kind: Verse 1 and Verse 2 are both "Verse".
    const auto kindOf = [](const juce::String& section)
    {
        return section.trimCharactersAtEnd(" 0123456789").trim();
    };
    const auto& events = manager.getEvents();
    struct Run { juce::String kind; double start; };
    std::vector<Run> runs;
    juce::StringArray kinds;
    for (size_t i = 0; i < events.size(); ++i)
    {
        if (events[i].section.isEmpty() || (i > 0 && events[i - 1].section == events[i].section)) continue;
        const auto kind = kindOf(events[i].section);
        kinds.addIfNotAlreadyThere(kind);
        for (size_t k = i; k < events.size() && events[k].section == events[i].section; ++k)
            if (events[k].startTime >= 0.0) { runs.push_back({ kind, events[k].startTime }); break; }
    }
    auto bank = *processor.getBlendBank();
    auto current = processor.getRawLook();
    current.customFont.reset();
    bank.slots[(size_t)bank.activeSlot].look = current;
    // One snapshot per kind: reuse one already named after it, then untouched
    // defaults, then add new ones (starting from the look being edited).
    std::vector<int> slotFor;
    std::vector<bool> used(bank.slots.size(), false);
    for (const auto& kind : kinds)
    {
        int found = -1;
        for (size_t i = 0; i < bank.slots.size() && found < 0; ++i)
            if (!used[i] && bank.slots[i].name == kind) found = (int)i;
        for (size_t i = 0; i < bank.slots.size() && found < 0; ++i)
            if (!used[i] && bank.slots[i].name == "Default" && bank.slots[i].look == processor.getDefaultLook()) found = (int)i;
        if (found < 0 && bank.slots.size() < PresetBlendBank::maximumSlots)
        {
            auto& added = bank.slots.emplace_back();
            added.look = current;
            added.pendingDefault = false;
            used.push_back(false);
            found = (int)bank.slots.size() - 1;
        }
        if (found < 0) break;
        if (bank.slots[(size_t)found].name == "Default") bank.slots[(size_t)found].look = current;
        bank.slots[(size_t)found].name = kind;
        used[(size_t)found] = true;
        slotFor.push_back(found);
    }
    const int count = (int)bank.slots.size();
    processor.setBlendBank(bank);
    snapshotsPerSectionMade = true;
    // The app's Blend lane moves to each section's snapshot just before it
    // starts. (In a DAW, Blend is automated in the DAW: nothing to draw here.)
    std::vector<BlendKey> keys;
    float previous = -1.0f;
    for (const auto& run : runs)
    {
        const int index = kinds.indexOf(run.kind);
        if (index < 0 || index >= (int)slotFor.size()) continue;
        const float value = count > 1 ? (float)slotFor[(size_t)index] / (float)(count - 1) : 0.0f;
        if (previous >= 0.0f && std::abs(previous - value) > 1.0e-4f)
            keys.push_back({ juce::jmax(0.0, run.start - 0.4), previous });
        keys.push_back({ run.start, value });
        previous = value;
    }
    if (!keys.empty()) keys.front().time = 0.0;
    if (AppMode::isStandalone() && !keys.empty()) manager.setBlendLane(keys);
    timeline.refreshEvents();
    juce::String message = "Each section has its own snapshot (" + kinds.joinIntoString(", ") + "). Click one above to change it";
    if (AppMode::isStandalone())
        message << (runs.empty() ? ". Time the lines, then press this again so the Blend lane moves between them."
                                 : "; the Blend lane on the timeline moves between them.");
    else
        message << ". Automate Blend in your DAW to move between them.";
    if (guessed) message << " No lines repeat, so sections alternate every four lines: right-click a line in Script to retag it.";
    hoverHelp.showNotice(message);
}

// --- Render cost meter ---------------------------------------------------------------------

RenderCostMeter::RenderCostMeter()
{
    setTitle("Render cost");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Render cost: how heavy this look is to draw. It appears once the preview has drawn a frame.");
}

void RenderCostMeter::update(double busyMs, const RenderCost& lastFrame, float quality, int framesPerSecond)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (lastBusyMs < 0.0) { lastBusyMs = busyMs; lastSampleMs = now; return; }
    const double elapsed = now - lastSampleMs;
    if (elapsed < 250.0) return; // Measure over at least a quarter second.
    const float busy = (float)juce::jlimit(0.0, 1.5, (busyMs - lastBusyMs) / elapsed);
    lastBusyMs = busyMs;
    lastSampleMs = now;
    load = load + (busy - load) * 0.5f;
    if (lastFrame.looks > 0) { cost = lastFrame; known = true; }
    juce::String parts;
    for (int i = 0; i < RenderCost::partCount; ++i)
        parts << (i > 0 ? ", " : "") << RenderCost::partName(i) << " " << juce::String(cost.ms[(size_t)i], 1) << " ms";
    setTooltip("Preview load: the preview spends " + juce::String(juce::roundToInt(load * 100.0f))
               + "% of its time rendering right now (nothing renders while the song is stopped and nothing changes)."
               + " It draws up to " + juce::String(framesPerSecond) + " frames a second: more, up to 60, the lighter the look"
                 " or the lower the Preview quality."
               + (known ? " Last frame at " + juce::String(juce::roundToInt(quality * 100.0f)) + "% quality: "
                              + juce::String(cost.totalMs(), 1) + " ms (" + parts + "). Click to open the heaviest part."
                        : juce::String()));
    if (std::abs(load - paintedLoad) > 0.02f) repaint();
}

void RenderCostMeter::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(0.0f, 6.0f);
    paintedLoad = load;
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::Type::overline().withHeight(9.0f));
    g.drawText("LOAD", area.removeFromLeft(34.0f), juce::Justification::centredLeft, false);
    auto bar = area.withSizeKeepingCentre(area.getWidth(), 4.0f);
    g.setColour(LyricTheme::border);
    g.fillRoundedRectangle(bar, 2.0f);
    // Calm while there is room; amber, then red, as the preview runs out of time.
    const auto colour = load < 0.5f ? LyricTheme::muted : load < 0.85f ? LyricTheme::warning : LyricTheme::record;
    g.setColour(colour.withAlpha(0.9f));
    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, load)), 2.0f);
}

void RenderCostMeter::mouseUp(const juce::MouseEvent&)
{
    if (known && onShowPart) onShowPart(cost.heaviest());
}

// --- Timing -----------------------------------------------------------------------------

void LyricVSTAudioProcessorEditor::recordTimingTap(double time)
{
    auto& manager = processor.getLyricManager();
    const int idx = manager.getFirstUnassignedIndex();
    if (idx < 0) return;
    manager.updateTiming(idx, time);
    timeline.refreshEvents();
    timeline.selectEvent(idx);
    lyricEditor.selectRow(idx, false);
    statusLabel.setText("Recorded line " + juce::String(idx + 1) + " of " + juce::String(manager.getNumEvents()),
                        juce::dontSendNotification);
    repaint();
}

void LyricVSTAudioProcessorEditor::confirmClearTiming()
{
    juce::NativeMessageBox::showOkCancelBox(
        juce::AlertWindow::WarningIcon, "Clear All Timing?",
        "This will remove the timing assignments for all lines.\nThe lyrics themselves will not be deleted.",
        this,
        juce::ModalCallbackFunction::create([safeThis = juce::Component::SafePointer<LyricVSTAudioProcessorEditor>(this)](int result)
        {
            if (result == 1 && safeThis != nullptr)
            {
                safeThis->processor.getLyricManager().clearAllTiming();
                safeThis->timeline.refreshEvents();
                safeThis->lyricEditor.rebuild();
                safeThis->statusLabel.setText("All timing cleared", juce::dontSendNotification);
            }
        }));
}

// --- Frame format and safe areas ----------------------------------------------------------------

void SafeAreaOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto safe = FrameFormats::safeArea(format);
    const juce::Rectangle<float> inner(bounds.getX() + safe.getX() * bounds.getWidth(), bounds.getY() + safe.getY() * bounds.getHeight(),
                                       safe.getWidth() * bounds.getWidth(), safe.getHeight() * bounds.getHeight());
    juce::Path outside;
    outside.addRectangle(bounds);
    outside.addRectangle(inner);
    outside.setUsingNonZeroWinding(false);
    g.setColour(juce::Colours::black.withAlpha(0.32f));
    g.fillPath(outside);
    juce::Path border;
    border.addRectangle(inner);
    const float dashes[] { 5.0f, 4.0f };
    juce::Path dashed;
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, border, dashes, 2);
    g.setColour(LyricTheme::warning.withAlpha(0.8f));
    g.fillPath(dashed);
    g.setFont(LyricTheme::ui(10.0f, true));
    g.drawText(FrameFormats::safeAreaName(format).toUpperCase(), inner.reduced(6.0f, 4.0f).removeFromTop(14.0f),
               juce::Justification::topLeft, true);
}

FrameFormat LyricVSTAudioProcessorEditor::frameFormat() const
{
    return FrameFormats::fromIndex((int)processor.getAPVTS().state.getProperty("frame_format", 0));
}

bool LyricVSTAudioProcessorEditor::showSafeAreas() const
{
    return (bool)processor.getAPVTS().state.getProperty("safe_areas", false);
}

void LyricVSTAudioProcessorEditor::showFormatMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    menu.addSectionHeader("Frame");
    for (int i = 0; i < FrameFormats::count; ++i)
        menu.addItem(1 + i, FrameFormats::description(FrameFormats::fromIndex(i)), true, frameFormat() == FrameFormats::fromIndex(i));
    menu.addSeparator();
    menu.addItem(10, "Show safe areas", true, showSafeAreas());
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&formatButton), [safe](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& state = safe->processor.getAPVTS().state;
        if (choice >= 1 && choice <= FrameFormats::count)
        {
            state.setProperty("frame_format", choice - 1, nullptr);
            safe->formatButton.setButtonText(FrameFormats::shortName(safe->frameFormat()));
            safe->exportPanel.setFrameFormat(safe->frameFormat(), true);
            safe->hoverHelp.showNotice(juce::String("Frame: ") + FrameFormats::description(safe->frameFormat())
                                       + ". Export sizes follow it; type is sized to the shorter side.");
        }
        else if (choice == 10)
            state.setProperty("safe_areas", !safe->showSafeAreas(), nullptr);
        safe->processor.projectSettingChanged();
        safe->resized();
        safe->repaint();
    });
}

void LyricVSTAudioProcessorEditor::updateExportChecklist()
{
    std::vector<ExportPanel::ChecklistItem> items;
    const auto& events = processor.getLyricManager().getEvents();
    int timed = 0, hard = 0;
    double end = 0.0;
    for (const auto& event : events)
    {
        if (event.startTime < 0.0) continue;
        ++timed;
        hard += isHardToRead(event) ? 1 : 0;
        end = juce::jmax(end, event.startTime + (event.duration > 0.0 ? event.duration : 2.0));
    }
    using Level = ExportPanel::ChecklistItem::Level;
    if constexpr (Edition::audioLab)
    {
        // No lyrics: the video is the visualizers, so one has to be on.
        if (PresetBlend::showsVisualizers(processor.getCurrentLook()))
            items.push_back({ "A visualizer is on", Level::ok });
        else
            items.push_back({ "No visualizer is on: the video would only show the background", Level::warning });
        end = 0.0;
    }
    else if (events.empty()) items.push_back({ "The script is empty: add lyrics first", Level::warning });
    else if (timed < (int)events.size())
        items.push_back({ juce::String((int)events.size() - timed) + " of " + juce::String((int)events.size())
                          + " lines are not timed and will not appear", Level::warning });
    else items.push_back({ "All " + juce::String(timed) + " lines are timed", Level::ok });
    if (hard > 0) items.push_back({ juce::String(hard) + (hard == 1 ? " line goes" : " lines go")
                                    + " by too fast to read (marked ! in the script)", Level::warning });
    else if (timed > 0) items.push_back({ "Every line stays on screen long enough to read", Level::ok });

    const auto settings = exportPanel.getSettings();
    items.push_back({ juce::String(FrameFormats::description(frameFormat())) + " at " + juce::String(settings.width) + " x "
                      + juce::String(settings.height) + ", " + VideoExporter::rateName(settings.fps) + " fps", Level::info });
    if (end > 0.0)
    {
        const int seconds = juce::roundToInt(end);
        items.push_back({ "The lyrics end at " + juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2)
                          + ": bounce at least that far (about " + juce::String(juce::roundToInt(end * settings.fps)) + " frames)",
                          Level::info });
    }
    // Render estimate from the preview's own frames, scaled to the export size.
    const auto cost = lyricPreview.getLastCost();
    const float quality = juce::jmax(0.05f, lyricPreview.getRenderScale());
    const double previewPixels = (double)lyricPreview.getWidth() * quality * (double)lyricPreview.getHeight() * quality;
    if (cost.looks > 0 && previewPixels > 1000.0)
    {
        const double frameMs = cost.totalMs() * ((double)settings.width * settings.height / previewPixels);
        const double threadGain = juce::jmax(1.0, (double)settings.renderThreads / 4.0);
        const double realTime = frameMs / threadGain * settings.fps / 1000.0;
        items.push_back({ "Estimated render: about " + juce::String(realTime < 1.0 ? juce::String(realTime, 1) : juce::String(juce::roundToInt(realTime)))
                          + "x the song's length" + (realTime > 3.0 ? " (a heavy look: lower the size or frame rate to speed up)" : ""),
                          realTime > 3.0 ? Level::warning : Level::info });
    }
    if (PresetBlend::usesTransparency(processor.getCurrentLook()))
        items.push_back({ VideoExporter::alphaEncoderAvailable()
                              ? "Transparent background: a MOV with alpha (" + VideoExporter::alphaFormatName()
                                    + ") for your video editor; MP4 cannot carry transparency"
                              : juce::String("Transparent background cannot be exported: the ffmpeg program installed with "
                                             + juce::String(Edition::productName) + " is missing"),
                          VideoExporter::alphaEncoderAvailable() ? Level::info : Level::warning });
    const auto bank = processor.getBlendBank();
    if (bank->slots.size() >= 2)
        items.push_back({ processor.getLyricManager().isFollowingBlendLane()
                              ? juce::String("Blend follows the lane drawn on the timeline")
                              : juce::String("Blend follows your DAW's automation: write it before bouncing"), Level::info });
    if (auto* app = processor.getAppHost())
    {
        if (app->hasAudio())
            items.push_back({ "The video covers the whole song: " + app->getAudioFile().getFileName(), Level::ok });
        else
            items.push_back({ "Add the song first: drop an audio file on the timeline's audio track", Level::warning });
    }
    else
        items.push_back({ "Then bounce the song offline in your DAW: the video renders during the bounce", Level::info });
    exportPanel.setChecklist(std::move(items));
}

// --- Quick start and tips ------------------------------------------------------------------

void LyricVSTAudioProcessorEditor::setQuickStartOpen(bool open)
{
    showQuickStart = open;
    if (open)
    {
        if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) compactDesignPage = true;
        quickStart.refresh();
        quickStartViewport.setViewPosition(0, 0);
    }
    resized();
    repaint();
}

void LyricVSTAudioProcessorEditor::showCombinationTips()
{
    lastTipMs = juce::Time::getMillisecondCounterHiRes();
    auto& state = processor.getAPVTS().state;
    auto shown = juce::StringArray::fromTokens(state.getProperty("tips_shown").toString(), ",", "");
    bool timed = false;
    for (const auto& event : processor.getLyricManager().getEvents()) timed = timed || event.startTime >= 0.0;
    for (const auto& [key, text] : LookAdvice::firstUseTips([this](const juce::String& id) { return inspector.valueOf(id); }, timed))
        if (!shown.contains(key))
        {
            shown.add(key);
            state.setProperty("tips_shown", shown.joinIntoString(","), nullptr);
            hoverHelp.showNotice("Tip: " + text);
            lastTipMs += 7000.0; // One tip at a time.
            return;
        }
}

// --- Colour picker and LUT -------------------------------------------------------------------

std::pair<juce::Rectangle<int>, juce::Rectangle<int>> LyricVSTAudioProcessorEditor::colourPickerAreas() const
{
    const auto regions = makeEditorRegions(getLocalBounds(), compactDesignPage);
    auto rail = !regions.lookPanel.isEmpty() ? regions.lookPanel : regions.scriptPanel;
    const int width = juce::jmax(300, rail.getWidth());
    auto panel = juce::Rectangle<int>(rail.getRight() - width, rail.getY(), width, 460);
    if (panel.getX() < 8) panel.setX(8);
    return { panel, regions.stage };
}

void LyricVSTAudioProcessorEditor::openColourPicker(const ColourSpec& spec)
{
    setTimingArmed(false);
    const auto [panel, clear] = colourPickerAreas();
    colourPicker = std::make_unique<ColourPickerOverlay>(processor.getAPVTS(), spec, panel, clear,
        [this](const juce::String& id) { return processor.getLayerValue(id); });
    colourPicker->onWrite = [this](const juce::String& id, float value) { processor.setLayerValue(id, value); };
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    colourPicker->onClose = [safe]
    {
        // Deleted after the click that closed it has finished.
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr) return;
            safe->colourPicker.reset();
            safe->grabKeyboardFocus();
        });
    };
    addAndMakeVisible(*colourPicker);
    colourPicker->setBounds(getLocalBounds());
    colourPicker->toFront(true);
    colourPicker->grabKeyboardFocus();
}

void LyricVSTAudioProcessorEditor::chooseLut()
{
    lutChooser = std::make_unique<juce::FileChooser>("Load a .cube LUT",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.cube");
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    lutChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe == nullptr || !file.existsAsFile()) return;
            const auto error = safe->processor.setLutPath(file.getFullPathName());
            safe->hoverHelp.showNotice(error.isEmpty() ? "Loaded LUT " + file.getFileNameWithoutExtension()
                                                         + ": set its strength on the Color grade page"
                                                       : "Could not load that LUT: " + error);
        });
}

// --- The app ---------------------------------------------------------------------

void LyricVSTAudioProcessorEditor::openExportPanel()
{
    if (!showExportPanel && exportButton.onClick) exportButton.onClick();
}

bool LyricVSTAudioProcessorEditor::stepFrames(int frames)
{
    auto* app = processor.getAppHost();
    if (app == nullptr || !app->hasAudio() || app->isRenderingExport()) return false;
    if (app->isPlaying()) app->setPlaying(false);
    // From the frame the playhead is on, to the frame `frames` away: the
    // frames the video will have, so a step shows exactly the next one. A
    // position a hair before a frame's start (a hundredth of a frame: a
    // position rounded to whole samples) counts as that frame.
    const double fps = (double)exportPanel.getFrameRate();
    const double frame = std::floor(app->getPlayPosition() * fps + 0.01) + (double)frames;
    app->setPlayPosition(juce::jlimit(0.0, app->getAudioLength(), frame / fps));
    return true;
}

void LyricVSTAudioProcessorEditor::setTransportVisible(bool visible)
{
    const bool app = visible && processor.getAppHost() != nullptr;
    for (auto* control : std::initializer_list<juce::Component*> { &transportPlayButton, &transportTimeLabel, &tempoLabel, &tempoEditor })
        control->setVisible(app);
    if (monitorVolume != nullptr) monitorVolume->setVisible(app);
}

void LyricVSTAudioProcessorEditor::updateTransportDisplay()
{
    auto* app = processor.getAppHost();
    if (app == nullptr) return;
    const bool playing = app->isPlaying();
    const auto label = !app->hasAudio() ? "Add song" : playing ? "Pause" : "Play";
    if (transportPlayButton.getButtonText() != label)
    {
        // Add song is wider than Play and Pause: lay the stage bar out again.
        const bool widthChanges = transportPlayButton.getButtonText() == "Add song" || juce::String(label) == "Add song";
        transportPlayButton.setButtonText(label);
        transportPlayButton.getProperties().set("icon", !app->hasAudio() ? "music" : playing ? "pause" : "play");
        transportPlayButton.repaint();
        if (widthChanges) resized();
    }
    transportPlayButton.setEnabled(!app->isRenderingExport());
    const auto clock = [](double seconds, bool tenths)
    {
        seconds = juce::jmax(0.0, seconds);
        const int whole = (int)seconds;
        auto text = juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
        if (tenths) text << "." << (int)((seconds - whole) * 10.0);
        return text;
    };
    const auto time = app->hasAudio() ? clock(app->getPlayPosition(), true) + "  /  " + clock(app->getAudioLength(), false)
                                      : juce::String("No song yet");
    if (transportTimeLabel.getText() != time) transportTimeLabel.setText(time, juce::dontSendNotification);
    if (monitorVolume != nullptr) monitorVolume->refresh();
    updateTempo();
}

void LyricVSTAudioProcessorEditor::updateTempo()
{
    auto* app = processor.getAppHost();
    if (app == nullptr || !Edition::lyrics) return;
    const auto bpmText = [](double bpm) { return juce::String(bpm, 2).trimCharactersAtEnd("0").trimCharactersAtEnd("."); };
    const bool detecting = app->isDetectingTempo();
    if (detecting && !wasDetectingTempo) hoverHelp.showNotice("Finding the song's tempo...");
    wasDetectingTempo = detecting;
    // The field shows the tempo (found, or loaded with a project), unless it is being typed in.
    const double tempo = app->getTempo();
    if (tempo != shownTempo && !tempoEditor.hasKeyboardFocus(true))
    {
        shownTempo = tempo;
        tempoEditor.setText(tempo > 0.0 ? bpmText(tempo) : juce::String(), false);
    }
    const int detections = app->getTempoDetections();
    if (detections == seenTempoDetections) return;
    seenTempoDetections = detections;
    if (app->lastTempoDetectionFound())
        hoverHelp.showNotice("Found the song's tempo: " + bpmText(tempo) + " BPM. The timeline shows its beats; "
                             + juce::String(juce::KeyPress('u', juce::ModifierKeys::commandModifier, 0).getTextDescriptionWithIcons())
                             + " quantizes the selected lines to them");
    else
        hoverHelp.showNotice("Could not find a steady beat in the song: type its BPM beside the timeline");
}

bool LyricVSTAudioProcessorEditor::timingKeysReachEditor() const
{
    // Timing shortcuts are intentionally scoped to an explicit timing mode.
    // This prevents changing a menu/slider with an arrow key from recording a
    // line by accident.
    auto* focusedComponent = juce::Component::getCurrentlyFocusedComponent();
    bool reach = focusedComponent != nullptr
        && (focusedComponent == this || isParentOf(focusedComponent))
        && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyModifierKeyDown()
        && !showExportPanel && (presetOverlay == nullptr || !presetOverlay->isVisible());
    for (auto* component = focusedComponent; reach && component != nullptr && component != this;
         component = component->getParentComponent())
    {
        if (dynamic_cast<juce::TextEditor*>(component) != nullptr
            || dynamic_cast<juce::ComboBox*>(component) != nullptr
            || dynamic_cast<juce::Slider*>(component) != nullptr)
            reach = false;
    }
    return reach;
}

bool LyricVSTAudioProcessorEditor::keyStateChanged(bool isKeyDown)
{
    // A timing tap, recorded the moment the Down arrow goes down, at the
    // transport's time then. Polled from the 15 Hz timer alone, every tap
    // landed up to 67 ms late, and one released between two ticks was lost.
    // (Called for the focused component and then its parents, so also while
    // the script or the timeline has the focus.)
    const bool isDownNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::downKey);
    if (isKeyDown && isDownNow && !wasDownArrowDown && timingModeActive && timingKeysReachEditor()
        && !processor.getLyricManager().getEvents().empty())
        if (auto* playHead = processor.getPlayHead())
            if (const auto position = playHead->getPosition(); position.hasValue() && position->getIsPlaying())
                if (const auto seconds = position->getTimeInSeconds(); seconds.hasValue())
                {
                    wasDownArrowDown = true; // (The timer does not record this press again.)
                    recordTimingTap(*seconds);
                }
    if (!isDownNow) wasDownArrowDown = false;
    return juce::AudioProcessorEditor::keyStateChanged(isKeyDown);
}

bool LyricVSTAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (Edition::lyrics && key == juce::KeyPress('u', juce::ModifierKeys::commandModifier, 0))
    {
        quantizeCues();
        return true;
    }
    return juce::AudioProcessorEditor::keyPressed(key);
}

bool LyricVSTAudioProcessorEditor::quantizeCues()
{
    if (!Edition::lyrics) return false;
    const auto grid = processor.getBeatGrid();
    if (!grid.isValid())
    {
        hoverHelp.showNotice(processor.getAppHost() != nullptr
                                 ? "Quantize needs the song's tempo: add a song (its tempo is found) or type its BPM beside the timeline"
                                 : "Quantize needs your DAW's tempo: play or move its playhead so LVM hears the project's tempo");
        return false;
    }
    auto& lyrics = processor.getLyricManager();
    const auto& events = lyrics.getEvents();
    std::vector<int> lines;
    for (const int row : lyricEditor.getSelectedRows())
        if (row >= 0 && row < (int)events.size() && events[(size_t)row].startTime >= 0.0) lines.push_back(row);
    const bool all = lines.empty();
    if (all)
        for (int i = 0; i < (int)events.size(); ++i)
            if (events[(size_t)i].startTime >= 0.0) lines.push_back(i);
    if (lines.empty())
    {
        hoverHelp.showNotice("Quantize: no line is timed yet");
        return false;
    }
    const juce::String which = all ? "every timed line" : lines.size() == 1 ? "the selected line" : "the selected lines";
    double step = 1.0;
    int kept = 0;
    const int moved = lyrics.quantize(lines, grid, &step, &kept);
    timeline.refreshEvents();
    // Lines closer than a beat go to the nearest half, quarter... beat, so
    // that none lands on another (the earlier would never show).
    const juce::String grain = step >= 1.0 ? juce::String() : step >= 0.5 ? "half " : step >= 0.25 ? "quarter " : step >= 0.125 ? "eighth " : "sixteenth ";
    const juce::String keptNote = kept == 0 ? juce::String()
        : ", " + juce::String(kept) + (kept == 1 ? " line kept its time" : " lines kept their times") + " (too close to the next)";
    hoverHelp.showNotice(moved == 0 ? "Quantize: " + which + (lines.size() == 1 ? " is" : " are") + " on the beat already" + keptNote
                                    : "Quantized " + juce::String(moved) + (moved == 1 ? " line" : " lines") + " of " + which
                                          + " to the " + (processor.getAppHost() != nullptr ? "song's" : "project's")
                                          + " " + grain + "beat" + keptNote + " (Undo puts them back)");
    return moved > 0;
}

void LyricVSTAudioProcessorEditor::applyTempo()
{
    auto* app = processor.getAppHost();
    if (app == nullptr) return;
    const double bpm = tempoEditor.getText().trim().getDoubleValue();
    app->setTempo(bpm);
    const double applied = app->getTempo();
    tempoEditor.setText(applied > 0.0 ? juce::String(applied, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String(), false);
}

bool LyricVSTAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    auto* app = processor.getAppHost();
    for (const auto& file : files)
    {
        // Look files (both); projects (the app opens them, a DAW's plug-in
        // imports their snapshots); songs (the app).
        if (juce::File(file).hasFileExtension(LookLibrary::lookExtension) || AppProject::isProjectFile(juce::File(file))) return true;
        if (app != nullptr && app->canLoadAudioFile(file)) return true;
    }
    return false;
}

void LyricVSTAudioProcessorEditor::fileDragEnter(const juce::StringArray& files, int, int)
{
    if (auto* app = processor.getAppHost())
        for (const auto& file : files)
            if (app->canLoadAudioFile(file)) { timeline.setAudioDropHighlight(true); return; }
}

void LyricVSTAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    timeline.setAudioDropHighlight(false);
}

void LyricVSTAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
    timeline.setAudioDropHighlight(false);
    juce::Array<juce::File> looks;
    for (const auto& file : files)
        if (juce::File(file).hasFileExtension(LookLibrary::lookExtension)) looks.add(juce::File(file));
    if (!looks.isEmpty())
    {
        hoverHelp.showNotice(LookLibrary::importLookFiles(looks, presetManager));
        return;
    }
    auto* app = processor.getAppHost();
    if (app == nullptr)
    {
        for (const auto& file : files)
            if (AppProject::isProjectFile(juce::File(file))) { importProjectSnapshots(juce::File(file)); return; }
        return;
    }
    for (const auto& file : files)
    {
        if (app->isProjectFile(file)) { app->openProject(juce::File(file)); return; }
        if (app->canLoadAudioFile(file))
        {
            if (app->loadAudioFile(juce::File(file)))
                hoverHelp.showNotice("Using " + juce::File(file).getFileName() + ": press Space to play");
            return;
        }
    }
}
