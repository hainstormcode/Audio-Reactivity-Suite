#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FrameRenderer.h"
#include "LyricTextEditor.h"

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
    regions.compact = bounds.getWidth() < 1100;
    regions.toolbar = bounds.removeFromTop(toolbarHeight);
    bounds.removeFromTop(blendBarHeight);
    regions.footer = bounds.removeFromBottom(footerHeight);

    auto body = bounds.reduced(outerMargin, 11);
    // Room for the section band, cues and the Blend lane.
    const int timelineHeight = juce::jlimit(150, 236, (int)std::lround(body.getHeight() * 0.29));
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
    addAndMakeVisible(lyricPreview);
    addAndMakeVisible(previewWelcome);
    previewWelcome.onAddLyrics = [this]
    {
        previewFullscreen = false;
        fullscreenButton.setButtonText("Focus");
        compactDesignPage = false;
        resized();
        lyricEditor.selectRow(lyricEditor.getNumEventRows());
        repaint();
    };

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
                                       ? "lyricVST" : lastLyricText);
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

    // Toolbar: Project (every snapshot, templates, banks, the tour) and
    // Looks (one look: the gallery, recipes, stage looks, saving).
    for (auto* button : { &projectButton, &looksButton })
    {
        addAndMakeVisible(button);
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.3f));
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        button->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
    }
    projectButton.setTooltip("Project: load or save a template (every snapshot at once), share your library as a preset bank, or take the tour.");
    projectButton.onClick = [this] { showProjectMenu(); };
    looksButton.setTooltip("Looks: browse looks, recipes and stage looks with your own lyric; hover to preview, click to apply. Save yours here too.");
    looksButton.onClick = [this] { setGalleryOpen(!showGallery); };
    previewWelcome.onTryDemo = [this] { startNewcomerDemo(); };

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
            setGalleryOpen(false);
            if (showQuickStart) setQuickStartOpen(false);
            if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) { compactDesignPage = true; resized(); }
        }
        inspector.setSearchText(controlSearch.getText().trim());
    };
    controlSearch.onEscapeKey = [this] { controlSearch.clear(); inspector.setSearchText({}); grabKeyboardFocus(); };
    controlSearch.onReturnKey = [this] { controlSearch.moveCaretToEnd(); };
    inspector.onSearchCleared = [this] { controlSearch.setText({}, false); };

    galleryViewport.setViewedComponent(&gallery, false);
    galleryViewport.setScrollBarThickness(6);
    galleryViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addChildComponent(galleryViewport);
    gallery.onClose = [this] { setGalleryOpen(false); };
    gallery.onLayoutChanged = [this]
    {
        gallery.setSize(juce::jmax(100, galleryViewport.getMaximumVisibleWidth()), gallery.getContentHeight());
    };
    gallery.onHover = [this](const LookGallery::Item* item)
    {
        if (item == nullptr) hoverLook.reset();
        else hoverLook = item->look;
    };
    gallery.onApply = [this](const LookGallery::Item& item)
    {
        hoverLook.reset();
        quickStartLookPicked = true;
        if (item.kind == LookGallery::Tab::stages)
        {
            auto look = processor.getRawLook();
            LookLibrary::apply(look, item.stage);
            applyLook(look, "Applied stage look " + item.name);
            hoverHelp.showNotice("Applied " + item.name + " to " + item.tags.joinIntoString("") + (item.note.isNotEmpty() ? ": " + item.note : juce::String()));
        }
        else
        {
            applyLook(item.look, (item.kind == LookGallery::Tab::recipes ? "Recipe " : "Applied look ") + item.name, item.name);
            hoverHelp.showNotice(item.kind == LookGallery::Tab::recipes ? item.name + ": " + item.note
                                                                        : "Applied " + item.name + " to this snapshot");
        }
        // Stage thumbnails show the new look underneath; rebuild after this click.
        juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->refreshGallery(); });
    };
    gallery.onDelete = [this](const LookGallery::Item& item)
    {
        juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
        juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon, "Delete?",
            "Delete \"" + item.name + "\" from your library?", this,
            juce::ModalCallbackFunction::create([safe, item](int result)
            {
                if (safe == nullptr || result != 1) return;
                if (item.kind == LookGallery::Tab::stages) LookLibrary::deleteStageLook(item.name);
                else safe->presetManager.deletePreset(item.name);
                safe->refreshGallery();
            }));
    };
    gallery.onSaveLook = [this] { openSaveLookDialog(); };

    quickStartViewport.setViewedComponent(&quickStart, false);
    quickStartViewport.setScrollBarThickness(6);
    quickStartViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addChildComponent(quickStartViewport);
    quickStart.onClose = [this] { setQuickStartOpen(false); };
    quickStart.onPickColour = [this](const ColourSpec& spec) { openColourPicker(spec); };
    previewWelcome.onQuickStart = [this] { setQuickStartOpen(true); };
    quickStart.setSteps({
        { "Add your lyrics", "Paste the whole song into Script: each line becomes a cue, and repeated lines are tagged as the chorus.",
          "Add lyrics", [this] { return !processor.getLyricManager().getEvents().empty(); },
          [this] { if (previewWelcome.onAddLyrics) previewWelcome.onAddLyrics(); } },
        { "Tap the timing", "Play your DAW and tap as each line starts. A one-bar count-in, a beat metronome and a Tap button help.",
          "Arm timing", [this]
          {
              const auto& events = processor.getLyricManager().getEvents();
              if (events.empty()) return false;
              for (const auto& event : events) if (event.startTime < 0.0) return false;
              return true;
          },
          [this] { setTimingArmed(true); resized(); } },
        { "Pick a look", "Browse looks drawn with your own lyric: hover to try one in the preview, click to use it.",
          "Browse looks", [this] { return quickStartLookPicked; }, [this] { setGalleryOpen(true); } },
        { "Make it yours", "The three quickest changes: how big, what colour, how lively.",
          {}, [this] { return quickStart.tweaked; }, {} },
        { "A look per section", "Give the chorus and verses their own snapshots; the timeline's Blend lane moves between them.",
          "One look per section", [this]
          {
              return processor.getLyricManager().isFollowingBlendLane() && !processor.getLyricManager().getBlendLane().empty();
          },
          [this] { makeSnapshotPerSection(); } },
        { "Preview and export", "Play the song through once to check it, then export: the video renders while your DAW bounces.",
          "Export video", [this] { return processor.getExportProgress().state == VideoExporter::State::complete; },
          [this] { if (exportButton.onClick) exportButton.onClick(); } },
    });
    gallery.onSaveStage = [this] { promptSaveStage(); };

    // Status
    addAndMakeVisible(statusLabel);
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
    autoQualityButton.setToggleState((bool)processor.getAPVTS().state.getProperty("auto_quality", true), juce::dontSendNotification);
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
        setGalleryOpen(false);
        if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) { compactDesignPage = true; resized(); }
        inspector.showPage(DesignPanel::pageId(page));
    };

    addAndMakeVisible(audioMeters);
    audioMeters.setTitle("Low, mid and high audio levels");
    audioMeters.setTooltip("Logarithmic band levels: -60 to 0 dBFS. Each band uses the same scale.");

    // Timing tools: nudge, snap, word-by-word and clearing.
    addAndMakeVisible(clearTimingButton);
    clearTimingButton.setButtonText("Tools");
    clearTimingButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    clearTimingButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    clearTimingButton.setTooltip("Timing tools: move every cue earlier or later, snap cues to the beat or to the vocals heard during playback, time word by word, or clear timing");
    clearTimingButton.onClick = [this] { showTimingTools(); };

    addChildComponent(tapButton);
    tapButton.setColour(juce::TextButton::buttonColourId, LyricTheme::danger.withAlpha(0.85f));
    tapButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
    tapButton.setTooltip("Tap as each line starts (same as the Down Arrow key)");
    tapButton.onClick = [this]
    {
        if (transportPlaying) recordTimingTap(transportTime);
        else statusLabel.setText("Play the DAW first, then tap as each line is sung", juce::dontSendNotification);
    };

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
            statusLabel.setText("Timing armed  /  Play the DAW and tap Down Arrow for each line",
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
    // A new, empty project starts with the guided quick start beside the preview.
    // Quick start opens by itself once: the very first time lyricVST is opened.
    if (const auto seen = PresetManager::getLibraryDirectory().getChildFile(".quick-start-seen"); !seen.existsAsFile())
    {
        seen.getParentDirectory().createDirectory();
        seen.create();
        setQuickStartOpen(true);
    }
    startTimerHz(15);
    setWantsKeyboardFocus(true);
    addMouseListener(this, true);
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
    setLookAndFeel(nullptr);
}

void LyricVSTAudioProcessorEditor::openSaveLookDialog()
{
    setTimingArmed(false);

    // Names the look being edited; picking an existing name updates that look.
    class SaveLookDialog : public juce::Component, public juce::ListBoxModel
    {
    public:
        explicit SaveLookDialog(LyricVSTAudioProcessorEditor* ed) : editor(ed)
        {
            for (const auto& p : editor->presetManager.getPresets())
                if (!p.isFactory) userNames.add(p.name);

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

            addAndMakeVisible(okBtn);
            okBtn.setButtonText("Save look");
            okBtn.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
            okBtn.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
            okBtn.onClick = [this] { dismiss(true); };

            addAndMakeVisible(cancelBtn);
            cancelBtn.setButtonText("Cancel");
            cancelBtn.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
            cancelBtn.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
            cancelBtn.onClick = [this] { dismiss(false); };

            addAndMakeVisible(listBox);
            listBox.setModel(this);
            listBox.setRowHeight(34);
            listBox.setOutlineThickness(0);
            listBox.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            listBox.setColour(juce::ListBox::textColourId, LyricTheme::text);
            listBox.getViewport()->setScrollBarThickness(5);

            // A small still of the current look, rendered once.
            auto look = editor->processor.getRawLook();
            previewImage = juce::Image(juce::Image::RGB, 320, 180, true);
            juce::Graphics previewGraphics(previewImage);
            FrameRenderer::render(previewGraphics, 320, 180, 2.0, "Words in motion", look, 0.10f, 0.05f, 0.03f, 1.0f, 1, false);
        }

        void parentSizeChanged() override
        {
            if (auto* parent = getParentComponent())
                setBounds(parent->getLocalBounds());
        }

        void focusInitialControl() { nameEditor.grabKeyboardFocus(); }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) { dismiss(false); return true; }
            return juce::Component::keyPressed(key);
        }

        int getNumRows() override { return userNames.size(); }

        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool rowIsSelected) override
        {
            if (row < 0 || row >= userNames.size()) return;
            auto rowBounds = juce::Rectangle<int>(width, height).reduced(4, 3);
            if (rowIsSelected)
            {
                g.setColour(LyricTheme::accent.withAlpha(0.13f));
                g.fillRoundedRectangle(rowBounds.toFloat(), 6.0f);
            }
            g.setColour(rowIsSelected ? LyricTheme::text : LyricTheme::muted);
            g.setFont(juce::FontOptions(12.5f));
            g.drawText(userNames[row], 16, 0, width - 36, height, juce::Justification::centredLeft, true);
        }

        void selectedRowsChanged(int row) override
        {
            if (row >= 0 && row < userNames.size())
                nameEditor.setText(userNames[row], juce::dontSendNotification);
        }

        void returnKeyPressed(int) override { dismiss(true); }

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
            g.drawText("Save your look", panel.getX() + 26, panel.getY() + 20, panel.getWidth() - 130, 31,
                       juce::Justification::centredLeft);
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(12.5f));
            g.drawText("Keep this design for your next video. It appears under Looks.",
                       panel.getX() + 26, panel.getY() + 54, panel.getWidth() - 52, 20, juce::Justification::centredLeft);
            g.setColour(LyricTheme::borderSoft);
            g.drawHorizontalLine(panel.getY() + 88, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
            g.drawHorizontalLine(panel.getBottom() - 66, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
            g.setColour(LyricTheme::subtle);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(userNames.isEmpty() ? "NO SAVED LOOKS YET" : "YOUR LOOKS", listBox.getBounds().withHeight(16).translated(0, -20),
                       juce::Justification::centredLeft);
            const auto detail = getDetailBounds();
            g.setColour(LyricTheme::muted);
            g.drawText("LOOK NAME", detail.withHeight(16), juce::Justification::centredLeft);
            g.setFont(juce::FontOptions(11.5f));
            g.drawFittedText("Choose one of your looks to update it.", detail.withY(detail.getY() + 75).withHeight(34),
                             juce::Justification::topLeft, 2);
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
        }

        void resized() override
        {
            const auto panel = getPanelBounds();
            const auto detail = getDetailBounds();
            listBox.setBounds(panel.getX() + 18, panel.getY() + 118, getListWidth(), panel.getHeight() - 196);
            const int previewHeight = juce::jmin(180, (int)(detail.getWidth() * 9.0 / 16.0));
            previewBounds = { detail.getX(), detail.getY() + 121, detail.getWidth(), previewHeight };
            nameEditor.setBounds(detail.getX(), detail.getY() + 24, detail.getWidth(), 42);
            const int actionY = panel.getBottom() - 50;
            okBtn.setBounds(panel.getRight() - 154, actionY, 128, 34);
            cancelBtn.setBounds(panel.getRight() - 248, actionY, 84, 34);
        }

        void mouseUp(const juce::MouseEvent& e) override
        {
            if (!getPanelBounds().toFloat().contains(e.getPosition().toFloat()))
                dismiss(false);
        }

        void dismiss(bool confirmed)
        {
            if (closing || editor == nullptr) return;
            if (confirmed)
            {
                if (confirmationPending) return;
                const auto name = nameEditor.getText().trim();
                if (name.isEmpty()) { nameEditor.grabKeyboardFocus(); return; }
                // Preset files share one folder on a case-insensitive disk:
                // "my look" would replace "My Look" too.
                bool exists = false;
                for (const auto& p : editor->presetManager.getPresets())
                    if (p.name.equalsIgnoreCase(name)) { exists = true; break; }
                if (exists)
                {
                    confirmationPending = true;
                    juce::Component::SafePointer<SaveLookDialog> safeThis(this);
                    juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::WarningIcon, "Overwrite Preset?",
                        "A preset named \"" + name + "\" already exists.\nDo you want to overwrite it?", this,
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

        void performSave(const juce::String& name)
        {
            if (editor == nullptr) return;
            editor->presetManager.savePreset(PresetBlend::toPreset(editor->processor.getRawLook(), name));
            editor->hoverHelp.showNotice("Saved look \"" + name + "\" (find it under Looks)");
            editor->refreshGallery();
        }

    private:
        juce::StringArray userNames;
        bool closing = false, confirmationPending = false;
        juce::Image previewImage;
        juce::Rectangle<int> previewBounds;

        juce::Rectangle<int> getPanelBounds() const
        {
            const auto available = getLocalBounds().reduced(24, 32);
            return available.withSizeKeepingCentre(juce::jmin(760, available.getWidth()), juce::jmin(560, available.getHeight()));
        }
        int getListWidth() const { return juce::jlimit(190, 268, (int)(getPanelBounds().getWidth() * 0.35)); }
        juce::Rectangle<int> getDetailBounds() const
        {
            const auto panel = getPanelBounds();
            const int left = panel.getX() + 18 + getListWidth() + 36;
            return { left, panel.getY() + 107, panel.getRight() - 26 - left, panel.getHeight() - 190 };
        }

        void close()
        {
            if (closing) return;
            closing = true;
            setVisible(false);
            const auto safeEditor = editor;
            juce::Component::SafePointer<SaveLookDialog> safeThis(this);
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

        LyricTextEditor nameEditor;
        juce::TextButton okBtn, cancelBtn;
        juce::ListBox listBox;
        juce::Component::SafePointer<LyricVSTAudioProcessorEditor> editor;
    };

    auto dialogOwner = std::make_unique<SaveLookDialog>(this);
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
    g.drawText("lyricVST", 47, 11, 150, 22, juce::Justification::centredLeft, false);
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
    if (!regions.compact)
        drawSectionTitle(g, regions.scriptCard, "Script", lineDetail);

    juce::String stageDetail = transportPlaying ? "PLAYING  " : "STANDBY  ";
    const int totalSeconds = juce::jmax(0, (int)transportTime);
    stageDetail += juce::String(totalSeconds / 60) + ":"
                + juce::String(totalSeconds % 60).paddedLeft('0', 2);
    const juce::String previewTitle = hoverLook.has_value() ? "Preview  /  trying a look"
        : transitionPreview >= 0 ? "Preview  /  transition " + juce::String(transitionPreview + 1) + " > " + juce::String(transitionPreview + 2)
        : juce::String("Preview");
    drawSectionTitle(g, regions.previewCard, previewTitle,
                     regions.previewCard.getWidth() >= 560 ? stageDetail : juce::String{},
                     regions.previewCard.getWidth() >= 640 ? 470 : 356);
    if (!regions.compact)
        drawSectionTitle(g, regions.inspectorCard, showGallery ? "Looks" : showQuickStart ? "Quick start" : "Design");
    drawSectionTitle(g, regions.timelineCard, "Timeline",
                     juce::String(timedCount) + " / " + juce::String((int)events.size()) + " TIMED", 358);
    if (timingModeActive)
    {
        // Visual metronome from the host tempo, with a one-bar count-in
        // when playback starts while timing is armed.
        auto area = regions.timelineCard.withHeight(cardHeaderHeight).reduced(10, 7)
                        .withTrimmedLeft(96 + 88 + 14).withWidth(170);
        if (!hostTempoKnown)
        {
            g.setColour(LyricTheme::muted);
            g.setFont(juce::FontOptions(10.5f));
            g.drawText("Play to see the beat", area, juce::Justification::centredLeft, true);
        }
        else
        {
            const int beatsPerBar = juce::jlimit(1, 12, hostBeatsPerBar);
            const double intoCount = hostPpq - countInStartPpq;
            if (transportPlaying && countInStartPpq >= 0.0 && intoCount >= 0.0 && intoCount < beatsPerBar)
            {
                g.setColour(LyricTheme::warning);
                g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText("Count-in  " + juce::String(beatsPerBar - (int)std::floor(intoCount)), area,
                           juce::Justification::centredLeft, false);
            }
            else
            {
                const int beat = (int)std::floor(std::fmod(juce::jmax(0.0, hostPpq), (double)beatsPerBar));
                const float phase = (float)(hostPpq - std::floor(hostPpq));
                for (int i = 0; i < beatsPerBar; ++i)
                {
                    const bool now = transportPlaying && i == beat;
                    const float size = now ? 10.0f - 4.0f * phase : 6.0f;
                    const auto dot = juce::Rectangle<float>(size, size)
                                         .withCentre({ (float)area.getX() + 8.0f + (float)i * 16.0f, (float)area.getCentreY() });
                    g.setColour(now ? (i == 0 ? LyricTheme::warning : LyricTheme::accent) : LyricTheme::border);
                    g.fillEllipse(dot);
                }
                g.setColour(LyricTheme::muted);
                g.setFont(juce::FontOptions(10.0f));
                g.drawText(juce::String(juce::roundToInt(hostBpm)) + " BPM",
                           area.withTrimmedLeft(beatsPerBar * 16 + 6), juce::Justification::centredLeft, false);
            }
        }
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
        previewWelcome.setBounds(lyricPreview.getBounds());
        hoverHelp.setBounds(24, getHeight() - 50, getWidth() - 48, 44);
        fullscreenButton.setBounds(bounds.getWidth() - 112, 14, 96, 32);
        lyricEditor.setVisible(false);
        timeline.setVisible(false);
        settingsViewport.setVisible(false);
        for (auto* button : { &projectButton, &looksButton, &autoQualityButton })
            button->setVisible(false);
        controlSearch.setVisible(false);
        costMeter.setVisible(false);
        formatButton.setVisible(false);
        galleryViewport.setVisible(false);
        quickStartViewport.setVisible(false);
        statusLabel.setVisible(false);
        clearTimingButton.setVisible(false);
        tapButton.setVisible(false);
        exportButton.setVisible(false);
        exportPanel.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        audioMeters.setVisible(false);
        timingModeButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
        timelineFitButton.setVisible(false);
        timelineZoomInButton.setVisible(false);
        return;
    }

    if (showExportPanel)
    {
        previewWelcome.setVisible(false);
        lyricPreview.setVisible(false);
        lyricEditor.setVisible(false);
        timeline.setVisible(false);
        settingsViewport.setVisible(false);
        for (auto* button : { &projectButton, &looksButton, &autoQualityButton })
            button->setVisible(false);
        controlSearch.setVisible(false);
        costMeter.setVisible(false);
        formatButton.setVisible(false);
        galleryViewport.setVisible(false);
        quickStartViewport.setVisible(false);
        statusLabel.setVisible(false);
        exportButton.setVisible(false);
        fullscreenButton.setVisible(false);
        clearTimingButton.setVisible(false);
        tapButton.setVisible(false);
        previewQualitySlider.setVisible(false);
        previewQualityLabel.setVisible(false);
        audioMeters.setVisible(false);
        timingModeButton.setVisible(false);
        timelineZoomOutButton.setVisible(false);
        timelineFitButton.setVisible(false);
        timelineZoomInButton.setVisible(false);
        safeArea.setVisible(false);
        exportPanel.setVisible(true);
        exportPanel.setBounds(bounds);
        return;
    }

    updatePreviewVisibility();
    lyricEditor.setVisible(!regions.scriptCard.isEmpty());
    timeline.setVisible(true);
    const bool railQuickStart = showQuickStart && !showGallery;
    settingsViewport.setVisible(!regions.inspectorCard.isEmpty() && !showGallery && !railQuickStart);
    galleryViewport.setVisible(!regions.inspectorCard.isEmpty() && showGallery);
    quickStartViewport.setVisible(!regions.inspectorCard.isEmpty() && railQuickStart);
    for (auto* button : { &projectButton, &looksButton, &autoQualityButton, &formatButton })
        button->setVisible(true);
    controlSearch.setVisible(true);
    looksButton.setToggleState(showGallery, juce::dontSendNotification);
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

    auto toolbar = regions.toolbar.reduced(14, 13);
    toolbar.removeFromLeft(205);
    exportButton.setBounds(toolbar.removeFromRight(122));
    toolbar.removeFromRight(12);
    projectButton.setBounds(toolbar.removeFromLeft(88));
    toolbar.removeFromLeft(8);
    looksButton.setBounds(toolbar.removeFromLeft(88));
    toolbar.removeFromLeft(12);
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
    tapButton.setVisible(timingModeActive);
    tapButton.setBounds(timelineHeader.withTrimmedLeft(96).withWidth(88));
    clearTimingButton.setBounds(timelineHeader.removeFromRight(70));
    timelineHeader.removeFromRight(7);
    timingModeButton.setBounds(timelineHeader.removeFromRight(104));
    timelineHeader.removeFromRight(12);
    timelineZoomInButton.setBounds(timelineHeader.removeFromRight(30));
    timelineHeader.removeFromRight(4);
    timelineFitButton.setBounds(timelineHeader.removeFromRight(42));
    timelineHeader.removeFromRight(4);
    timelineZoomOutButton.setBounds(timelineHeader.removeFromRight(30));

    auto previewContent = cardContent(regions.previewCard, 10);
    auto meterBounds = previewContent.removeFromBottom(22);
    hoverHelp.setBounds(previewContent.removeFromBottom(46));
    previewContent.removeFromBottom(7);
    const auto stageBounds = FrameFormats::fit(previewContent, frameFormat());
    lyricPreview.setBounds(stageBounds);
    previewWelcome.setBounds(stageBounds);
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
        galleryViewport.setBounds(settingsViewport.getBounds());
        quickStartViewport.setBounds(settingsViewport.getBounds());
    }
    const int viewportContentWidth = juce::jmax(100, settingsViewport.getMaximumVisibleWidth());
    inspector.setSize(viewportContentWidth, inspector.getContentHeight());
    gallery.setSize(juce::jmax(100, galleryViewport.getMaximumVisibleWidth()), gallery.getContentHeight());
    quickStart.setSize(juce::jmax(100, quickStartViewport.getMaximumVisibleWidth()), quickStart.getContentHeight());

    statusLabel.setBounds(regions.footer.reduced(16, 5));
}

void LyricVSTAudioProcessorEditor::setTimingArmed(bool armed)
{
    timingModeActive = armed;
    timingPlaybackObserved = armed && transportPlaying;
    timingGlowStartedMs = juce::Time::getMillisecondCounterHiRes();
    timingModeButton.setToggleState(armed, juce::dontSendNotification);
    timingModeButton.setButtonText(armed ? "Timing armed" : "Start timing");
    countInStartPpq = armed && transportPlaying && hostTempoKnown ? hostPpq : -1.0;
    tapButton.setVisible(armed && !previewFullscreen && !showExportPanel);
    wasDownArrowDown = false;
    wasDeleteDown = false;
    repaint();
}

void LyricVSTAudioProcessorEditor::updatePreviewVisibility()
{
    const bool empty = processor.getLyricManager().getEvents().empty();
    // Native preview surfaces must stay hidden for the entire overlay lifetime,
    // including timer refreshes and its deferred dismissal.
    const bool unobstructed = !showExportPanel && presetOverlay == nullptr;
    lyricPreview.setVisible(unobstructed && !empty);
    previewWelcome.setVisible(unobstructed && empty);
    safeArea.setVisible(unobstructed && !empty && showSafeAreas() && !showExportPanel);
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

void LyricVSTAudioProcessorEditor::timerCallback()
{
    processor.applyPendingContentEdit();
    if (const int layerVersion = processor.getLayerVersion(); layerVersion != lastLayerVersion)
    {
        // A snapshot was entered silently: show its values without telling the host.
        lastLayerVersion = layerVersion;
        inspector.showValues([this](const juce::String& id) { return processor.getLayerValue(id); });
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
    float bass = analyzer.getBassLevel();
    float mid = analyzer.getMidLevel();
    float treble = analyzer.getTrebleLevel();
    lyricPreview.setAudioData(bass, mid, treble);
    {
        // Only copy audio for the preview when some look shows a visualization.
        bool visualize = AudioVisual::active(processor.getRawLook().effects);
        for (const auto& slot : processor.getBlendBank()->slots)
            visualize = visualize || AudioVisual::active(slot.look.effects);
        lyricPreview.setAudioVisual(visualize ? processor.getAudioVisualFrame() : nullptr);
    }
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
            const auto bpm = position->getBpm();
            hostTempoKnown = ppq.hasValue() && bpm.hasValue() && *bpm > 1.0;
            if (hostTempoKnown)
            {
                hostBpm = *bpm;
                hostPpq = *ppq;
                hostTime = currentTime;
            }
            if (const auto signature = position->getTimeSignature(); signature.hasValue() && signature->numerator > 0)
                hostBeatsPerBar = signature->numerator;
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
        costMeter.update(lyricPreview.getBusyMs(), lyricPreview.getLastCost(), lyricPreview.getRenderScale());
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
        // Arrangement lanes: snapshot rows, the DAW's Blend as it plays, heard vocals.
        juce::StringArray names;
        for (const auto& slot : bank->slots) names.add(slot.name);
        timeline.setSnapshots(names);
        if (isPlaying && hasTransportPosition)
            timeline.traceBlend(currentTime, processor.getAPVTS().getRawParameterValue("preset_blend")->load());
        timeline.setOnsets(processor.getOnsets());
        // The preview header names what is being previewed.
        const int previewState = (hoverLook.has_value() ? 1 : 0)
                               + (transitionPreview >= 0 ? 4 + transitionPreview * 8 : 0);
        if (previewState != lastPreviewState)
        {
            lastPreviewState = previewState;
            repaint(makeEditorRegions(getLocalBounds(), compactDesignPage).previewCard.withHeight(cardHeaderHeight));
        }
    }
    {
        // Hold backslash for before/after on the open Design page.
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        const bool typing = dynamic_cast<juce::TextEditor*>(focused) != nullptr;
        const bool held = !typing && juce::KeyPress::isKeyCurrentlyDown('\\');
        if (held != comparingKeyHeld) comparingKeyHeld = held;
    }

    if (timingModeActive && isPlaying && !transportPlaying)
        countInStartPpq = hostTempoKnown ? hostPpq : -1.0; // Playback just started: count in one bar.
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
            lyricPreview.setLyricText("lyricVST");
    }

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
                    message += "  /  Play the DAW, then tap Down Arrow for each line";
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
    auto look = processor.getPreviewLook();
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
    if (hoverLook.has_value())
    {
        // Trying a look from the gallery: shown alone, nothing is changed.
        auto trying = *hoverLook;
        trying.blendBank.reset();
        trying.blendPosition = 0.0f;
        trying.customFont = look.customFont;
        trying.lut = look.lut;
        lyricPreview.setParams(trying);
        return;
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
    // Preview-only views from the look stack: solo an effect, or hold
    // Before / after (or the backslash key) to hide the open page.
    auto view = inspector.getPreviewOverride();
    if (comparingKeyHeld && view.hiddenPage < 0 && inspector.getPageId() != DesignPanel::stackPageId)
        view.hiddenPage = inspector.getPageId() - 1;
    if (view.soloPage >= 0 || view.hiddenPage >= 0)
    {
        const auto adjust = [&view](LookParams& params)
        {
            if (view.soloPage >= 0) LookAdvice::soloPage(params, (LookPage)view.soloPage);
            if (view.hiddenPage >= 0) LookAdvice::withoutPage(params, (LookPage)view.hiddenPage);
        };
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
    applyLook(preset.look, "Applied look " + preset.name, preset.name);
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

void LyricVSTAudioProcessorEditor::setGalleryOpen(bool open)
{
    if (open == showGallery) return;
    showGallery = open;
    hoverLook.reset();
    if (open)
    {
        setTimingArmed(false);
        if (!compactDesignPage && makeEditorRegions(getLocalBounds(), false).compact) compactDesignPage = true;
        refreshGallery();
        galleryViewport.setViewPosition(0, 0);
    }
    resized();
    repaint();
}

void LyricVSTAudioProcessorEditor::refreshGallery()
{
    const auto& events = processor.getLyricManager().getEvents();
    juce::String lyric = lastLyricText;
    if (lyric.isEmpty() && !events.empty()) lyric = events.front().text;
    gallery.refresh(processor.getRawLook(), lyric);
    gallery.setSize(juce::jmax(100, galleryViewport.getMaximumVisibleWidth()), gallery.getContentHeight());
}

void LyricVSTAudioProcessorEditor::promptSaveStage()
{
    auto* window = new juce::AlertWindow("Save a stage",
        "Saves one stage of the look you are editing, for example just the Lens or the Colour. "
        "Apply it on top of any other look from Looks > Stages.",
        juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&lookAndFeel);
    juce::StringArray stageNames;
    std::vector<LookStage> stages;
    for (const auto& info : lookStages)
        if (LookLibrary::stageCanBeSaved(info.stage)) { stageNames.add(info.name); stages.push_back(info.stage); }
    window->addComboBox("stage", stageNames, "Stage");
    window->addTextEditor("name", "My stage", "Name");
    window->addButton("Save stage", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, stages](int result)
    {
        if (safe == nullptr || result != 1) return;
        const auto name = window->getTextEditorContents("name").trim();
        const int choice = window->getComboBoxComponent("stage")->getSelectedItemIndex();
        if (name.isEmpty() || choice < 0 || choice >= (int)stages.size()) return;
        const auto stageLook = LookLibrary::capture(safe->processor.getRawLook(), stages[(size_t)choice], name);
        safe->hoverHelp.showNotice(LookLibrary::saveStageLook(stageLook)
                                       ? "Saved stage look \"" + name + "\" (Looks > Stages)"
                                       : "Could not save that stage look");
        safe->refreshGallery();
        safe->gallery.showTab(LookGallery::Tab::stages);
    }), true);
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
    juce::PopupMenu menu, load, remove;
    menu.setLookAndFeel(&lookAndFeel);
    const auto entries = templates.getTemplates();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        load.addItem(100 + (int)i, entries[i].name + (entries[i].isFactory ? "  (factory)" : ""));
        if (!entries[i].isFactory) remove.addItem(300 + (int)i, entries[i].name);
    }
    // The template this project was last loaded from or saved as.
    const auto current = processor.getAPVTS().state.getProperty("template_name").toString();
    bool currentIsYours = false;
    for (const auto& entry : entries) currentIsYours = currentIsYours || (!entry.isFactory && entry.name == current);
    menu.addSectionHeader("Templates: every snapshot at once");
    menu.addSubMenu("Load template", load);
    menu.addItem(8, currentIsYours ? "Save template  (" + current + ")" : juce::String("Save template..."));
    menu.addItem(3, "Save as template...");
    menu.addSubMenu("Delete template", remove, remove.getNumItems() > 0);
    menu.addSeparator();
    menu.addSectionHeader("Your library");
    menu.addItem(4, "Export preset bank...");
    menu.addItem(5, "Import preset bank...");
    menu.addItem(6, "Show library folder");
    menu.addSeparator();
    menu.addItem(7, "Quick start");
    menu.addItem(1, "Newcomer demo && tour");
    menu.addItem(2, "Take the tour");
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&projectButton),
        [safe, entries, current, currentIsYours](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 8)
            {
                // Overwrite the current template with the project's snapshots as they are now.
                if (!currentIsYours) { safe->promptSaveTemplate(); return; }
                safe->hoverHelp.showNotice(safe->templates.saveTemplate(safe->processor, current)
                                               ? "Saved your changes to the template \"" + current + "\""
                                               : "Could not save that template");
                return;
            }
            if (choice == 7) safe->setQuickStartOpen(true);
            else if (choice == 1) safe->startNewcomerDemo();
            else if (choice == 2) safe->startTour();
            else if (choice == 3) safe->promptSaveTemplate();
            else if (choice == 4) safe->exportPresetBank();
            else if (choice == 5) safe->importPresetBank();
            else if (choice == 6)
            {
                auto folder = PresetManager::getLibraryDirectory();
                folder.createDirectory();
                folder.revealToUser();
            }
            else if (choice >= 100 && choice < 100 + (int)entries.size())
            {
                const auto name = entries[(size_t)(choice - 100)].name;
                safe->hoverHelp.showNotice(safe->templates.loadTemplate(safe->processor, name));
                safe->processor.getAPVTS().state.setProperty("template_name", name, nullptr);
            }
            else if (choice >= 300 && choice < 300 + (int)entries.size())
            {
                const auto name = entries[(size_t)(choice - 300)].name;
                safe->hoverHelp.showNotice(safe->templates.deleteTemplate(name) ? "Deleted template \"" + name + "\""
                                                                               : "Could not delete that template");
            }
        });
}

void LyricVSTAudioProcessorEditor::promptSaveTemplate()
{
    auto* window = new juce::AlertWindow("Save template",
        "Saves every snapshot, their transitions, Blend and the custom font. Lyrics are not included. "
        "Snapshots that match a saved preset are stored as a link to it.",
        juce::MessageBoxIconType::NoIcon, this);
    window->setLookAndFeel(&lookAndFeel);
    window->addTextEditor("name", "My template", "Template name");
    window->addButton("Save template", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int result)
    {
        if (safe == nullptr || result != 1) return;
        const auto name = window->getTextEditorContents("name").trim();
        if (name.isEmpty()) return;
        const auto save = [safe, name]
        {
            if (safe == nullptr) return;
            const bool saved = safe->templates.saveTemplate(safe->processor, name);
            if (saved)
            {
                const auto stored = safe->templates.findSavedTemplateName(name);
                safe->processor.getAPVTS().state.setProperty("template_name", stored.isNotEmpty() ? stored : name, nullptr);
            }
            safe->hoverHelp.showNotice(saved ? "Saved template \"" + juce::File::createLegalFileName(name) + "\""
                                             : "Could not save that template");
        };
        const auto existing = safe->templates.findSavedTemplateName(name);
        if (existing.isEmpty()) { save(); return; }
        juce::NativeMessageBox::showOkCancelBox(
            juce::AlertWindow::WarningIcon, "Overwrite Template?",
            "A template named \"" + existing + "\" already exists.\nDo you want to overwrite it?",
            safe.getComponent(),
            juce::ModalCallbackFunction::create([save](int choice) { if (choice == 1) save(); }));
    }), true);
}

void LyricVSTAudioProcessorEditor::exportPresetBank()
{
    const auto start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                           .getChildFile(juce::String("My lyricVST bank") + TemplateManager::bankExtension);
    bankChooser = std::make_unique<juce::FileChooser>("Export preset bank", start, juce::String("*") + TemplateManager::bankExtension);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe](const juce::FileChooser& chooser)
        {
            auto file = chooser.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (!file.hasFileExtension(TemplateManager::bankExtension))
                file = file.withFileExtension(TemplateManager::bankExtension);
            safe->hoverHelp.showNotice(safe->templates.exportBank(file)
                                           ? "Exported your presets and templates to " + file.getFileName()
                                           : "Could not write that preset bank");
        });
}

void LyricVSTAudioProcessorEditor::importPresetBank()
{
    bankChooser = std::make_unique<juce::FileChooser>("Import preset bank",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), juce::String("*") + TemplateManager::bankExtension);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    bankChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe == nullptr || !file.existsAsFile()) return;
            safe->hoverHelp.showNotice(safe->templates.importBank(file));
            safe->refreshGallery();
        });
}

void LyricVSTAudioProcessorEditor::startNewcomerDemo()
{
    hoverHelp.showNotice(templates.loadTemplate(processor, TemplateManager::newcomerDemoName));
    auto& manager = processor.getLyricManager();
    if (manager.getNumEvents() == 0)
    {
        // Give an empty project something to look at.
        LyricManager::ScopedEdit edit(manager);
        for (const auto& line : TemplateManager::newcomerDemoLyrics())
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
    setGalleryOpen(false);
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
        { "Welcome to lyricVST",
          "The demo loaded three looks into snapshots: Tuff, Minimalist CRT and Night Signal. In a few steps you will see "
          "how lyrics, timing, looks and export fit together. Use the arrow keys or Next.",
          {}, {} },
        { "1. Write the script",
          "Every line becomes one cue on screen: type a line and press Return, or paste a whole verse. Right-click a line to "
          "mark where a section starts, emphasise or hold a word, or split a line that goes by too fast.",
          region(0), showScript },
        { "2. Time it to the song",
          "Click Start timing, play your DAW and tap Down Arrow (or Tap) as each line is sung. Tools can move every cue, snap "
          "them to the beat or to the vocals heard while playing. Right-click the ruler to add a drop.",
          region(3), {} },
        { "3. Watch it live",
          "The preview shows what you will export. The frame menu switches to 9:16, 1:1 or 4:5 with platform safe areas; "
          "LOAD shows how heavy the look is, and Auto drafts the preview while you drag.",
          region(1), {} },
        { "4. The look stack",
          "Design lists every part of a look in the order it is built: Words, Colour, Medium, Artwork, Light, Lens, Scene & "
          "frame, then Movement. A lit dot means that effect is on; click it to bypass, Alt-click to solo. Search finds any control.",
          region(2), showDesign(DesignPanel::stackPageId) },
        { "Words",
          "Type & layout sets the typeface, size and wrapping. Controls that currently do nothing say why, and clicking the "
          "hint fixes it. Right-click any control to reset it, pulse it on the beat or make it follow the bass.",
          region(2), showDesign(DesignPanel::pageId(LookPage::type)) },
        { "Colour",
          "The palette every medium and effect uses. Take the colours from your cover art and watch the "
          "contrast meter: Keep readable protects the words.",
          region(2), showDesign(DesignPanel::pageId(LookPage::colour)) },
        { "5. Looks",
          "Looks opens a gallery drawn with your own lyric: whole looks, recipes that combine effects, and single stages "
          "(a Lens, a palette) to put on top of yours. Hover to try one, click to use it; your DAW's undo takes it back.",
          [this] { return looksButton.getBounds().expanded(4); }, {} },
        { "6. Snapshots and Blend",
          "Each box is a snapshot: a complete look. Right-click one to duplicate, vary, copy a stage or compare. Blend moves "
          "between them, from DAW automation or from the Blend lane on the timeline; diamonds there preview each transition.",
          [this] { return blendBar.getBounds(); }, {} },
        { "7. Export",
          "Export video checks the project before you bounce (timing, readability, frame, render time), then renders the "
          "video alongside your DAW's offline bounce, frame-perfect.",
          [this] { return exportButton.getBounds(); }, {} },
        { "Now make it yours",
          "Project > Quick start walks through a whole video in six steps. Save your looks from the Looks gallery and every "
          "snapshot at once with Project > Save as template.",
          {}, [this] { inspector.showPage(DesignPanel::stackPageId); } },
    };
    tour = std::make_unique<NewcomerTour>(std::move(steps));
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    tour->onFinished = [safe]
    {
        if (safe == nullptr) return;
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr) return;
            safe->tour.reset();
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
    bool tagged = false;
    for (const auto& event : manager.getEvents()) tagged = tagged || event.section.isNotEmpty();
    if (!tagged && !lyricEditor.suggestSectionsFromRepeats())
    {
        hoverHelp.showNotice("Tag sections first: right-click the first line of each section in the script");
        return;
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
    if (runs.empty())
    {
        hoverHelp.showNotice("Time the lines first: each section's snapshot starts where its first line is sung");
        return;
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
    // The Blend lane moves to each section's snapshot just before it starts.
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
    manager.setBlendLane(keys, true);
    timeline.refreshEvents();
    hoverHelp.showNotice("Each section has its own snapshot (" + kinds.joinIntoString(", ")
                         + "). Click one above to change it; the Blend lane on the timeline moves between them.");
}

// --- Render cost meter ---------------------------------------------------------------------

RenderCostMeter::RenderCostMeter()
{
    setTitle("Render cost");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Render cost: how heavy this look is to draw. It appears once the preview has drawn a frame.");
}

void RenderCostMeter::update(double busyMs, const RenderCost& lastFrame, float quality)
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

// --- Timing tools -------------------------------------------------------------------------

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

void LyricVSTAudioProcessorEditor::showTimingTools()
{
    const auto& events = processor.getLyricManager().getEvents();
    int timed = 0;
    for (const auto& event : events) timed += event.startTime >= 0.0 ? 1 : 0;
    const auto onsets = processor.getOnsets();
    juce::PopupMenu menu, nudge;
    menu.setLookAndFeel(&lookAndFeel);
    nudge.addItem(1, "Earlier by 0.25 s");
    nudge.addItem(2, "Earlier by 0.1 s");
    nudge.addItem(3, "Earlier by 0.05 s");
    nudge.addSeparator();
    nudge.addItem(4, "Later by 0.05 s");
    nudge.addItem(5, "Later by 0.1 s");
    nudge.addItem(6, "Later by 0.25 s");
    menu.addSectionHeader("Every timed cue");
    menu.addSubMenu("Move all cues", nudge, timed > 0);
    menu.addItem(10, hostTempoKnown ? "Snap to the nearest beat (" + juce::String(juce::roundToInt(hostBpm)) + " BPM)"
                                    : juce::String("Snap to the nearest beat (play the DAW once for its tempo)"),
                 timed > 0 && hostTempoKnown);
    menu.addItem(11, "Snap to the nearest half beat", timed > 0 && hostTempoKnown);
    menu.addItem(12, "Snap to the vocals heard during playback (" + juce::String((int)onsets.size()) + " heard)",
                 timed > 0 && !onsets.empty());
    menu.addItem(13, "Forget the heard vocals", !onsets.empty());
    menu.addSeparator();
    menu.addSectionHeader("Recording");
    menu.addItem(20, "Time word by word...", !events.empty());
    menu.addItem(21, "Clear all timing...", timed > 0);
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&clearTimingButton), [safe](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        static constexpr double nudges[] { 0.0, -0.25, -0.1, -0.05, 0.05, 0.1, 0.25 };
        if (choice >= 1 && choice <= 6) safe->nudgeAllCues(nudges[choice]);
        else if (choice == 10) safe->snapCuesToBeat(1.0);
        else if (choice == 11) safe->snapCuesToBeat(0.5);
        else if (choice == 12) safe->snapCuesToOnsets();
        else if (choice == 13) { safe->processor.clearOnsets(); safe->hoverHelp.showNotice("Forgot the heard vocals"); }
        else if (choice == 20) safe->timeWordByWord();
        else if (choice == 21) safe->confirmClearTiming();
    });
}

void LyricVSTAudioProcessorEditor::nudgeAllCues(double seconds)
{
    auto& manager = processor.getLyricManager();
    std::vector<double> starts;
    for (const auto& event : manager.getEvents())
        starts.push_back(event.startTime >= 0.0 ? juce::jmax(0.0, event.startTime + seconds) : -1.0);
    manager.setTimings(starts);
    timeline.refreshEvents();
    lyricEditor.rebuild();
    hoverHelp.showNotice("Moved every cue " + juce::String(std::abs(seconds), 2) + " s " + (seconds < 0.0 ? "earlier" : "later"));
}

void LyricVSTAudioProcessorEditor::snapCuesToBeat(double beats)
{
    if (!hostTempoKnown || hostBpm <= 1.0) return;
    // The host's grid: its quarter-note position at a known song time.
    const double secondsPerBeat = 60.0 / hostBpm;
    auto& manager = processor.getLyricManager();
    std::vector<double> starts;
    int moved = 0;
    for (const auto& event : manager.getEvents())
    {
        if (event.startTime < 0.0) { starts.push_back(-1.0); continue; }
        const double ppq = hostPpq + (event.startTime - hostTime) / secondsPerBeat;
        const double snapped = std::round(ppq / beats) * beats;
        const double time = juce::jmax(0.0, hostTime + (snapped - hostPpq) * secondsPerBeat);
        moved += std::abs(time - event.startTime) > 1.0e-3 ? 1 : 0;
        starts.push_back(time);
    }
    manager.setTimings(starts);
    timeline.refreshEvents();
    lyricEditor.rebuild();
    hoverHelp.showNotice("Snapped " + juce::String(moved) + " cues to the nearest " + (beats < 1.0 ? "half beat" : "beat")
                         + " at " + juce::String(juce::roundToInt(hostBpm)) + " BPM");
}

void LyricVSTAudioProcessorEditor::snapCuesToOnsets()
{
    const auto onsets = processor.getOnsets();
    if (onsets.empty()) return;
    auto& manager = processor.getLyricManager();
    std::vector<double> starts;
    int moved = 0;
    double totalShift = 0.0;
    for (const auto& event : manager.getEvents())
    {
        if (event.startTime < 0.0) { starts.push_back(-1.0); continue; }
        // The nearest heard onset within a quarter second; otherwise unchanged.
        double best = event.startTime, bestDistance = 0.25;
        for (const double onset : onsets)
            if (const double distance = std::abs(onset - event.startTime); distance < bestDistance)
            {
                bestDistance = distance;
                best = onset;
            }
        if (std::abs(best - event.startTime) > 1.0e-3) { ++moved; totalShift += std::abs(best - event.startTime); }
        starts.push_back(best);
    }
    if (moved == 0)
    {
        hoverHelp.showNotice("No heard vocal starts close to your cues: nothing moved");
        return;
    }
    // A suggestion, never automatic: say what will move before moving it.
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::QuestionIcon, "Snap cues to the vocals?",
        "Move " + juce::String(moved) + " cues to the vocal starts heard during playback (on average "
            + juce::String(totalShift / moved, 2) + " s each)? Host undo puts them back.",
        this, juce::ModalCallbackFunction::create([safe, starts, moved](int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->processor.getLyricManager().setTimings(starts);
            safe->timeline.refreshEvents();
            safe->lyricEditor.rebuild();
            safe->hoverHelp.showNotice("Moved " + juce::String(moved) + " cues to the heard vocals");
        }));
}

void LyricVSTAudioProcessorEditor::timeWordByWord()
{
    juce::Component::SafePointer<LyricVSTAudioProcessorEditor> safe(this);
    juce::NativeMessageBox::showOkCancelBox(juce::AlertWindow::QuestionIcon, "Time word by word?",
        "Every word becomes its own cue (host undo restores the lines and their timing). Timing is then armed: play the "
        "DAW and tap Down Arrow, or the Tap button, on each word.",
        this, juce::ModalCallbackFunction::create([safe](int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->lyricEditor.commitPendingText();
            safe->processor.getLyricManager().splitWords();
            safe->lyricEditor.rebuild();
            safe->timeline.refreshEvents();
            safe->setTimingArmed(true);
            safe->resized();
        }));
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
    if (events.empty()) items.push_back({ "The script is empty: add lyrics first", Level::warning });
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
    const auto bank = processor.getBlendBank();
    if (bank->slots.size() >= 2)
        items.push_back({ processor.getLyricManager().isFollowingBlendLane()
                              ? "Blend follows the lane drawn on lyricVST's timeline"
                              : "Blend follows your DAW's automation: write it before bouncing", Level::info });
    items.push_back({ "Then bounce the song offline in your DAW: the video renders during the bounce", Level::info });
    exportPanel.setChecklist(std::move(items));
}

// --- Quick start and tips ------------------------------------------------------------------

void LyricVSTAudioProcessorEditor::setQuickStartOpen(bool open)
{
    showQuickStart = open;
    if (open)
    {
        setGalleryOpen(false);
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
