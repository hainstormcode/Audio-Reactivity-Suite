#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FrameRenderer.h"
#include "Transparency.h"
#include "AboutNotices.h"
#include "LyricTextEditor.h"
#include "AppProject.h"

namespace
{
constexpr int toolbarHeight = 64;
constexpr int blendBarHeight = 48;
constexpr int footerHeight = 34;
constexpr int cardHeaderHeight = 42;
constexpr int outerMargin = 14;
constexpr int panelGap = 12;

struct EditorRegions
{
    juce::Rectangle<int> toolbar;
    juce::Rectangle<int> footer;
    juce::Rectangle<int> scriptCard;
    juce::Rectangle<int> previewCard;
    juce::Rectangle<int> inspectorCard;
    juce::Rectangle<int> timelineCard;
    bool compact = false;
};

EditorRegions makeEditorRegions(juce::Rectangle<int> bounds, bool showDesign = false)
{
    EditorRegions regions;
    if constexpr (Edition::audioLab)
    {
        // No script or timeline: the preview, and Design beside it.
        juce::ignoreUnused(showDesign);
        regions.toolbar = bounds.removeFromTop(toolbarHeight);
        bounds.removeFromTop(blendBarHeight);
        regions.footer = bounds.removeFromBottom(footerHeight);
        auto body = bounds.reduced(outerMargin, 11);
        if (AppMode::isStandalone())
        {
            // The app: a timeline under the preview, with the Blend lane and the song.
            regions.timelineCard = body.removeFromBottom(juce::jlimit(150, 220, (int)std::lround(body.getHeight() * 0.27)));
            body.removeFromBottom(panelGap);
        }
        regions.inspectorCard = body.removeFromRight(juce::jlimit(270, 340, (int)std::lround(body.getWidth() * 0.27)));
        body.removeFromRight(panelGap);
        regions.previewCard = body;
        return regions;
    }
    regions.compact = bounds.getWidth() < 1100;
    regions.toolbar = bounds.removeFromTop(toolbarHeight);
    bounds.removeFromTop(blendBarHeight);
    regions.footer = bounds.removeFromBottom(footerHeight);

    auto body = bounds.reduced(outerMargin, 11);
    // Room for the section band and cues (in the app, also the Blend lane).
    // The app adds the song's audio track under the lanes.
    const int timelineHeight = AppMode::isStandalone() ? juce::jlimit(190, 290, (int)std::lround(body.getHeight() * 0.34))
                                                       : juce::jlimit(150, 236, (int)std::lround(body.getHeight() * 0.29));
    regions.timelineCard = body.removeFromBottom(timelineHeight);
    body.removeFromBottom(panelGap);

    const int usableWidth = body.getWidth() - panelGap * 2;
    const int scriptWidth = regions.compact ? 264
        : juce::jlimit(226, 292, (int)std::lround(usableWidth * 0.225));
    const int inspectorWidth = juce::jlimit(244, 306, (int)std::lround(usableWidth * 0.235));

    const auto rail = body.removeFromLeft(scriptWidth);
    body.removeFromLeft(panelGap);
    if (regions.compact)
    {
        if (showDesign) regions.inspectorCard = rail;
        else regions.scriptCard = rail;
    }
    else
    {
        regions.scriptCard = rail;
        regions.inspectorCard = body.removeFromRight(inspectorWidth);
        body.removeFromRight(panelGap);
    }
    regions.previewCard = body;
    return regions;
}

juce::Rectangle<int> cardContent(juce::Rectangle<int> card, int sidePadding = 8)
{
    card.removeFromTop(cardHeaderHeight);
    return card.reduced(sidePadding, 7);
}

juce::Rectangle<int> fitSixteenByNine(juce::Rectangle<int> area)
{
    if (area.isEmpty())
        return {};

    constexpr double aspect = 16.0 / 9.0;
    int width = area.getWidth();
    int height = (int)std::floor((double)width / aspect);
    if (height > area.getHeight())
    {
        height = area.getHeight();
        width = (int)std::floor((double)height * aspect);
    }
    width = juce::jmax(2, width & ~1);
    height = juce::jmax(2, height & ~1);
    return juce::Rectangle<int>(width, height).withCentre(area.getCentre());
}

void drawCard(juce::Graphics& g, juce::Rectangle<int> card)
{
    if (card.isEmpty()) return;
    g.setColour(LyricTheme::panel);
    g.fillRoundedRectangle(card.toFloat(), 9.0f);
    g.setColour(LyricTheme::borderSoft);
    g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 9.0f, 1.0f);
    g.setColour(LyricTheme::borderSoft.withAlpha(0.9f));
    g.drawLine((float)card.getX() + 1.0f, (float)card.getY() + cardHeaderHeight,
               (float)card.getRight() - 1.0f, (float)card.getY() + cardHeaderHeight, 1.0f);
}

void drawSectionTitle(juce::Graphics& g, juce::Rectangle<int> card,
                      const juce::String& title, const juce::String& detail = {},
                      int reservedRight = 0)
{
    auto header = card.withHeight(cardHeaderHeight).reduced(12, 0);
    g.setColour(LyricTheme::text);
    const juce::Font titleFont(juce::FontOptions(12.5f, juce::Font::bold));
    g.setFont(titleFont);
    const int titleWidth = juce::jmax(140, juce::GlyphArrangement::getStringWidthInt(titleFont, title) + 12);
    g.drawText(title, header.removeFromLeft(titleWidth), juce::Justification::centredLeft, true);
    if (detail.isNotEmpty())
    {
        header.removeFromRight(juce::jmin(reservedRight, header.getWidth()));
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(11.0f));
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

        auto label = segment.removeFromLeft(34);
        g.setColour(LyricTheme::subtle);
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(labels[i], label, juce::Justification::centredLeft, false);

        auto meter = segment.reduced(0, segment.getHeight() / 2 - 2).toFloat();
        g.setColour(LyricTheme::border);
        g.fillRoundedRectangle(meter, 2.0f);
        g.setColour((transportRunning ? LyricTheme::accent : LyricTheme::subtle).withAlpha(0.9f));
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
    };
    timeline.onEventMenu = [this](int idx) { lyricEditor.showLineMenu(idx); };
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
    // The quick macros in the toolbar edit like the Design panel's controls.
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
    exportButton.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
    exportButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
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
    fullscreenButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    fullscreenButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    fullscreenButton.onClick = [this]
    {
        previewFullscreen = !previewFullscreen;
        fullscreenButton.setButtonText(previewFullscreen ? "Exit focus" : "Focus");
        resized();
        repaint();
    };

    // Toolbar: Project (projects' snapshots, looks, banks, the demo) and
    // Looks (the library of single looks: browse, apply, save).
    for (auto* button : { &projectButton, &looksButton })
    {
        addAndMakeVisible(button);
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.3f));
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        button->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
    }
    projectButton.setTooltip(AppMode::pick("Project: import every snapshot of a project at once, save this one as a project file, import looks, share your library as a preset bank, or start the Newcomer Demo.",
                                           "Project: open a recent save, import every snapshot of another project at once, import looks, share your library as a preset bank, or start the Newcomer Demo."));
    projectButton.onClick = [this] { showProjectMenu(); };
    looksButton.setTooltip("Looks: browse the library with a preview of each look, apply one to the snapshot you are editing, or save yours.");
    looksButton.onClick = [this] { openLooksLibrary(false); };

    addAndMakeVisible(controlSearch);
    controlSearch.setTextToShowWhenEmpty("Search controls...", LyricTheme::muted);
    controlSearch.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
    controlSearch.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
    controlSearch.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    controlSearch.setColour(juce::TextEditor::textColourId, LyricTheme::text);
    controlSearch.setFont(juce::FontOptions(13.0f));
    controlSearch.setIndents(10, 0);
    controlSearch.setJustification(juce::Justification::centredLeft);
    controlSearch.setTitle("Search controls");
    controlSearch.setTooltip("Type a control's name (glow, blur, colour...) to find it on any Design page");
    controlSearch.onTextChange = [this]
    {
        // Results show on the look stack in the right rail.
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
        { "Make it yours", "The three quickest changes: how big, what colour, how lively.",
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
    aboutButton.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    aboutButton.setColour(juce::TextButton::textColourOffId, LyricTheme::subtle);
    aboutButton.setTooltip("Version, third-party notices and the licence agreement");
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
    statusLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    statusLabel.setFont(juce::FontOptions(11.5f));

    // Preview quality slider (top right)
    addAndMakeVisible(previewQualityLabel);
    previewQualityLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    previewQualityLabel.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    previewQualityLabel.setJustificationType(juce::Justification::centredRight);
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
    autoQualityButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    autoQualityButton.setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.3f));
    autoQualityButton.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
    autoQualityButton.setColour(juce::TextButton::textColourOnId, LyricTheme::text);
    autoQualityButton.setTooltip("Auto quality: the preview drops to a light draft while you drag a control or scrub, and returns to your quality when you stop.");
    autoQualityButton.onClick = [this]
    {
        processor.getAPVTS().state.setProperty("auto_quality", autoQualityButton.getToggleState(), nullptr);
        updatePreviewQuality();
    };
    addAndMakeVisible(safeArea);
    addAndMakeVisible(formatButton);
    formatButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    formatButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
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
    clearTimingButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    clearTimingButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    clearTimingButton.setTooltip(AppMode::pick("Remove the timing of every line (the lyrics stay). Host undo puts it back.",
                                               "Remove the timing of every line (the lyrics stay). Undo puts it back."));
    clearTimingButton.onClick = [this] { confirmClearTiming(); };

    addAndMakeVisible(timingModeButton);
    timingModeButton.setClickingTogglesState(true);
    timingModeButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    timingModeButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    timingModeButton.setColour(juce::TextButton::buttonOnColourId, LyricTheme::danger);
    timingModeButton.setColour(juce::TextButton::textColourOnId, LyricTheme::canvas);
    timingModeButton.setTooltip("Arm the Down Arrow key for recording lyric timing");
    timingModeButton.onClick = [this]
    {
        setTimingArmed(timingModeButton.getToggleState());
        if (timingModeActive)
        {
            grabKeyboardFocus();
            statusLabel.setText(AppMode::pick("Timing armed  /  Play the DAW and tap Down Arrow for each line",
                                              "Timing armed  /  Press Space to play and tap Down Arrow for each line"),
                                juce::dontSendNotification);
        }
    };

    auto configureTimelineTool = [this](juce::TextButton& button, const juce::String& tooltip)
    {
        addAndMakeVisible(button);
        button.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button.setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        button.setTooltip(tooltip);
    };
    configureTimelineTool(timelineZoomOutButton, "Zoom timeline out");
    configureTimelineTool(timelineFitButton, "Fit all timed lyrics in the timeline");
    configureTimelineTool(timelineZoomInButton, "Zoom timeline in");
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
        transportPlayButton.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
        transportPlayButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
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
        transportTimeLabel.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        transportTimeLabel.setTitle("Playhead time");
        addAndMakeVisible(tempoLabel);
        tempoLabel.setText("BPM", juce::dontSendNotification);
        tempoLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
        tempoLabel.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        tempoLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(tempoEditor);
        tempoEditor.setTitle("Tempo in beats per minute");
        tempoEditor.setTooltip("The song's tempo, for beat effects. Empty: beat effects assume 120 BPM.");
        tempoEditor.setInputRestrictions(6, "0123456789.");
        tempoEditor.setTextToShowWhenEmpty("none", LyricTheme::subtle);
        tempoEditor.setJustification(juce::Justification::centred);
        tempoEditor.setFont(juce::FontOptions(12.0f));
        tempoEditor.setColour(juce::TextEditor::textColourId, LyricTheme::text);
        tempoEditor.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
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
        tab->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        tab->setColour(juce::TextButton::buttonOnColourId, LyricTheme::elevated);
        tab->setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        tab->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
    }
    scriptTabButton.onClick = [this] { compactDesignPage = false; resized(); repaint(); };
    designTabButton.onClick = [this] { compactDesignPage = true; resized(); repaint(); };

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
    // Only on an empty project, with nothing else open over the editor.
    if (!allowed || !processor.getLyricManager().getEvents().empty() || processor.isExporting()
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
                nameEditor.setFont(juce::FontOptions(14.0f));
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
                presetNameLabel.setFont(juce::FontOptions(22.0f, juce::Font::bold));
                presetNameLabel.setBorderSize(juce::BorderSize<int>(0));
                addAndMakeVisible(presetSourceLabel);
                presetSourceLabel.setColour(juce::Label::textColourId, LyricTheme::accent);
                presetSourceLabel.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                presetSourceLabel.setBorderSize(juce::BorderSize<int>(0));
                addAndMakeVisible(createdLabel);
                createdLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
                createdLabel.setFont(juce::FontOptions(11.5f));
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
                g.fillRoundedRectangle((float)rowBounds.getX() + 1.0f, (float)rowBounds.getY() + 9.0f, 2.0f,
                                       (float)rowBounds.getHeight() - 18.0f, 1.0f);
            }
            g.setColour(item.isHeader ? LyricTheme::subtle : rowIsSelected ? LyricTheme::text : LyricTheme::muted);
            g.setFont(item.isHeader ? juce::Font(juce::FontOptions(10.0f, juce::Font::bold))
                                    : juce::Font(juce::FontOptions(12.5f)));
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
            g.setFont(juce::FontOptions(23.0f, juce::Font::bold));
            g.drawText(saveMode ? "Save your look" : "Looks", panel.getX() + 26, panel.getY() + 20,
                       panel.getWidth() - 130, 31, juce::Justification::centredLeft);
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(12.5f));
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
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText("LOOK NAME", detail.withHeight(16), juce::Justification::centredLeft);
                g.setFont(juce::FontOptions(11.5f));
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
                g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                g.drawText(saveMode ? "CURRENT LOOK  /  STILL PREVIEW" : "STILL PREVIEW",
                           previewBounds.withY(previewBounds.getBottom() + 10).withHeight(16), juce::Justification::centredLeft);
            }

            g.setColour(LyricTheme::subtle);
            g.setFont(juce::FontOptions(11.0f));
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
                const int showWidth = juce::GlyphArrangement::getStringWidthInt(juce::FontOptions(14.0f), showLookLabel()) + 34;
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

void LyricVSTAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas);

    if (previewFullscreen || showExportPanel)
        return;

    const auto regions = makeEditorRegions(getLocalBounds(), compactDesignPage);

    // Command bar
    g.setColour(LyricTheme::panel);
    g.fillRect(regions.toolbar);
    g.setColour(LyricTheme::borderSoft);
    g.drawHorizontalLine(regions.toolbar.getBottom() - 1, 0.0f, (float)getWidth());

    g.setColour(LyricTheme::text);
    g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
    g.drawText(Edition::title, 47, 11, 150, 22, juce::Justification::centredLeft, false);
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText("HAINSTORM", 47, 33, 150, 16,
               juce::Justification::centredLeft, false);
    g.setColour(LyricTheme::accent);
    const float heights[] = { 10.0f, 21.0f, 29.0f, 16.0f };
    for (int i = 0; i < 4; ++i)
        g.fillRoundedRectangle(17.0f + i * 5.5f, 32.0f - heights[i] * 0.5f,
                               3.0f, heights[i], 1.5f);

    drawCard(g, regions.scriptCard);
    drawCard(g, regions.previewCard);
    drawCard(g, regions.inspectorCard);
    drawCard(g, regions.timelineCard);

    if (timingModeActive)
    {
        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - timingGlowStartedMs) * 0.001;
        const float pulse = 0.5f + 0.5f * (float)std::sin(elapsed * juce::MathConstants<double>::twoPi / 2.4);
        const auto outline = regions.timelineCard.toFloat().reduced(0.5f);
        // A restrained, slowly breathing border; no flashing or moving shapes.
        for (int spread = 4; spread >= 1; --spread)
        {
            g.setColour(LyricTheme::danger.withAlpha((0.012f + pulse * 0.012f) * (5 - spread)));
            g.drawRoundedRectangle(outline.expanded((float)spread), 9.0f + spread, 1.5f);
        }
        g.setColour(LyricTheme::danger.withAlpha(0.30f + pulse * 0.24f));
        g.drawRoundedRectangle(outline, 9.0f, 1.3f);
    }

    const auto& events = processor.getLyricManager().getEvents();
    int timedCount = 0;
    for (const auto& event : events)
        if (event.startTime >= 0.0)
            ++timedCount;

    const auto lineDetail = events.empty() ? juce::String("EMPTY")
                                           : juce::String((int)events.size()) + " LINES";
    if (!regions.compact && !regions.scriptCard.isEmpty())
        drawSectionTitle(g, regions.scriptCard, "Script", lineDetail);

    juce::String stageDetail = transportPlaying ? "PLAYING  " : "STANDBY  ";
    const int totalSeconds = juce::jmax(0, (int)transportTime);
    stageDetail += juce::String(totalSeconds / 60) + ":"
                + juce::String(totalSeconds % 60).paddedLeft('0', 2);
    const juce::String previewTitle = transitionPreview >= 0 ? "Preview  /  transition " + juce::String(transitionPreview + 1) + " > " + juce::String(transitionPreview + 2)
        : juce::String("Preview");
    drawSectionTitle(g, regions.previewCard, previewTitle,
                     regions.previewCard.getWidth() >= 560 ? stageDetail : juce::String{},
                     regions.previewCard.getWidth() >= 640 ? 470 : 356);
    if (!regions.compact)
        drawSectionTitle(g, regions.inspectorCard, showQuickStart ? "Quick start" : "Design");
    if (!regions.timelineCard.isEmpty())
    {
        // The count of timed lines, right of the transport where it clears it.
        const auto detail = juce::String(timedCount) + " / " + juce::String((int)events.size()) + " TIMED";
        bool roomForDetail = Edition::lyrics;
        if (processor.getAppHost() != nullptr)
        {
            int transportRight = tempoEditor.getRight();
            if (monitorVolume != nullptr && monitorVolume->isVisible()) transportRight = monitorVolume->getRight();
            const int detailLeft = regions.timelineCard.getRight() - 12 - 358
                                 - juce::GlyphArrangement::getStringWidthInt(juce::FontOptions(11.0f), detail);
            roomForDetail = roomForDetail && detailLeft >= transportRight + 16;
        }
        drawSectionTitle(g, regions.timelineCard, "Timeline", roomForDetail ? detail : juce::String(), 358);
    }
    // Quiet status strip
    g.setColour(LyricTheme::panel);
    g.fillRect(regions.footer);
    g.setColour(LyricTheme::borderSoft);
    g.drawHorizontalLine(regions.footer.getY(), 0.0f, (float)getWidth());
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
    blendBar.setBounds(14, toolbarHeight + 6, getWidth() - 28, blendBarHeight - 10);
    scriptTabButton.setVisible(!previewFullscreen && !showExportPanel && regions.compact);
    designTabButton.setVisible(!previewFullscreen && !showExportPanel && regions.compact);

    if (previewFullscreen)
    {
        updatePreviewVisibility();
        fullscreenButton.setVisible(true);
        lyricPreview.setBounds(FrameFormats::fit(bounds.reduced(24, 54), frameFormat()));
        safeArea.setBounds(lyricPreview.getBounds());
        safeArea.setVisible(showSafeAreas());
        hoverHelp.setBounds(24, getHeight() - 50, getWidth() - 48, 44);
        fullscreenButton.setBounds(bounds.getWidth() - 112, 14, 96, 32);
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
        exportPanel.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        audioMeters.setVisible(false);
        timingModeButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
        timelineFitButton.setVisible(false);
        timelineZoomInButton.setVisible(false);
        setTransportVisible(false);
        return;
    }

    if (showExportPanel)
    {
        lyricPreview.setVisible(false);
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
        exportButton.setVisible(false);
        fullscreenButton.setVisible(false);
        clearTimingButton.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        audioMeters.setVisible(false);
        timingModeButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
        timelineFitButton.setVisible(false);
        timelineZoomInButton.setVisible(false);
        safeArea.setVisible(false);
        setTransportVisible(false);
        exportPanel.setVisible(true);
        exportPanel.setBounds(bounds);
        return;
    }

    updatePreviewVisibility();
    lyricEditor.setVisible(!regions.scriptCard.isEmpty());
    timeline.setVisible(true);
    const bool railQuickStart = showQuickStart;
    settingsViewport.setVisible(!regions.inspectorCard.isEmpty() && !railQuickStart);
    quickStartViewport.setVisible(!regions.inspectorCard.isEmpty() && railQuickStart);
    for (auto* button : { &projectButton, &looksButton, &autoQualityButton, &formatButton })
        button->setVisible(true);
    controlSearch.setVisible(true);
    statusLabel.setVisible(true);
    clearTimingButton.setVisible(true);
    exportButton.setVisible(true);
    fullscreenButton.setVisible(true);
    exportPanel.setVisible(false);
    previewQualitySlider.setVisible(true);
    previewQualityLabel.setVisible(true);
    audioMeters.setVisible(true);
    timingModeButton.setVisible(true);
    timelineZoomOutButton.setVisible(true);
    timelineFitButton.setVisible(true);
    timelineZoomInButton.setVisible(true);
    setTransportVisible(processor.getAppHost() != nullptr);
    if constexpr (Edition::audioLab)
    {
        for (auto* lyricOnly : std::initializer_list<juce::Component*> { &lyricEditor, &statusLabel, &clearTimingButton, &timingModeButton })
            lyricOnly->setVisible(false);
        // The app keeps a timeline for the Blend lane and the song.
        if (!AppMode::isStandalone())
            for (auto* timelineOnly : std::initializer_list<juce::Component*> { &timeline, &timelineZoomOutButton,
                                                                                &timelineFitButton, &timelineZoomInButton })
                timelineOnly->setVisible(false);
    }

    auto toolbar = regions.toolbar.reduced(14, 13);
    toolbar.removeFromLeft(205);
    exportButton.setBounds(toolbar.removeFromRight(122));
    toolbar.removeFromRight(12);
    projectButton.setBounds(toolbar.removeFromLeft(88));
    toolbar.removeFromLeft(8);
    looksButton.setBounds(toolbar.removeFromLeft(88));
    toolbar.removeFromLeft(12);
    if (quickMacros.hasMacros())
    {
        // The search, then Energy, Grit and Chaos side by side; with too
        // little room for them, a Quick button that opens them (and the
        // search gives way first).
        constexpr int gap = 18, quickButtonWidth = 76;
        const bool inRow = toolbar.getWidth() >= 120 + gap + QuickMacros::rowWidth;
        const int macrosWidth = inRow ? QuickMacros::rowWidth : quickButtonWidth;
        controlSearch.setBounds(toolbar.removeFromLeft(juce::jlimit(90, 280, toolbar.getWidth() - gap - macrosWidth)));
        toolbar.removeFromLeft(gap);
        const auto macrosArea = toolbar.removeFromLeft(juce::jmin(macrosWidth, toolbar.getWidth()));
        quickMacros.setBounds(macrosArea.withSizeKeepingCentre(macrosArea.getWidth(), 36));
        quickMacros.setVisible(!quickMacros.getBounds().isEmpty());
    }
    else
        controlSearch.setBounds(toolbar.removeFromLeft(juce::jmin(280, juce::jmax(120, toolbar.getWidth()))));
    if (tour != nullptr)
    {
        tour->setBounds(getLocalBounds());
        tour->toFront(false);
    }

    if (regions.compact)
    {
        auto railHeader = (compactDesignPage ? regions.inspectorCard : regions.scriptCard)
            .withHeight(cardHeaderHeight).reduced(8, 7);
        scriptTabButton.setBounds(railHeader.removeFromLeft(railHeader.getWidth() / 2 - 2));
        railHeader.removeFromLeft(4);
        designTabButton.setBounds(railHeader);
        scriptTabButton.setToggleState(!compactDesignPage, juce::dontSendNotification);
        designTabButton.setToggleState(compactDesignPage, juce::dontSendNotification);
    }

    auto previewHeader = regions.previewCard.withHeight(cardHeaderHeight).reduced(10, 7);
    fullscreenButton.setBounds(previewHeader.removeFromRight(62));
    previewHeader.removeFromRight(7);
    autoQualityButton.setBounds(previewHeader.removeFromRight(44));
    previewHeader.removeFromRight(4);
    previewQualitySlider.setBounds(previewHeader.removeFromRight(78));
    previewHeader.removeFromRight(5);
    previewQualityLabel.setBounds(previewHeader.removeFromRight(100));
    // The cost meter needs room left of the title and transport time.
    const bool roomForCost = regions.previewCard.getWidth() >= 640;
    costMeter.setVisible(roomForCost);
    previewHeader.removeFromRight(6);
    formatButton.setBounds(previewHeader.removeFromRight(48));
    previewHeader.removeFromRight(8);
    costMeter.setBounds(previewHeader.removeFromRight(90));

    auto timelineHeader = regions.timelineCard.withHeight(cardHeaderHeight).reduced(10, 7);
    // The header: the app's transport after the card's title, and the timing
    // and zoom buttons on the right. In a narrow window the transport tightens
    // up first, then the zoom buttons go (the mouse wheel still zooms).
    bool showZoom = true, showFit = true;
    if (processor.getAppHost() != nullptr)
    {
        int start = 142, timeWidth = 124, volumeWidth = 90;
        const auto transportWidth = [&]
        {
            return start + 64 + 10 + timeWidth + 4 + 34 + 5 + 54
                 + (monitorVolume != nullptr ? 12 + MonitorVolume::iconWidth + MonitorVolume::iconGap + volumeWidth : 0);
        };
        const auto buttonsWidth = [&]
        {
            const int zoom = showZoom ? 30 + 4 + 42 + 4 + 30 : showFit ? 42 : 0;
            return (Edition::lyrics ? 100 + 7 + 104 : 0) + (Edition::lyrics && zoom > 0 ? 12 : 0) + zoom;
        };
        const auto fits = [&] { return transportWidth() + 8 + buttonsWidth() <= timelineHeader.getWidth(); };
        if (!fits()) start = 84;
        if (!fits()) volumeWidth = 60;
        if (!fits()) timeWidth = 106;
        if (!fits()) showZoom = false;
        if (!fits()) showFit = false;

        auto transport = timelineHeader;
        transport.removeFromLeft(start);
        transportPlayButton.setBounds(transport.removeFromLeft(64));
        transport.removeFromLeft(10);
        transportTimeLabel.setBounds(transport.removeFromLeft(timeWidth));
        transport.removeFromLeft(4);
        tempoLabel.setBounds(transport.removeFromLeft(34));
        transport.removeFromLeft(5);
        tempoEditor.setBounds(transport.removeFromLeft(54));
        if (monitorVolume != nullptr)
        {
            transport.removeFromLeft(12);
            monitorVolume->setBounds(transport.removeFromLeft(MonitorVolume::iconWidth + MonitorVolume::iconGap + volumeWidth));
            // Narrower still than the app allows: no room left for it.
            if (!fits()) monitorVolume->setVisible(false);
        }
    }
    if constexpr (Edition::lyrics)
    {
        clearTimingButton.setBounds(timelineHeader.removeFromRight(100));
        timelineHeader.removeFromRight(7);
        timingModeButton.setBounds(timelineHeader.removeFromRight(104));
        timelineHeader.removeFromRight(12);
    }
    if (!showZoom)
    {
        timelineZoomInButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
    }
    if (!showFit) timelineFitButton.setVisible(false);
    if (showZoom)
    {
        timelineZoomInButton.setBounds(timelineHeader.removeFromRight(30));
        timelineHeader.removeFromRight(4);
    }
    timelineFitButton.setBounds(timelineHeader.removeFromRight(42));
    timelineHeader.removeFromRight(4);
    timelineZoomOutButton.setBounds(timelineHeader.removeFromRight(30));

    auto previewContent = cardContent(regions.previewCard, 10);
    auto meterBounds = previewContent.removeFromBottom(22);
    hoverHelp.setBounds(previewContent.removeFromBottom(46));
    previewContent.removeFromBottom(7);
    const auto stageBounds = FrameFormats::fit(previewContent, frameFormat());
    lyricPreview.setBounds(stageBounds);
    safeArea.format = frameFormat();
    safeArea.setBounds(stageBounds);
    safeArea.setVisible(showSafeAreas() && lyricPreview.isVisible());
    safeArea.toFront(false);
    audioMeters.setBounds(meterBounds.withSizeKeepingCentre(stageBounds.getWidth(), meterBounds.getHeight()));

    if (!regions.scriptCard.isEmpty())
        lyricEditor.setBounds(cardContent(regions.scriptCard, 5));
    timeline.setBounds(cardContent(regions.timelineCard, 7));
    if (!regions.inspectorCard.isEmpty())
    {
        settingsViewport.setBounds(cardContent(regions.inspectorCard, 5));
        quickStartViewport.setBounds(settingsViewport.getBounds());
    }
    const int viewportContentWidth = juce::jmax(100, settingsViewport.getMaximumVisibleWidth());
    inspector.setSize(viewportContentWidth, inspector.getContentHeight());
    quickStart.setSize(juce::jmax(100, quickStartViewport.getMaximumVisibleWidth()), quickStart.getContentHeight());

    auto footerArea = regions.footer.reduced(16, 5);
    aboutButton.setBounds(footerArea.removeFromRight(64));
    statusLabel.setBounds(footerArea);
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
    for (auto* component = target; component != nullptr && component != this;
         component = component->getParentComponent())
    {
        if (dynamic_cast<juce::TextEditor*>(component) != nullptr)
            return;
        if (auto* label = dynamic_cast<juce::Label*>(component); label != nullptr && label->isBeingEdited())
            return;
        clickedControl = clickedControl || dynamic_cast<juce::Button*>(component) != nullptr
            || dynamic_cast<juce::ComboBox*>(component) != nullptr
            || dynamic_cast<juce::Slider*>(component) != nullptr
            || dynamic_cast<juce::ListBox*>(component) != nullptr
            || dynamic_cast<juce::ScrollBar*>(component) != nullptr;
    }

    lyricEditor.commitPendingText();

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
                contextCueIndex = idx;
                contextStateVersion = scriptVersion;
                cueContext = LyricRenderContext::atTime(events, currentTime, idx);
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
            if (const auto seconds = position->getTimeInSeconds(); seconds.hasValue())
                currentTime = *seconds;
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
            repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).previewCard.withHeight(cardHeaderHeight));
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
        repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).timelineCard.expanded(6));

    const bool transportDisplayChanged = transportPlaying != isPlaying
                                      || (int)transportTime != (int)currentTime;
    transportPlaying = isPlaying;
    transportTime = currentTime;
    audioMeters.setTransportRunning(isPlaying);
    lyricPreview.setAnimationActive(isPlaying);
    if (transportDisplayChanged && !previewFullscreen && !showExportPanel)
    {
        // Only the preview header shows the transport state and time.
        repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).previewCard.withHeight(cardHeaderHeight));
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

    // Timing shortcuts are intentionally scoped to an explicit timing mode.
    // This prevents changing a menu/slider with an arrow key from recording a
    // line by accident.
    auto* focusedComponent = juce::Component::getCurrentlyFocusedComponent();
    bool timingShortcutHasFocus = focusedComponent != nullptr
        && (focusedComponent == this || isParentOf(focusedComponent))
        && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyModifierKeyDown()
        && !showExportPanel && (presetOverlay == nullptr || !presetOverlay->isVisible());
    for (auto* component = focusedComponent; timingShortcutHasFocus && component != nullptr && component != this;
         component = component->getParentComponent())
    {
        if (dynamic_cast<juce::TextEditor*>(component) != nullptr
            || dynamic_cast<juce::ComboBox*>(component) != nullptr
            || dynamic_cast<juce::Slider*>(component) != nullptr)
            timingShortcutHasFocus = false;
    }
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

        if (events.empty())
            statusLabel.setText("Add your first lyric line, or paste a full verse",
                                juce::dontSendNotification);
        else if (timingModeActive)
        {
            const int next = processor.getLyricManager().getFirstUnassignedIndex();
            auto message = juce::String(timedCount) + " of " + juce::String((int)events.size())
                         + " lines timed";
            if (next >= 0 && next < (int)events.size())
            {
                if (!timingShortcutHasFocus)
                    message += "  /  Select the timeline or a line number to continue timing";
                else if (!isPlaying)
                    message += AppMode::pick("  /  Play the DAW, then tap Down Arrow for each line",
                                             "  /  Press Space to play, then tap Down Arrow for each line");
                else
                    message += "  /  Down Arrow records  /  Next: \""
                             + events[next].text.substring(0, 48) + "\"";
            }
            else
                message += "  /  Timing complete";
            statusLabel.setText(message, juce::dontSendNotification);
        }
        else if (timedCount == (int)events.size())
            statusLabel.setText("All " + juce::String(timedCount)
                                + " lines timed  /  Drag cues to refine  /  Export video when ready",
                                juce::dontSendNotification);
        else
            statusLabel.setText(juce::String(timedCount) + " of " + juce::String((int)events.size())
                                + " lines timed  /  Choose Start timing to record cues",
                                juce::dontSendNotification);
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
    enum { importProjectId = 1, saveProjectId = 2, importLookId = 3, exportBankId = 4, importBankId = 5, libraryId = 6, demoId = 7 };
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
    if (processor.getAppHost() == nullptr) menu.addItem(saveProjectId, "Save as project file...");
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

void LyricVSTAudioProcessorEditor::chooseProjectFileToSave()
{
    const auto start = projectFolderFor(processor, lastImportFolder)
                           .getChildFile(juce::String("My ") + Edition::productName + " project" + AppProject::fileExtension());
    bankChooser = std::make_unique<juce::FileChooser>("Save as project file", start, AppProject::fileWildcard());
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe](const juce::FileChooser& chooser)
        {
            auto file = chooser.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (!AppProject::isProjectFile(file)) file = file.withFileExtension(AppProject::fileExtension());
            const auto saved = AppProject::save(file, safe->processor);
            safe->lastImportFolder = file.getParentDirectory();
            safe->hoverHelp.showNotice(saved.wasOk() ? "Saved " + file.getFileName() + " (without the song)" : saved.getErrorMessage());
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
            return which == 0 ? regions.scriptCard : which == 1 ? regions.previewCard
                 : which == 2 ? regions.inspectorCard : regions.timelineCard;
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
          "mark where a section starts, emphasise or hold a word, or split a line that goes by too fast.",
          region(0), showScript },
        { "2. Time it to the song",
          AppMode::pick("Click Start timing, play your DAW and press Down Arrow as each line is sung. Clear timing starts over. "
                        "Right-click the ruler to add a drop.",
                        "Drop the song on the audio track, click Start timing, press Space to play and press Down Arrow as each "
                        "line is sung. Clear timing starts over. Right-click the ruler to add a drop."),
          region(3), {} },
        { "3. Watch it live",
          "The preview shows what you will export. The frame menu switches to 9:16, 1:1 or 4:5 with platform safe areas; "
          "LOAD shows how heavy the look is, and Auto drafts the preview while you drag.",
          region(1), {} },
        { "4. The look stack",
          "Design lists every part of a look in the order it is built: Words, Colour, Medium, Visualizers, Light, Lens, Scene & "
          "frame, then Movement. A lit dot means that effect is on; click it to bypass, Alt-click to solo. Search finds any control.",
          region(2), showDesign(DesignPanel::stackPageId) },
        { "Words",
          "Type & layout sets the typeface, size and wrapping. Controls that currently do nothing say why, and clicking the "
          "hint fixes it. Right-click any control to reset it, pulse it on the beat or make it follow the bass.",
          region(2), showDesign(DesignPanel::pageId(LookPage::type)) },
        { "Colour",
          "The palette every medium and effect uses. Click a colour to open the picker, or take the colours from your "
          "cover art. Keep readable protects the words.",
          region(2), showDesign(DesignPanel::pageId(LookPage::colour)) },
        { "5. Looks",
          "Looks opens the library: scroll through the looks, each with a preview, and apply one to the snapshot you are "
          + AppMode::pick("editing. Save your own looks there too; your DAW's undo takes an applied look back.",
                          "editing. Save your own looks there too; Undo takes an applied look back."),
          [this] { return looksButton.getBounds().expanded(4); }, {} },
        { "6. Snapshots and Blend",
          "Each box is a snapshot: a complete look. Right-click one to duplicate, vary or remove it; Cmd- or Shift-click to "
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
          "Next, the quick start on the right walks through a whole video in six steps, each with a button that does it for "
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
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText("LOAD", area.removeFromLeft(32.0f), juce::Justification::centredLeft, false);
    auto bar = area.withSizeKeepingCentre(area.getWidth(), 5.0f);
    g.setColour(LyricTheme::border);
    g.fillRoundedRectangle(bar, 2.0f);
    const auto colour = load < 0.5f ? LyricTheme::success : load < 0.85f ? LyricTheme::warning : LyricTheme::danger;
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
    statusLabel.setText("Recorded line " + juce::String(idx + 1) + "/" + juce::String(manager.getNumEvents()),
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
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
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
            safe->exportPanel.setFrameFormat(safe->frameFormat());
            safe->hoverHelp.showNotice(juce::String("Frame: ") + FrameFormats::description(safe->frameFormat())
                                       + ". Export sizes follow it; type is sized to the shorter side.");
        }
        else if (choice == 10)
            state.setProperty("safe_areas", !safe->showSafeAreas(), nullptr);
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
                      + juce::String(settings.height) + ", " + juce::String(settings.fps) + " fps", Level::info });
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
    auto rail = !regions.inspectorCard.isEmpty() ? regions.inspectorCard : regions.scriptCard;
    const int width = juce::jmax(300, rail.getWidth());
    auto panel = juce::Rectangle<int>(rail.getRight() - width, rail.getY(), width, 460);
    if (panel.getX() < 8) panel.setX(8);
    return { panel, regions.previewCard };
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
                                                         + ": set its strength on the Colour grade page"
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
    if (transportPlayButton.getButtonText() != label) transportPlayButton.setButtonText(label);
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
