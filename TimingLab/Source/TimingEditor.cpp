#include "ClipAudio.h"
#include "TimingEditor.h"
#include "AboutNotices.h"
#include "AppHost.h"
#include "AppProject.h"
#include "AudioVisual.h"
#include "Edition.h"
#include "FontLibrary.h"
#include "FrameFormats.h"
#include "TimingRender.h"
#include "PresetBlend.h"
#include "TimingLooks.h"
#include "LookLibrary.h"
#include "VideoReader.h"
#include <cmath>
#include <map>

using namespace TimingIds;

namespace
{
constexpr int appBarHeight = 52, statusHeight = 30, stageBarHeight = 42, inspectorHeaderHeight = 40, divider = 1;

juce::String showInFolder()
{
   #if JUCE_WINDOWS
    return "File Explorer";
   #else
    return "Finder";
   #endif
}
}

// --- The meters -------------------------------------------------------------------------------------------------

void TimingMeters::setLevels(float bass, float mid, float treble, bool running)
{
    const float targets[] { bass, mid, treble };
    bool moved = running != transportRunning;
    transportRunning = running;
    for (int i = 0; i < 3; ++i)
    {
        const float target = juce::jlimit(0.0f, 1.0f, targets[i]);
        levels[i] += (target - levels[i]) * (target > levels[i] ? 0.32f : 0.13f);
        const float pixels = juce::jmax(1.0f, (float)(getWidth() - 24) / 3.0f - 34.0f);
        moved = moved || std::abs(levels[i] - painted[i]) * pixels >= 0.5f;
    }
    if (moved) repaint();
}

void TimingMeters::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    const char* labels[] { "LOW", "MID", "HIGH" };
    const int gap = 12;
    const int segment = (bounds.getWidth() - gap * 2) / 3;
    for (int i = 0; i < 3; ++i)
    {
        painted[i] = levels[i];
        auto area = bounds.removeFromLeft(segment);
        if (i < 2) bounds.removeFromLeft(gap);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::overline().withHeight(9.0f));
        g.drawText(labels[i], area.removeFromLeft(32), juce::Justification::centredLeft, false);
        const auto meter = area.withSizeKeepingCentre(area.getWidth(), 4).toFloat();
        g.setColour(LyricTheme::border);
        g.fillRoundedRectangle(meter, 2.0f);
        g.setColour((transportRunning ? LyricTheme::audio : LyricTheme::subtle).withAlpha(0.9f));
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * levels[i]), 2.0f);
    }
}

// --- Construction ------------------------------------------------------------------------------------------------

TimingEditor::TimingEditor(LyricVSTAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), context(p, media, hoverHelp),
      scripts(context, p.getLyricManager()), timeline(context), clipWindow(context), projectWindow(context)
{
    setLookAndFeel(&lookAndFeel);
    setResizable(true, true);
    setResizeLimits(1000, 660, 4096, 2600);
    setWantsKeyboardFocus(true);

    // The app bar.
    LyricTheme::setStyle(projectButton, LyricTheme::ButtonStyle::quiet, "project");
    projectButton.setTooltip("Media, looks and preset banks, clearing all timing, recent projects");
    projectButton.onClick = [this] { showProjectMenu(); };
    LyricTheme::setStyle(importButton, LyricTheme::ButtonStyle::secondary, "plus");
    importButton.setTooltip("Bring in video files (and a song) (Command-I)");
    importButton.onClick = [this] { importMedia(); };
    LyricTheme::setStyle(looksButton, LyricTheme::ButtonStyle::secondary, "looks");
    looksButton.setTooltip("The Looks library: dress the selected clips in a look");
    looksButton.onClick = [this] { openLooks(false); };
    LyricTheme::setStyle(exportButton, LyricTheme::ButtonStyle::primary, "export");
    exportButton.setTooltip("Render the video (Command-Shift-E)");
    exportButton.onClick = [this] { openExportPanel(); };
    qualityLabel.setText("Preview quality", juce::dontSendNotification);
    qualityLabel.setFont(LyricTheme::Type::label());
    qualityLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
    qualityLabel.setJustificationType(juce::Justification::centredRight);
    qualitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    qualitySlider.setScrollWheelEnabled(false);
    qualitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 46, 22);
    qualitySlider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
    qualitySlider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
    qualitySlider.setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
    qualitySlider.setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::canvas);
    qualitySlider.setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
    qualitySlider.setTitle("Preview quality");
    qualitySlider.setTooltip("How sharp the preview is (lower is quicker). The export is always full quality.");
    qualityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.getAPVTS(), "render_scale", qualitySlider);
    qualitySlider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
    qualitySlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
    qualitySlider.updateText();
    LyricTheme::setStyle(autoQualityButton, LyricTheme::ButtonStyle::toggle);
    autoQualityButton.setClickingTogglesState(true);
    autoQualityButton.setToggleState(true, juce::dontSendNotification);
    autoQualityButton.setTooltip("Auto: a quicker preview while you drag or edit, full again when you stop");
    // Two magnets: the playhead's (to clips' starts and ends), and the beat's
    // (moved clips, their edges and transitions to the song's beats).
    LyricTheme::setStyle(magnetButton, LyricTheme::ButtonStyle::toggle, "magnet");
    magnetButton.setClickingTogglesState(true);
    magnetButton.setTitle("Playhead magnet");
    magnetButton.setToggleState((bool)processor.getProject().getSetting("playheadSnap", true), juce::dontSendNotification);
    magnetButton.setTooltip("Snap the playhead to clips: clicked or dragged on the ruler, it goes to a clip's start or end "
                            "when near one (hold Alt to put it anywhere)");
    magnetButton.onClick = [this] { setPlayheadSnap(magnetButton.getToggleState()); };
    LyricTheme::setStyle(beatMagnetButton, LyricTheme::ButtonStyle::toggle, "magnet");
    beatMagnetButton.setButtonText("BPM");
    beatMagnetButton.setClickingTogglesState(true);
    beatMagnetButton.setTitle("Beat magnet");
    beatMagnetButton.setToggleState((bool)processor.getProject().getSetting("beatSnap", true), juce::dontSendNotification);
    beatMagnetButton.setTooltip("Snap to the beat: clips, their edges and transitions land on the song's beats when moved "
                                "(hold Alt to place one freely). The tempo is found when a song is imported.");
    beatMagnetButton.onClick = [this] { setBeatSnap(beatMagnetButton.getToggleState()); };
    for (auto* component : std::initializer_list<juce::Component*> { &projectButton, &importButton, &looksButton, &magnetButton, &beatMagnetButton, &exportButton,
                                                                       &qualityLabel, &qualitySlider, &autoQualityButton })
        addAndMakeVisible(component);
    LyricTheme::setStyle(moveButton, LyricTheme::ButtonStyle::toggle, "move", true);
    moveButton.setClickingTogglesState(false);
    moveButton.setTitle("Move tool");
    moveButton.setTooltip("Move tool: click a clip or a subject on the preview, then drag it, its corners (scale), "
                          "its sides (stretch) or the circle above it (rotate)");
    moveButton.onClick = [this] { setMoveTool(!moveButton.getToggleState()); };
    addAndMakeVisible(moveButton);
    transformTool.keysTaken = [this] { return timingArmed; };

    // The panels.
    addAndMakeVisible(scripts);
    for (auto* button : { &lyricTimingButton, &mediaTimingButton })
    {
        LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::record, "record");
        button->setTooltip("Arm timing, play, then tap Down Arrow at each moment the next line or clip should start");
        button->onClick = [this] { setTimingArmed(!timingArmed); };
    }
    for (auto* hint : { &lyricHint, &mediaHint })
    {
        hint->setFont(LyricTheme::Type::caption());
        hint->setColour(juce::Label::textColourId, LyricTheme::subtle);
        hint->setBorderSize(juce::BorderSize<int>(0));
    }
    scripts.getLyricEditor().setToolRow(&lyricTimingButton, &lyricHint);
    scripts.getMediaEditor().setToolRow(&mediaTimingButton, &mediaHint);
    scripts.onTabChanged = [this](int) { updateTiming(); };
    addAndMakeVisible(preview);
    timeline.onChooseSong = [this] { chooseSong(); };
    context.editClips = [this](const juce::String& command)
    {
        if (command == "cut") copyClips(true);
        else if (command == "copy") copyClips(false);
        else if (command == "paste") pasteClips();
        else if (command == "duplicate") duplicateClips();
        else if (command == "quantize") quantizeClips();
        else if (command == "split") splitClips();
        else if (command == "copySettings") copyClipSettings();
        else if (command == "pasteSettings") pasteClipSettings();
    };
    timeline.onRemoveSong = [this] { if (auto* app = processor.getAppHost()) app->removeAudio(); };
    addAndMakeVisible(timeline);
    inspectorTabs.setGroupStart(ClipWindow::tabCount);
    inspectorTabs.setShortTitles({ "Effects", "Position", "Transitions", "Design", "Masking" });
    inspectorTabs.onChange = [this](int tab)
    {
        if (showQuickStart) setQuickStartOpen(false); // A tab clicked: that tab, in its place.
        showInspector(tab);
    };
    addAndMakeVisible(inspectorTabs);
    clipWindow.setTabsShown(false);
    projectWindow.setTabsShown(false);
    clipWindow.onPickColour = [this](const ColourSpec& spec) { openColourPicker(spec); };
    clipWindow.onBrowseFonts = [this](DesignPanel& panel) { openFontBrowser(panel); };
    clipWindow.onBrowseSpamFonts = [this](DesignPanel& panel) { openFontBrowser(panel, true); };
    projectWindow.onPickColour = [this](const ColourSpec& spec) { openColourPicker(spec); };
    projectWindow.onChooseLut = [this] { chooseLut(); };
    addAndMakeVisible(clipWindow);

    // The panels' edges, to resize them.
    loadPanelSizes();
    const auto resizeBy = [this](PanelDivider& edge, int& size, std::function<int()> current, std::function<int(int)> sized)
    {
        addAndMakeVisible(edge);
        edge.onStart = [this, current] { sizeAtDragStart = current(); };
        edge.onDrag = [this, &size, sized](int moved)
        {
            size = sized(moved);
            resized();
            repaint();
        };
        edge.onEnd = [this] { savePanelSizes(); };
        edge.onReset = [this, &size]
        {
            size = -1;
            resized();
            repaint();
            savePanelSizes();
        };
    };
    resizeBy(timelineDivider, timelineSize, [this] { return timeline.getHeight(); },
             [this](int moved) { return clampedTimeline(sizeAtDragStart - moved); });
    resizeBy(leftDivider, leftSize, [this] { return scripts.getWidth(); },
             [this](int moved) { return clampedLeft(sizeAtDragStart + moved); });
    resizeBy(rightDivider, rightSize, [this] { return clipWindow.getWidth(); },
             [this](int moved) { return clampedRight(sizeAtDragStart - moved); });
    addChildComponent(projectWindow);

    // The transport.
    LyricTheme::setStyle(playButton, LyricTheme::ButtonStyle::secondary, "play");
    playButton.getProperties().set("iconOnly", true);
    playButton.getProperties().set("accentIcon", true);
    playButton.setTitle("Play");
    playButton.setTooltip("Play or pause (Space)");
    const struct { juce::TextButton* button; const char* icon; const char* title; const char* tip; } transport[] {
        { &rewindButton, "rewind", "Rewind", "Rewind: a second back a click, on and on while held (Shift: to the start)" },
        { &backButton, "stepBack", "Back one frame", "Back one frame (Left Arrow; Shift: ten)" },
        { &forwardButton, "stepForward", "Forward one frame", "Forward one frame (Right Arrow; Shift: ten)" },
        { &fastButton, "fastForward", "Fast forward", "Fast forward: a second on a click, on and on while held (Shift: to the end)" } };
    for (const auto& item : transport)
    {
        LyricTheme::setStyle(*item.button, LyricTheme::ButtonStyle::secondary, item.icon);
        item.button->getProperties().set("iconOnly", true);
        item.button->setTitle(item.title);
        item.button->setTooltip(item.tip);
        item.button->setWantsKeyboardFocus(false);
        addAndMakeVisible(*item.button);
    }
    rewindButton.setRepeatSpeed(350, 60);
    fastButton.setRepeatSpeed(350, 60);
    rewindButton.onClick = [this] { shuttle(-1, juce::ModifierKeys::currentModifiers.isShiftDown()); };
    fastButton.onClick = [this] { shuttle(1, juce::ModifierKeys::currentModifiers.isShiftDown()); };
    backButton.onClick = [this] { stepFrames(juce::ModifierKeys::currentModifiers.isShiftDown() ? -10 : -1); };
    forwardButton.onClick = [this] { stepFrames(juce::ModifierKeys::currentModifiers.isShiftDown() ? 10 : 1); };
    playButton.setWantsKeyboardFocus(false);
    playButton.onClick = [this]
    {
        auto* app = processor.getAppHost();
        if (app == nullptr) return;
        if (!app->canPlay()) chooseSong();
        else app->setPlaying(!app->isPlaying());
    };
    timeLabel.setFont(LyricTheme::ui(12.5f, true));
    timeLabel.setColour(juce::Label::textColourId, LyricTheme::text);
    tempoLabel.setText("BPM", juce::dontSendNotification);
    tempoLabel.setFont(LyricTheme::Type::caption());
    tempoLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
    tempoLabel.setJustificationType(juce::Justification::centredRight);
    tempoEditor.setTooltip("The song's tempo, for the beat effects (Project Design > Movement); empty: 120");
    tempoEditor.setInputRestrictions(6, "0123456789.");
    tempoEditor.setJustification(juce::Justification::centred);
    tempoEditor.onReturnKey = [this] { applyTempo(); grabKeyboardFocus(); };
    tempoEditor.onFocusLost = [this] { applyTempo(); };
    if (auto* app = processor.getAppHost())
    {
        monitorVolume = std::make_unique<MonitorVolume>(*app);
        addAndMakeVisible(*monitorVolume);
        seenDetections = app->getTempoDetections();
        wasDetecting = app->isDetectingTempo();
        updateTempo();
    }
    LyricTheme::setStyle(focusButton, LyricTheme::ButtonStyle::quiet, "focus");
    focusButton.setTooltip("The preview alone, as large as the window allows (Escape returns)");
    focusButton.onClick = [this] { setFocusMode(!focusMode); };
    for (auto* component : std::initializer_list<juce::Component*> { &playButton, &timeLabel, &tempoLabel, &tempoEditor, &focusButton })
        addAndMakeVisible(component);

    // The status bar.
    hoverHelp.setDefaultText("Import video into the Media script's slots, time it with Down Arrow; style each clip in Clip Effects");
    addAndMakeVisible(hoverHelp);
    addAndMakeVisible(meters);
    loadLabel.setFont(LyricTheme::Type::caption());
    loadLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
    loadLabel.setJustificationType(juce::Justification::centredRight);
    loadLabel.setTooltip("How busy the preview keeps the computer (lower Preview quality if it is high)");
    addAndMakeVisible(loadLabel);
    LyricTheme::setStyle(aboutButton, LyricTheme::ButtonStyle::quiet, "info");
    aboutButton.setTooltip("Version, credits and licenses");
    aboutButton.onClick = [] { AboutNotices::showAbout(); };
    addAndMakeVisible(aboutButton);

    // The export page.
    exportPanel.setProcessor(&processor);
    exportPanel.onBack = [this]
    {
        showExport = false;
        exportPanel.setVisible(false);
        resized();
        repaint();
    };
    addChildComponent(exportPanel);

    // What the window's parts ask of it.
    context.importVideos = [this](const juce::Array<juce::File>& files, const juce::String& layerId, int index, double start)
    {
        importVideos(files, layerId, index, start);
    };
    context.chooseVideos = [this](const juce::String& layerId, int index) { chooseVideos(layerId, index); };
    context.showClipTab = [this](int tab) { showInspector(tab); };
    context.showProjectTab = [this](int tab) { showInspector(ClipWindow::tabCount + tab); };
    context.maskClip = [this](const juce::String& clipId) { startMasking(clipId); };
    context.shownFrameOf = [this](const juce::String& clipId, double time, juce::int64& frame) { return preview.shownFrameOf(clipId, time, frame); };
    context.openLooks = [this](bool save) { openLooks(save); };
    context.pickKeyColour = [this] { startKeyPicker(); };
    keyPicker.onDone = [this]
    {
        pickingKey = false;
        juce::Component::SafePointer<TimingEditor> safe(this);
        // (After the click that picked: the overlay goes then.)
        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->grabKeyboardFocus(); });
    };
    context.showScript = [this](int tab) { scripts.showTab(tab); };
    context.openSubdivide = [this]
    {
        scripts.showTab(ScriptPanel::mediaTab);
        scripts.getMediaEditor().openSubdivide();
    };
    context.addChangeListener(this);
    processor.getProject().addChangeListener(this);

    // A project of video starts on the media script; one of lyrics alone, on the lyric script.
    bool hasVideo = false, hasLyrics = false;
    for (const auto& layer : processor.getProject().getLayers())
    {
        hasVideo = hasVideo || (TimingProject::kindOf(layer) == LayerKind::video && layer.getNumChildren() > 0);
        hasLyrics = hasLyrics || (TimingProject::kindOf(layer) == LayerKind::text && layer.getNumChildren() > 0);
    }
    scripts.showTab(hasLyrics && !hasVideo ? ScriptPanel::lyricTab : ScriptPanel::mediaTab);
    setUpQuickStart();
    showInspector(0);
    setSize(1440, 900);
    updateTiming();
    addMouseListener(this, true);
    startTimerHz(30);
}

TimingEditor::~TimingEditor()
{
    stopSubtitleThread();
    stopTimer();
    removeMouseListener(this);
    processor.getProject().removeChangeListener(this);
    context.removeChangeListener(this);
    context.importVideos = nullptr;
    context.chooseVideos = nullptr;
    context.showClipTab = context.showProjectTab = nullptr;
    context.maskClip = nullptr;
    context.shownFrameOf = nullptr;
    context.openLooks = nullptr;
    context.pickKeyColour = nullptr;
    context.showScript = nullptr;
    context.openSubdivide = nullptr;
    preview.setOverlay(nullptr);
    looksOverlay.reset();
    fontsOverlay.reset();
    colourPicker.reset();
    qualityAttachment.reset();
    setLookAndFeel(nullptr);
}

void TimingEditor::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &processor.getProject())
    {
        lastInteractionMs = juce::Time::getMillisecondCounterHiRes();
        context.pruneSelection();
        magnetButton.setToggleState((bool)processor.getProject().getSetting("playheadSnap", true), juce::dontSendNotification);
        beatMagnetButton.setToggleState((bool)processor.getProject().getSetting("beatSnap", true), juce::dontSendNotification);
    }
    updateTiming();
}

// --- Layout -------------------------------------------------------------------------------------------------------

// --- Resizing the panels -------------------------------------------------------------------------------------

namespace
{
constexpr int minimumTimeline = 150, minimumStage = 200, minimumStageWidth = 360, minimumLeft = 210, minimumRight = 300;
constexpr int dividerGrab = 8; // How wide a divider is to grab (over the hair between the panels).
}

TimingEditor::PanelDivider::PanelDivider(bool acrossTheWindow) : horizontal(acrossTheWindow)
{
    setMouseCursor(horizontal ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor);
    setRepaintsOnMouseActivity(true);
    setTooltip(juce::String("Drag to resize the panels (double-click: back to their usual size)"));
}

void TimingEditor::PanelDivider::paint(juce::Graphics& g)
{
    if (!dragging && !isMouseOver()) return;
    g.setColour(LyricTheme::accent.withAlpha(dragging ? 0.9f : 0.55f));
    const auto line = horizontal ? getLocalBounds().withSizeKeepingCentre(getWidth(), 2) : getLocalBounds().withSizeKeepingCentre(2, getHeight());
    g.fillRect(line);
}

void TimingEditor::PanelDivider::mouseDown(const juce::MouseEvent&)
{
    dragging = true;
    if (onStart) onStart();
    repaint();
}

void TimingEditor::PanelDivider::mouseDrag(const juce::MouseEvent& e)
{
    if (onDrag) onDrag(horizontal ? e.getDistanceFromDragStartY() : e.getDistanceFromDragStartX());
}

void TimingEditor::PanelDivider::mouseUp(const juce::MouseEvent&)
{
    dragging = false;
    if (onEnd) onEnd();
    repaint();
}

void TimingEditor::PanelDivider::mouseDoubleClick(const juce::MouseEvent&)
{
    if (onReset) onReset();
}

int TimingEditor::clampedTimeline(int wanted) const
{
    const int room = getHeight() - appBarHeight - statusHeight - 3 * divider - stageBarHeight - minimumStage;
    return juce::jlimit(minimumTimeline, juce::jmax(minimumTimeline, room), wanted);
}

int TimingEditor::clampedLeft(int wanted) const
{
    const int otherSide = rightSize > 0 ? clampedRight(rightSize) : minimumRight;
    return juce::jlimit(minimumLeft, juce::jmax(minimumLeft, getWidth() - otherSide - minimumStageWidth - 2 * divider), wanted);
}

int TimingEditor::clampedRight(int wanted) const
{
    const int otherSide = leftSize > 0 ? juce::jmax(minimumLeft, leftSize) : minimumLeft;
    return juce::jlimit(minimumRight, juce::jmax(minimumRight, getWidth() - otherSide - minimumStageWidth - 2 * divider), wanted);
}

void TimingEditor::setPanelSizes(int timelineHeight, int leftWidth, int rightWidth)
{
    timelineSize = timelineHeight;
    leftSize = leftWidth;
    rightSize = rightWidth;
    resized();
    repaint();
}

// Kept for the user (not the project), in the app's own settings folder; only in the app itself.
static std::unique_ptr<juce::PropertiesFile> panelSizesFile()
{
    if (!juce::JUCEApplicationBase::isStandaloneApp()) return nullptr;
    juce::PropertiesFile::Options options;
    options.applicationName = Edition::productName;
    options.folderName = juce::String("Hainstorm/") + Edition::libraryFolder;
    options.filenameSuffix = ".layout";
    options.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile>(options);
}

void TimingEditor::loadPanelSizes()
{
    if (const auto file = panelSizesFile())
    {
        timelineSize = file->getIntValue("timeline", -1);
        leftSize = file->getIntValue("left", -1);
        rightSize = file->getIntValue("right", -1);
    }
}

void TimingEditor::savePanelSizes()
{
    if (const auto file = panelSizesFile())
    {
        file->setValue("timeline", timelineSize);
        file->setValue("left", leftSize);
        file->setValue("right", rightSize);
        file->saveIfNeeded();
    }
}

TimingEditor::Regions TimingEditor::regions() const
{
    Regions r;
    auto bounds = getLocalBounds();
    r.appBar = bounds.removeFromTop(appBarHeight);
    bounds.removeFromTop(divider);
    r.status = bounds.removeFromBottom(statusHeight);
    bounds.removeFromBottom(divider);
    if (focusMode)
    {
        r.stage = bounds;
        r.stageBar = bounds.removeFromBottom(stageBarHeight);
        r.preview = bounds;
        return r;
    }
    r.timeline = bounds.removeFromBottom(timelineSize > 0 ? clampedTimeline(timelineSize)
                                                         : juce::jlimit(210, 380, juce::roundToInt(bounds.getHeight() * 0.37)));
    bounds.removeFromBottom(divider);
    r.left = bounds.removeFromLeft(leftSize > 0 ? clampedLeft(leftSize) : juce::jlimit(250, 330, juce::roundToInt(bounds.getWidth() * 0.21)));
    bounds.removeFromLeft(divider);
    r.right = bounds.removeFromRight(rightSize > 0 ? clampedRight(rightSize)
                                                   : juce::jlimit(330, 400, juce::roundToInt(bounds.getWidth() * 0.27)));
    bounds.removeFromRight(divider);
    r.stage = bounds;
    r.stageBar = bounds.removeFromBottom(stageBarHeight);
    bounds.removeFromBottom(divider);
    r.preview = bounds;
    r.scripts = r.left;
    auto right = r.right;
    r.inspectorHeader = right.removeFromTop(inspectorHeaderHeight);
    r.inspector = right;
    return r;
}

void TimingEditor::resized()
{
    const auto r = regions();
    if (looksOverlay != nullptr) looksOverlay->setBounds(getLocalBounds());
    if (fontsOverlay != nullptr) fontsOverlay->setBounds(getLocalBounds());
    if (colourPicker != nullptr) colourPicker->setBounds(getLocalBounds());
    exportPanel.setBounds(getLocalBounds());
    const bool main = !showExport;
    for (auto* component : std::initializer_list<juce::Component*> { &scripts, &timeline, &inspectorTabs })
        component->setVisible(main && !focusMode);
    clipWindow.setVisible(main && !focusMode && !showQuickStart && inspectorTabs.getCurrent() < ClipWindow::tabCount);
    projectWindow.setVisible(main && !focusMode && !showQuickStart && inspectorTabs.getCurrent() >= ClipWindow::tabCount);
    quickStartViewport.setVisible(main && !focusMode && showQuickStart);
    for (auto* component : std::initializer_list<juce::Component*> { &preview, &moveButton, &rewindButton, &backButton, &playButton, &forwardButton,
                                                                       &fastButton, &timeLabel, &tempoLabel, &tempoEditor, &focusButton,
                                                                       &hoverHelp, &meters, &loadLabel, &aboutButton })
        component->setVisible(main);
    if (monitorVolume != nullptr) monitorVolume->setVisible(main);
    for (auto* component : std::initializer_list<juce::Component*> { &projectButton, &importButton, &looksButton, &magnetButton, &beatMagnetButton, &exportButton,
                                                                       &qualityLabel, &qualitySlider, &autoQualityButton })
        component->setVisible(main);
    for (auto* edge : { &timelineDivider, &leftDivider, &rightDivider }) edge->setVisible(main && !focusMode);
    if (!main) return;

    layOutAppBar(r.appBar);
    if (!focusMode)
    {
        timelineDivider.setBounds(0, r.timeline.getY() - divider - dividerGrab / 2, getWidth(), dividerGrab);
        leftDivider.setBounds(r.left.getRight() - dividerGrab / 2, r.left.getY(), dividerGrab, r.left.getHeight());
        rightDivider.setBounds(r.right.getX() - divider - dividerGrab / 2, r.right.getY(), dividerGrab, r.right.getHeight());
        for (auto* edge : { &timelineDivider, &leftDivider, &rightDivider }) edge->toFront(false);
    }
    scripts.setBounds(r.scripts);
    preview.setBounds(r.preview);
    {
        // The move tool's icon, in the bottom left corner of the frame.
        const auto frame = preview.getBaseFrameArea() + preview.getPosition(); // (Not zoomed: it stays in its corner.)
        moveButton.setBounds(frame.getX() + 6, frame.getBottom() - 34, 28, 28);
        moveButton.toFront(false);
    }
    layOutStageBar(r.stageBar);
    inspectorTabs.setBounds(r.inspectorHeader);
    clipWindow.setBounds(r.inspector);
    projectWindow.setBounds(r.inspector);
    quickStartViewport.setBounds(r.inspector);
    quickStart.setSize(juce::jmax(100, quickStartViewport.getMaximumVisibleWidth()), quickStart.getContentHeight());
    timeline.setBounds(r.timeline);

    auto status = r.status.reduced(12, 0);
    aboutButton.setBounds(status.removeFromRight(76).reduced(0, 4));
    status.removeFromRight(10);
    loadLabel.setBounds(status.removeFromRight(86));
    status.removeFromRight(12);
    meters.setBounds(status.removeFromRight(juce::jmin(240, status.getWidth() / 3)).reduced(0, 9));
    status.removeFromRight(16);
    hoverHelp.setBounds(status);
}

void TimingEditor::layOutAppBar(juce::Rectangle<int> bar)
{
    auto area = bar.reduced(12, 10);
    area.removeFromLeft(118); // The mark.
    projectButton.setBounds(area.removeFromLeft(96));
    area.removeFromLeft(6);
    importButton.setBounds(area.removeFromLeft(96));
    area.removeFromLeft(6);
    looksButton.setBounds(area.removeFromLeft(88));
    area.removeFromLeft(14);
    magnetButton.setBounds(area.removeFromLeft(40));
    area.removeFromLeft(4);
    beatMagnetButton.setBounds(area.removeFromLeft(74));
    exportButton.setBounds(area.removeFromRight(140));
    area.removeFromRight(16);
    autoQualityButton.setBounds(area.removeFromRight(58));
    area.removeFromRight(6);
    qualitySlider.setBounds(area.removeFromRight(juce::jmin(190, juce::jmax(80, area.getWidth() / 3))));
    area.removeFromRight(4);
    qualityLabel.setBounds(area.removeFromRight(juce::jmin(100, area.getWidth())));
}

void TimingEditor::layOutStageBar(juce::Rectangle<int> bar)
{
    auto area = bar.reduced(12, 7);
    for (auto* button : { &rewindButton, &backButton, &playButton, &forwardButton, &fastButton })
    {
        button->setBounds(area.removeFromLeft(button == &playButton ? 40 : 32));
        area.removeFromLeft(2);
    }
    area.removeFromLeft(10);
    timeLabel.setBounds(area.removeFromLeft(150));
    focusButton.setBounds(area.removeFromRight(86));
    area.removeFromRight(10);
    if (monitorVolume != nullptr) monitorVolume->setBounds(area.removeFromRight(juce::jmin(150, juce::jmax(80, area.getWidth() / 3))));
    area.removeFromRight(10);
    const bool tempoFits = area.getWidth() >= 96;
    tempoEditor.setVisible(tempoFits && !showExport);
    tempoLabel.setVisible(tempoFits && !showExport);
    if (tempoFits)
    {
        tempoEditor.setBounds(area.removeFromRight(54));
        tempoLabel.setBounds(area.removeFromRight(36));
    }
}

void TimingEditor::paint(juce::Graphics& g)
{
    if (showExport)
    {
        g.fillAll(LyricTheme::canvas);
        return;
    }
    // The hair dividers are the gaps between the panels.
    g.fillAll(LyricTheme::borderSoft);
    const auto r = regions();
    g.setColour(LyricTheme::panel);
    for (const auto& area : { r.appBar, r.stageBar, r.inspectorHeader }) g.fillRect(area);
    g.setColour(LyricTheme::canvas);
    g.fillRect(r.status);
    g.setColour(LyricTheme::borderSoft);
    if (!r.inspectorHeader.isEmpty()) g.fillRect(r.inspectorHeader.getX(), r.inspectorHeader.getBottom() - 1, r.inspectorHeader.getWidth(), 1);

    // The mark: the icon's bars, orchid to blue, and the product's short name.
    const float centreY = (float)r.appBar.getCentreY();
    juce::ColourGradient iconColours(LyricTheme::accentTop, 0.0f, centreY - 13.0f, LyricTheme::accentBottom, 0.0f, centreY + 13.0f, false);
    iconColours.addColour(0.45, LyricTheme::accent);
    g.setGradientFill(iconColours);
    const float heights[] { 9.0f, 19.0f, 26.0f, 14.0f };
    for (int i = 0; i < 4; ++i)
        g.fillRoundedRectangle(18.0f + (float)i * 5.0f, centreY - heights[i] * 0.5f, 2.6f, heights[i], 1.3f);
    g.setColour(LyricTheme::text);
    g.setFont(LyricTheme::Type::brand());
    g.drawText(Edition::title, 46, r.appBar.getY() + 9, 70, 19, juce::Justification::centredLeft, false);
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::Type::overline());
    g.drawText("HAINSTORM", 46, r.appBar.getY() + 28, 70, 13, juce::Justification::centredLeft, false);
    // A hair between Preview quality (only the preview) and Export.
    g.setColour(LyricTheme::border);
    g.fillRect(exportButton.getX() - 9, r.appBar.getY() + 14, 1, r.appBar.getHeight() - 28);
}

void TimingEditor::paintOverChildren(juce::Graphics& g)
{
    if (!fileDragOver) return;
    g.setColour(LyricTheme::accent.withAlpha(0.06f));
    g.fillRect(getLocalBounds());
    g.setColour(LyricTheme::accent);
    g.drawRect(getLocalBounds(), 2);
}

bool TimingEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::downKey) && !key.getModifiers().isAnyModifierKeyDown() && timingKeyPressed())
        return true;
    if (key == juce::KeyPress::escapeKey)
    {
        if (focusMode)
        {
            setFocusMode(false);
            return true;
        }
        if (timingArmed)
        {
            setTimingArmed(false);
            return true;
        }
    }
    if (key == juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0))
    {
        if (inspectorTabs.getCurrent() >= ClipWindow::tabCount) projectWindow.focusSearch();
        else
        {
            showInspector(0);
            clipWindow.focusSearch();
        }
        return true;
    }
    return false;
}

void TimingEditor::mouseDown(const juce::MouseEvent& e)
{
    auto* clicked = e.originalComponent;
    if (clicked == nullptr || (clicked != this && !isParentOf(clicked))) return;
    juce::Button* button = nullptr;
    for (auto* component = clicked; component != nullptr && component != this; component = component->getParentComponent())
        if (auto* asButton = dynamic_cast<juce::Button*>(component))
        {
            button = asButton;
            break;
        }
    if (button != nullptr)
    {
        if (!button->hasKeyboardFocus(true)) return;
        // Back to the panel around it that takes keys (a script's slots, the
        // timeline, a dialog), else the window.
        juce::Component* owner = this;
        for (auto* component = button->getParentComponent(); component != nullptr && component != this; component = component->getParentComponent())
            if (component->getWantsKeyboardFocus() && dynamic_cast<juce::Button*>(component) == nullptr)
            {
                owner = component;
                break;
            }
        owner->grabKeyboardFocus();
        return;
    }
    for (auto* component = clicked; component != nullptr && component != this; component = component->getParentComponent())
        if (component->getWantsKeyboardFocus()) return; // It takes keys (a field, a list): its own.
    grabKeyboardFocus();
}

std::unique_ptr<juce::ComponentTraverser> TimingEditor::createKeyboardFocusTraverser()
{
    struct SkipButtons final : juce::KeyboardFocusTraverser
    {
        static bool isButton(juce::Component* component) { return dynamic_cast<juce::Button*>(component) != nullptr; }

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

void TimingEditor::showInspector(int tab)
{
    constexpr int clipTabs = ClipWindow::tabCount;
    tab = juce::jlimit(0, clipTabs + 1, tab);
    inspectorTabs.setCurrent(tab);
    if (tab < clipTabs) clipWindow.showTab(tab);
    else projectWindow.showTab(tab - clipTabs);
    // The grade's controls: a video clip's own in the Clip window, the project's in Project Design.
    processor.setClipGradeShown(tab < clipTabs);
    clipWindow.setVisible(!showExport && !focusMode && !showQuickStart && tab < clipTabs);
    projectWindow.setVisible(!showExport && !focusMode && !showQuickStart && tab >= clipTabs);
}

void TimingEditor::startKeyPicker()
{
    if (showExport)
    {
        context.notice("Key color: close the export page first, then pick");
        return;
    }
    pickingKey = true;
    setTimingArmed(false);
    preview.setOverlay(&keyPicker);
    keyPicker.grabKeyboardFocus();
    context.notice("Click the color to key out on the preview (the screen behind the subject); Escape: not");
}

void TimingEditor::setMoveTool(bool on)
{
    moveButton.setToggleState(on, juce::dontSendNotification);
    if (on)
    {
        // Its numbers on the Position page while dragging (Masking and the quick start step aside).
        if (showQuickStart) setQuickStartOpen(false);
        showInspector(ClipWindow::positionTab);
        context.notice("Move tool: click a clip or subject on the preview, then drag it; corners scale, sides stretch, "
                       "the circle above turns it (Shift: keep straight or in 15 degree steps; Alt: from its center)");
    }
    if (!projectWindow.isMasking()) preview.setOverlay(on && !showExport ? &transformTool : nullptr, true);
    if (on) transformTool.grabKeyboardFocus();
}

void TimingEditor::setFocusMode(bool focus)
{
    focusMode = focus;
    focusButton.setButtonText(focus ? "Back" : "Focus");
    focusButton.getProperties().set("icon", focus ? "unfocus" : "focus");
    resized();
    repaint();
}

// --- The timer: transport, preview, timing ----------------------------------------------------------------------

void TimingEditor::timerCallback()
{
    auto* app = processor.getAppHost();
    const auto snapshot = processor.getSnapshot();
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (app != nullptr)
    {
        // Playback and the export go to the end of the last clip (past the
        // song's end). Timing without a song plays on as long as it is armed.
        double length = snapshot->duration;
        if (timingArmed && !app->hasAudio()) length = juce::jmax(length, app->getPlayPosition() + 30.0);
        bool anyTimed = false;
        for (const auto& layer : snapshot->layers) anyTimed = anyTimed || !layer.clips.empty();
        app->setTimelineLength(anyTimed || app->hasAudio() || timingArmed ? length : 0.0);
        // The audio tracks, as the project has them now.
        if (snapshot != soundedSnapshot)
        {
            if (soundedSnapshot == nullptr || snapshot->mixRevision != soundedSnapshot->mixRevision
                || snapshot->duration != soundedSnapshot->duration)
                app->setTimelineSound(*snapshot);
            soundedSnapshot = snapshot;
        }
    }
    updateTracking(snapshot);
    const double now = app != nullptr ? app->getPlayPosition() : processor.getTransportSeconds();
    const bool isPlaying = app != nullptr && app->isPlaying();
    if (now != playhead && !isPlaying) lastInteractionMs = nowMs; // Scrubbing.
    playhead = now;
    playing = isPlaying;
    timeline.setPlayhead(now, isPlaying);
    // (The Clip window first: it moves the playhead keyframes are read at,
    // which Masking's key diamonds read too.)
    processor.setFrameRate((double)exportPanel.getFrameRate());
    clipWindow.setPlayhead(now);
    projectWindow.setPlayhead(now);
    feedPreview();
    updateTransport();
    updateTempo();
    pollTimingKey();
    updateTiming();
    updateLoad();
    if (showQuickStart) quickStart.refresh();
    else if (quickStartAwaitsTransition && processor.getProject().getTransitions().getNumChildren() > 0)
    {
        // Its transition step closed it to show Transitions: back, with the step ticked.
        quickStartAwaitsTransition = false;
        setQuickStartOpen(true);
        context.notice("Transition placed: the quick start carries on");
    }
    auto& analyzer = processor.getAnalyzer();
    meters.setLevels(analyzer.getBassLevel(), analyzer.getMidLevel(), analyzer.getTrebleLevel(), isPlaying);

    if (showExport)
    {
        exportPanel.updateLook(snapshot->design);
        updateExportChecklist();
    }
    const bool exporting = processor.isExporting();
    exportButton.setEnabled(!exporting);
    exportButton.setButtonText(exporting ? "Exporting..." : "Export video");
    if (!showExport && exporting)
    {
        // An export running (the window was opened mid-export): its page shows how far it is.
        openExportPanel();
    }
    // The key's eyedropper while it picks (Masking's brush steps aside for
    // the click); else Masking's outline editor over the preview; else the
    // move tool, when on.
    if (showExport) preview.setOverlay(nullptr);
    else if (pickingKey) preview.setOverlay(&keyPicker);
    else if (projectWindow.isMasking()) preview.setOverlay(&projectWindow.getMaskEditor());
    else preview.setOverlay(moveButton.getToggleState() ? &transformTool : nullptr, true);
}

void TimingEditor::updateTracking(const std::shared_ptr<const TimingSnapshot>& snapshot)
{
    if (snapshot != trackedSnapshot)
    {
        trackedSnapshot = snapshot;
        juce::StringArray now;
        for (const auto& layer : snapshot->layers)
            for (const auto& clip : layer.clips)
                if (clip.cutout && clip.roto != nullptr)
                {
                    tracker->track(clip.roto, clip.id);
                    now.add(clip.id);
                }
        for (const auto& gone : trackedClips)
            if (!now.contains(gone)) tracker->stop(gone);
        trackedClips = now;
    }
    // More frames tracked: the timeline's progress and the brush's outline.
    if (const int version = tracker->getVersion(); version != lastRotoVersion)
    {
        lastRotoVersion = version;
        timeline.repaint();
        projectWindow.trackingChanged();
    }
}

void TimingEditor::feedPreview()
{
    TimingPreview::Inputs inputs;
    inputs.snapshot = processor.getSnapshot();
    inputs.time = playhead;
    transformTool.setTime(playhead);
    keyPicker.time = playhead;
    auto& analyzer = processor.getAnalyzer();
    inputs.bass = analyzer.getBassLevel();
    inputs.mid = analyzer.getMidLevel();
    inputs.treble = analyzer.getTrebleLevel();
    if (inputs.snapshot->showsVisualizers())
    {
        // The visualizers show the frame they are on (as the export does):
        // the timeline's sound up to the playhead, not what was last heard.
        auto* app = processor.getAppHost();
        if (app != nullptr) inputs.audio = app->visualFrameAt(playhead);
        if (app != nullptr) inputs.visualsVersion = app->getVisualsVersion();
        if (inputs.audio == nullptr) inputs.audio = processor.getAudioVisualFrame(); // (While it is first worked out.)
    }
    if (auto* app = processor.getAppHost(); app != nullptr && app->getTempo() > 0.0)
    {
        inputs.beat = (playhead - app->getBeatOffset()) * app->getTempo() / 60.0;
        inputs.beatValid = true;
    }
    inputs.soloLayer = projectWindow.getSoloLayer();
    inputs.unmaskedClip = projectWindow.getUnmaskedClip();
    inputs.rotoVersion = tracker->getVersion();
    // Export's "Match clips": the fastest imported clip's frame rate.
    double fastest = 0.0;
    for (const auto& item : context.project.getMedia())
        fastest = juce::jmax(fastest, (double)item.getProperty(TimingIds::fps, 0.0));
    exportPanel.setClipFrameRate(fastest);
    inputs.frameRate = exportPanel.getFrameRate();
    preview.setInputs(inputs);
    preview.setPlaying(playing);
    const float chosen = processor.getAPVTS().getRawParameterValue("render_scale")->load();
    const bool drafting = autoQualityButton.getToggleState() && juce::Time::getMillisecondCounterHiRes() - lastInteractionMs < 450.0;
    preview.setQuality(drafting ? juce::jmin(chosen, 0.3f) : chosen);
    preview.setFormat(frameFormat());
    {
        // (The frame's shape may have changed: the move tool's icon stays in its corner.)
        const auto frame = preview.getBaseFrameArea() + preview.getPosition(); // (Not zoomed: it stays in its corner.)
        moveButton.setBounds(frame.getX() + 6, frame.getBottom() - 34, 28, 28);
    }
    preview.setSafeAreas((bool)processor.getProject().getSetting("safeAreas", false));
    bool empty = true;
    for (const auto& layer : inputs.snapshot->layers) empty = empty && layer.clips.empty();
    preview.setPlaceholder(!empty ? juce::String()
                                  : processor.getProject().getMedia().getNumChildren() == 0
                                        ? "Drop video files anywhere (or click Import): they go into the Media script's slots in order. "
                                          "Then time them: Start timing, play, and tap Down Arrow for each clip"
                                        : "Put clips in the Media script's slots, then time them: "
                                          "Start timing, play, and tap Down Arrow for each clip");
}

void TimingEditor::updateTransport()
{
    auto* app = processor.getAppHost();
    if (app == nullptr) return;
    const bool canPlay = app->canPlay();
    const juce::String icon = !canPlay ? "music" : playing ? "pause" : "play";
    if (playButton.getProperties()["icon"].toString() != icon)
    {
        playButton.getProperties().set("icon", icon);
        playButton.setTitle(!canPlay ? "Add a song" : playing ? "Pause" : "Play");
        playButton.setTooltip(!canPlay ? "Add a song" : "Play or pause (Space)");
        playButton.repaint();
    }
    playButton.setEnabled(!app->isRenderingExport());
    for (auto* button : { &rewindButton, &backButton, &forwardButton, &fastButton }) button->setEnabled(canPlay && !app->isRenderingExport());
    const auto text = canPlay ? TimingUI::clock(playhead) + "  /  " + TimingUI::clock(app->getTimelineLength(), false)
                              : juce::String("Nothing to play yet");
    if (timeLabel.getText() != text) timeLabel.setText(text, juce::dontSendNotification);
    if (monitorVolume != nullptr) monitorVolume->refresh();
}

void TimingEditor::updateLoad()
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (nowMs - lastLoadSampleMs < 1000.0) return;
    const double busy = preview.getBusyMs();
    if (lastLoadSampleMs > 0.0)
    {
        const float share = (float)juce::jlimit(0.0, 1.0, (busy - lastBusyMs) / juce::jmax(1.0, nowMs - lastLoadSampleMs));
        load = load * 0.5f + share * 0.5f;
    }
    lastBusyMs = busy;
    lastLoadSampleMs = nowMs;
    const auto text = "LOAD " + juce::String(juce::roundToInt(load * 100.0f)) + "%";
    if (loadLabel.getText() != text)
    {
        loadLabel.setText(text, juce::dontSendNotification);
        loadLabel.setColour(juce::Label::textColourId, load > 0.85f ? LyricTheme::warning : LyricTheme::subtle);
    }
}

FrameFormat TimingEditor::frameFormat() const
{
    return FrameFormats::fromIndex((int)processor.getProject().getSetting("frameFormat", 0));
}

// --- Timing ----------------------------------------------------------------------------------------------------------

void TimingEditor::setTimingArmed(bool armed)
{
    timingArmed = armed;
    timingPlaybackObserved = armed && playing;
    armedAt = juce::Time::getMillisecondCounterHiRes();
    wasDownDown = false;
    for (auto* button : { &lyricTimingButton, &mediaTimingButton })
    {
        button->setToggleState(armed, juce::dontSendNotification);
        button->setButtonText(armed ? "Timing armed" : "Start timing");
    }
    timeline.setTimingArmed(armed);
    scripts.getMediaEditor().setTimingArmed(armed);
    // The arrow keys come here, not into a text field.
    if (armed) grabKeyboardFocus();
    updateTiming();
}

void TimingEditor::recordTimingTap(double time)
{
    // (Timing selects the clip, which tells the window, which must not time again.)
    if (recordingTap) return;
    const juce::ScopedValueSetter<bool> recording(recordingTap, true);
    if (scripts.getTab() == ScriptPanel::lyricTab)
    {
        auto& manager = processor.getLyricManager();
        const int index = manager.getFirstUnassignedIndex();
        if (index < 0) return;
        manager.updateTiming(index, time);
        scripts.getLyricEditor().selectRow(index, false);
        context.notice("Timed line " + juce::String(index + 1) + " of " + juce::String(manager.getNumEvents()) + " at " + TimingUI::clock(time));
        return;
    }
    auto& script = scripts.getMediaEditor();
    const auto clips = script.getClips();
    const int index = script.getFirstUntimed();
    if (index < 0) return;
    processor.getProject().beginTransaction("Time a clip");
    processor.getProject().setClipTiming(clips[index], time);
    context.selectClips({ clips[index] });
    context.notice("Timed clip " + juce::String(index + 1) + " of " + juce::String(clips.size()) + " at " + TimingUI::clock(time));
}

bool TimingEditor::keysAreOurs() const
{
    // Taps only reach timing when no text field, menu or slider has the keyboard.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    bool ours = focused != nullptr && (focused == this || isParentOf(focused) || focused->isParentOf(this))
             && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyModifierKeyDown() && !showExport && looksOverlay == nullptr
             && fontsOverlay == nullptr && colourPicker == nullptr;
    for (auto* component = focused; ours && component != nullptr && component != this; component = component->getParentComponent())
        if (dynamic_cast<juce::TextEditor*>(component) != nullptr || dynamic_cast<juce::ComboBox*>(component) != nullptr
            || dynamic_cast<juce::Slider*>(component) != nullptr)
            ours = false;
    return ours;
}

void TimingEditor::tapNow()
{
    // Once per press: held down (or repeating), it times nothing more.
    if (wasDownDown) return;
    wasDownDown = true;
    auto* app = processor.getAppHost();
    if (!timingArmed || app == nullptr || !app->isPlaying()) return;
    // Where the song is at the press, not at the window's last tick.
    recordTimingTap(app->getPlayPosition());
}

bool TimingEditor::timingKeyPressed()
{
    if (!timingArmed || showExport || looksOverlay != nullptr || fontsOverlay != nullptr || colourPicker != nullptr) return false;
    tapNow();
    return true;
}

void TimingEditor::pollTimingKey()
{
    // The key press itself times (timingKeyPressed); this catches a press the
    // window was not sent (its keys elsewhere, outside any text field), and
    // notices the key let go.
    const bool down = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::downKey);
    if (!down) wasDownDown = false;
    else if (!wasDownDown && keysAreOurs()) tapNow();
}

void TimingEditor::updateTiming()
{
    // Armed, and the song stopped after playing: timing is done for now.
    if (timingArmed)
    {
        if (playing) timingPlaybackObserved = true;
        else if (timingPlaybackObserved) setTimingArmed(false);
    }
    const bool ours = keysAreOurs();

    const bool canPlay = processor.getAppHost() != nullptr && processor.getAppHost()->canPlay();
    const auto playHint = processor.getAppHost() != nullptr && processor.getAppHost()->hasAudio() ? juce::String("press Space")
                                                                                                    : juce::String("press Space (no song: a silent clock)");
    // The lyric script's line.
    {
        const auto& events = processor.getLyricManager().getEvents();
        int timed = 0;
        for (const auto& event : events) timed += event.startTime >= 0.0 ? 1 : 0;
        juce::String text;
        if (events.empty()) text = "Write or paste the lyrics, one line each";
        else if (timingArmed)
        {
            const int next = processor.getLyricManager().getFirstUnassignedIndex();
            if (next < 0) text = "Every line is timed";
            else if (!ours) text = "Click the timeline or a line's number to go on timing";
            else if (!playing) text = "Armed: " + playHint + ", then tap Down Arrow for each line";
            else text = "Down Arrow times: \"" + events[(size_t)next].text.substring(0, 40) + "\"";
        }
        else if (timed == (int)events.size()) text = "All " + juce::String(timed) + " lines are timed";
        else text = juce::String(timed) + " of " + juce::String((int)events.size()) + " lines timed: Start timing to go on";
        if (lyricHint.getText() != text) lyricHint.setText(text, juce::dontSendNotification);
        lyricHint.setColour(juce::Label::textColourId, timingArmed ? LyricTheme::record : LyricTheme::subtle);
    }
    // The media script's line.
    {
        auto& script = scripts.getMediaEditor();
        const auto clips = script.getClips();
        const int next = script.getFirstUntimed();
        juce::String text;
        if (clips.isEmpty()) text = "Drop video files into the slots (or click one), in order";
        else if (timingArmed)
        {
            if (next < 0) text = "Every clip is timed";
            else if (!ours) text = "Click the timeline or a slot to go on timing";
            else if (!playing) text = "Armed: " + playHint + ", then tap Down Arrow for each clip";
            else text = "Down Arrow starts: " + context.clipName(processor.getProject().findClip(clips[next]));
        }
        else if (next < 0) text = "All " + juce::String(clips.size()) + " clips are timed";
        else text = juce::String(next) + " of " + juce::String(clips.size()) + " clips timed: Start timing to go on";
        if (mediaHint.getText() != text) mediaHint.setText(text, juce::dontSendNotification);
        mediaHint.setColour(juce::Label::textColourId, timingArmed ? LyricTheme::record : LyricTheme::subtle);
    }
    for (auto* button : { &lyricTimingButton, &mediaTimingButton })
        button->setEnabled(canPlay || timingArmed || processor.getAppHost() != nullptr);
}

// --- Copy, paste, quantize ----------------------------------------------------------------------------------------

std::vector<TimingProject::ClipCopy>& TimingEditor::clipboard()
{
    static std::vector<TimingProject::ClipCopy> copied;
    return copied;
}

bool TimingEditor::copyClipSettings()
{
    const auto clip = processor.getProject().findClip(context.getPrimaryClip());
    if (!clip.isValid())
    {
        context.notice("Copy settings: select the clip whose settings to copy first");
        return false;
    }
    context.copiedSettings = clip.createCopy();
    context.copiedSettingsKind = TimingProject::kindOf(clip.getParent());
    context.copiedSettingsName = context.clipName(clip);
    context.notice("Copied the settings of " + context.copiedSettingsName.quoted()
                   + ": select clips, then right-click > Paste settings (Command-Option-V)");
    return true;
}

bool TimingEditor::pasteClipSettings()
{
    if (!context.copiedSettings.isValid())
    {
        context.notice("Paste settings: right-click a clip > Copy settings first");
        return false;
    }
    auto& project = processor.getProject();
    const auto targets = context.getChosenClips();
    if (targets.isEmpty())
    {
        context.notice("Paste settings: select the clips to paste onto first");
        return false;
    }
    project.beginTransaction("Paste settings");
    int pasted = 0;
    for (const auto& clipId : targets)
        if (project.pasteClipSettings(context.copiedSettings, context.copiedSettingsKind, clipId)) ++pasted;
    if (pasted == 0)
    {
        context.notice("Paste settings: these are the clip they were copied from");
        return false;
    }
    processor.setEditingClips(context.getChosenClips()); // (The controls show the settings now.)
    context.notice("Pasted the settings of " + context.copiedSettingsName.quoted() + " onto " + juce::String(pasted)
                   + (pasted == 1 ? " clip" : " clips") + " (what each kind of clip has; Undo takes them back)");
    return true;
}

bool TimingEditor::copyClips(bool cut)
{
    auto& project = processor.getProject();
    // Cut takes the clips Delete would (those chosen: a linked clip that came
    // along stays, as Delete leaves it); Copy takes the linked ones too, so
    // the copies are linked to each other.
    const auto selected = cut ? context.getChosenClips() : context.getSelectedClips();
    auto copies = project.copyClips(selected, *processor.getSnapshot());
    if (copies.empty())
    {
        context.notice(selected.isEmpty() ? "Select the clips to copy first" : "Those clips cannot be copied");
        return false;
    }
    clipboard() = std::move(copies);
    const int count = (int)clipboard().size();
    const auto clips = juce::String(count) + (count == 1 ? " clip" : " clips");
    if (cut)
    {
        project.beginTransaction("Cut");
        for (const auto& copy : clipboard()) project.removeClip(copy.clip[TimingIds::id].toString());
        // What is left selected (a linked clip that came along) is chosen on
        // its own now, as after Delete.
        juce::StringArray left;
        for (const auto& clipId : context.getSelectedClips())
            if (project.findClip(clipId).isValid()) left.add(clipId);
        context.selectExactly(left);
        context.notice("Cut " + clips + ": paste them at the playhead (Cmd-V)");
    }
    else
        context.notice("Copied " + clips + ": paste them at the playhead (Cmd-V), as often as you like");
    return true;
}

void TimingEditor::placeCopies(const std::vector<TimingProject::ClipCopy>& copies, double at, const juce::String& what, bool movePlayhead)
{
    auto& project = processor.getProject();
    project.beginTransaction(what);
    const auto pasted = project.pasteClips(copies, at, what == "Paste" ? context.getPasteLayer() : juce::String());
    if (pasted.empty())
    {
        context.notice("There is no layer here for those clips");
        return;
    }
    juce::StringArray ids;
    for (const auto& clipId : pasted) ids.add(clipId);
    context.selectClips(ids);
    // Where the pasted clips end (they keep their spacing from the first).
    double first = -1.0, last = at;
    for (const auto& copy : copies)
        if (copy.start >= 0.0) first = first < 0.0 ? copy.start : juce::jmin(first, copy.start);
    for (const auto& copy : copies)
        if (copy.start >= 0.0) last = juce::jmax(last, at + (copy.start - first) + copy.duration);
    if (movePlayhead && first >= 0.0)
        if (auto* app = processor.getAppHost())
        {
            app->setTimelineLength(juce::jmax(app->getTimelineLength(), last));
            context.seek(last);
        }
    const int count = (int)pasted.size();
    context.notice(what + ": " + juce::String(count) + (count == 1 ? " new clip" : " new clips")
                   + (first >= 0.0 ? " at " + TimingUI::clock(at) : juce::String(" at the end of the script")));
}

bool TimingEditor::pasteClips()
{
    const auto& copies = clipboard();
    if (copies.empty())
    {
        context.notice("Nothing copied yet: select clips and copy them (Cmd-C)");
        return false;
    }
    auto* app = processor.getAppHost();
    double at = app != nullptr ? app->getPlayPosition() : playhead;
    // On the clips copied (the playhead still where they are): just after
    // them, so a copy never lands on its own original. (Lyric lines show
    // until the next: on one only at its start.)
    // (Onto other tracks than theirs, they cannot land on themselves.)
    const auto targets = processor.getProject().pasteTargets(copies, context.getPasteLayer(), false);
    double first = -1.0, last = -1.0;
    bool lines = false;
    for (const auto& copy : copies)
        if (const auto placed = targets.find(copy.layerId);
            copy.start >= 0.0 && processor.getProject().findClip(copy.clip[TimingIds::id].toString()).isValid()
            && (placed == targets.end() || placed->second == copy.layerId))
        {
            first = first < 0.0 ? copy.start : juce::jmin(first, copy.start);
            last = juce::jmax(last, copy.start + copy.duration);
            lines = lines || copy.kind == LayerKind::text;
        }
    const double onTo = lines ? first + 0.05 : last;
    if (first >= 0.0 && at >= first - 1.0e-6 && at < onTo - 1.0e-6) at = last;
    placeCopies(copies, at, "Paste", true);
    return true;
}

bool TimingEditor::duplicateClips()
{
    auto copies = processor.getProject().copyClips(context.getSelectedClips(), *processor.getSnapshot());
    if (copies.empty())
    {
        context.notice("Select the clips to duplicate first");
        return false;
    }
    // Right after them (untimed ones: after the script's last).
    double last = -1.0;
    for (const auto& copy : copies)
        if (copy.start >= 0.0) last = juce::jmax(last, copy.start + copy.duration);
    placeCopies(copies, juce::jmax(0.0, last), "Duplicate", false);
    return true;
}

bool TimingEditor::quantizeClips()
{
    auto* app = processor.getAppHost();
    if (app == nullptr || app->getTempo() <= 0.0)
    {
        context.notice("Quantize needs the song's tempo: add a song (its tempo is found) or type the BPM");
        return false;
    }
    auto& project = processor.getProject();
    auto clips = context.getSelectedClips();
    juce::String which = "the selected clips";
    if (clips.isEmpty())
    {
        // The script on show: all its clips.
        const bool lyrics = scripts.getTab() == ScriptPanel::lyricTab;
        const auto layer = project.findLayer(lyrics ? context.getLyricLayer() : context.getMediaLayer());
        for (const auto& clip : layer) clips.add(clip[TimingIds::id].toString());
        which = lyrics ? "the lyric script's lines" : "the media script's clips";
    }
    project.beginTransaction("Quantize");
    const int moved = project.quantizeClips(clips, app->getBeatOffset(), 60.0 / app->getTempo());
    context.notice(moved == 0 ? "Quantize: " + which + " are on the beat already"
                              : "Quantized " + juce::String(moved) + (moved == 1 ? " clip" : " clips") + " of " + which
                                    + " to the beat (Undo puts them back)");
    return moved > 0;
}

bool TimingEditor::splitClips()
{
    auto* app = processor.getAppHost();
    const double at = app != nullptr ? app->getPlayPosition() : playhead;
    auto& project = processor.getProject();
    const auto snapshot = processor.getSnapshot();
    if (snapshot == nullptr) return false;
    // Exactly the selected clips (none selected: nothing is split).
    const auto clips = context.getSelectedClips();
    if (clips.isEmpty())
    {
        context.notice("Split: select the clips to split at the playhead first");
        return false;
    }
    project.beginTransaction("Split at playhead");
    const auto made = project.splitClips(clips, *snapshot, at);
    if (made.isEmpty())
    {
        context.notice("Split: the playhead is not inside a selected video, audio or visualizer clip");
        return false;
    }
    context.selectClips(made);
    context.notice("Split " + juce::String(made.size()) + (made.size() == 1 ? " clip" : " clips") + " at " + TimingUI::clock(at)
                   + " (Undo joins them again)");
    return true;
}

void TimingEditor::clearAllTiming()
{
    juce::Component::SafePointer<TimingEditor> safe(this);
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Clear all timing?",
        "Every video clip and every lyric line leaves the timeline (they stay in their scripts, to time again); cut-outs and audio "
        "clips, in no script, stay where they are. Undo brings the timing back.",
        "Clear timing", "Cancel", nullptr,
        juce::ModalCallbackFunction::create([safe](int result)
        {
            if (safe != nullptr && result != 0) safe->clearScriptTiming();
        }));
}

void TimingEditor::clearScriptTiming()
{
    auto& project = processor.getProject();
    project.beginTransaction("Clear all timing");
    juce::StringArray clips;
    // (Not cut-outs or audio clips: in no script, untimed they could never be seen or timed again.)
    for (const auto& layer : project.getLayers())
        for (const auto& clip : layer)
            if (TimingProject::inScript(clip)) clips.add(clip[id].toString());
    for (const auto& clipId : clips) project.setClipTiming(clipId, -1.0);
    context.notice("Cleared the timing of " + juce::String(clips.size()) + (clips.size() == 1 ? " clip" : " clips"));
}

void TimingEditor::setPlayheadSnap(bool on)
{
    magnetButton.setToggleState(on, juce::dontSendNotification);
    processor.getProject().setSetting("playheadSnap", on, false);
    context.notice(on ? "The playhead snaps to clips' starts and ends (hold Alt to put it anywhere)"
                      : "The playhead goes where it is put (it no longer snaps to clips)");
}

void TimingEditor::setBeatSnap(bool on)
{
    beatMagnetButton.setToggleState(on, juce::dontSendNotification);
    processor.getProject().setSetting("beatSnap", on, false);
    context.notice(on ? "Snapping to the beat: clips land on the song's beats (hold Alt to place one freely)"
                      : "Not snapping to the beat");
}

void TimingEditor::updateTempo()
{
    auto* app = processor.getAppHost();
    if (app == nullptr) return;
    const bool detecting = app->isDetectingTempo();
    if (detecting && !wasDetecting) context.notice("Finding the song's tempo...");
    wasDetecting = detecting;
    // The field shows the tempo (found, or loaded with a project), unless it is being typed in.
    const double tempo = app->getTempo();
    if (tempo != shownTempo && !tempoEditor.hasKeyboardFocus(true))
    {
        shownTempo = tempo;
        tempoEditor.setText(tempo > 0.0 ? juce::String(tempo, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String(), false);
    }
    const int detections = app->getTempoDetections();
    if (detections == seenDetections) return;
    seenDetections = detections;
    if (app->lastTempoDetectionFound())
        context.notice("Found the song's tempo: " + juce::String(tempo, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " BPM, bar 1 at " + TimingUI::clock(app->getBeatOffset(), true)
                       + (beatMagnetButton.getToggleState() ? ". Clips snap to its beats (the BPM magnet, top)" : ""));
    else
        context.notice("Could not find a steady beat in the song: type its BPM under the preview");
}

void TimingEditor::applyTempo()
{
    auto* app = processor.getAppHost();
    if (app == nullptr) return;
    app->setTempo(tempoEditor.getText().trim().getDoubleValue());
    const double applied = app->getTempo();
    shownTempo = applied;
    tempoEditor.setText(applied > 0.0 ? juce::String(applied, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String(), false);
}

void TimingEditor::shuttle(int direction, bool toEnd)
{
    auto* app = processor.getAppHost();
    if (app == nullptr || !app->canPlay() || app->isRenderingExport()) return;
    const double length = app->getTimelineLength();
    const double to = toEnd ? (direction < 0 ? 0.0 : length) : app->getPlayPosition() + (double)direction;
    app->setPlayPosition(juce::jlimit(0.0, length, to)); // (Playing, it plays on from there.)
}

bool TimingEditor::stepFrames(int frames)
{
    auto* app = processor.getAppHost();
    if (app == nullptr || !app->canPlay() || app->isRenderingExport()) return false;
    if (app->isPlaying()) app->setPlaying(false);
    // From the frame the playhead is on to the frame `frames` away (a hair
    // before a frame's start counts as that frame).
    const double fps = (double)exportPanel.getFrameRate();
    const double frame = std::floor(app->getPlayPosition() * fps + 0.01) + (double)frames;
    app->setPlayPosition(juce::jlimit(0.0, app->getTimelineLength(), frame / fps));
    return true;
}

// --- Media and files ----------------------------------------------------------------------------------------------

void TimingEditor::importVideos(const juce::Array<juce::File>& files, const juce::String& layerId, int index, double start)
{
    if (files.isEmpty()) return;
    auto& project = processor.getProject();
    juce::StringArray problems;
    std::vector<std::pair<juce::String, double>> imported; // Media ids and lengths.
    juce::MouseCursor::showWaitCursor();
    project.beginTransaction(files.size() == 1 ? "Import " + files[0].getFileName() : "Import media");
    for (const auto& file : files)
    {
        juce::String error;
        const auto reader = VideoReader::open(file, error);
        if (reader == nullptr)
        {
            problems.add(file.getFileName() + ": " + error);
            continue;
        }
        imported.emplace_back(project.addMedia(file, reader->getInfo()), reader->getInfo().duration);
    }
    juce::MouseCursor::hideWaitCursor();
    juce::StringArray clips;
    // Every import goes into a media script: the one shown, unless a layer was named.
    auto targetLayer = layerId;
    if (!project.findLayer(targetLayer).isValid() || TimingProject::kindOf(project.findLayer(targetLayer)) != LayerKind::video)
        targetLayer = context.getMediaLayer();
    if (targetLayer.isEmpty() && !imported.empty())
    {
        targetLayer = project.addLayer(LayerKind::video, "Video 1", 0);
        context.setMediaLayer(targetLayer);
    }
    const auto layer = project.findLayer(targetLayer);
    if (layer.isValid() && TimingProject::kindOf(layer) == LayerKind::video)
    {
        int at = index;
        double time = start;
        for (const auto& [mediaId, length] : imported)
        {
            const auto clipId = project.addVideoClip(targetLayer, mediaId, 0.0, -1.0, at);
            if (clipId.isEmpty()) continue;
            clips.add(clipId);
            if (at >= 0) ++at;
            if (time >= 0.0)
            {
                project.setClipTiming(clipId, time);
                time += length > 0.0 ? length : 1.0;
            }
        }
        if (!clips.isEmpty())
        {
            context.selectClips(clips);
            scripts.showTab(ScriptPanel::mediaTab);
        }
    }
    juce::String said;
    if (!imported.empty())
        said = "Imported " + juce::String((int)imported.size()) + ((int)imported.size() == 1 ? " file" : " files")
             + (layer.isValid() ? " into " + layer[name].toString() : juce::String());
    if (!problems.isEmpty()) said << (said.isEmpty() ? "" : "; ") << problems[0] << (problems.size() > 1 ? " (and " + juce::String(problems.size() - 1) + " more)" : "");
    if (said.isNotEmpty()) context.notice(said);
}

void TimingEditor::chooseVideos(const juce::String& layerId, int index)
{
    auto start = juce::File::getSpecialLocation(juce::File::userMoviesDirectory);
    if (const auto last = processor.getProject().getMedia(); last.getNumChildren() > 0)
        start = TimingProject::mediaFile(last.getChild(last.getNumChildren() - 1)).getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>("Choose videos and pictures (in order)", start, VideoReader::fileWildcard());
    juce::Component::SafePointer<TimingEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::canSelectMultipleItems,
                         [safe, layerId, index](const juce::FileChooser& fc)
                         {
                             if (safe == nullptr) return;
                             juce::Array<juce::File> videos;
                             for (const auto& file : fc.getResults())
                                 if (VideoReader::isVideoFile(file)) videos.add(file);
                             // In the order chosen, by name (choosers do not keep the clicking order).
                             std::sort(videos.begin(), videos.end(), [](const juce::File& a, const juce::File& b)
                                       { return a.getFileName().compareNatural(b.getFileName()) < 0; });
                             safe->importVideos(videos, layerId, index, -1.0);
                         });
}

void TimingEditor::importMedia()
{
    auto* app = processor.getAppHost();
    juce::StringArray patterns;
    patterns.addTokens(VideoReader::fileWildcard(), ";", {});
    if (app != nullptr)
        for (const auto& pattern : juce::StringArray::fromTokens(dynamic_cast<AppEngine*>(app) != nullptr
                                                                     ? dynamic_cast<AppEngine*>(app)->getFormats().getWildcardForAllFormats()
                                                                     : juce::String("*.wav;*.mp3;*.aiff;*.flac;*.m4a"), ";", {}))
            patterns.addIfNotAlreadyThere(pattern);
    patterns.removeEmptyStrings();
    chooser = std::make_unique<juce::FileChooser>("Import video files (and a song)",
                                                  juce::File::getSpecialLocation(juce::File::userMoviesDirectory), patterns.joinIntoString(";"));
    juce::Component::SafePointer<TimingEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::canSelectMultipleItems,
                         [safe](const juce::FileChooser& fc)
                         {
                             if (safe == nullptr) return;
                             juce::StringArray paths;
                             for (const auto& file : fc.getResults()) paths.add(file.getFullPathName());
                             if (!paths.isEmpty()) safe->filesDropped(paths, -1, -1);
                         });
}

void TimingEditor::chooseSong()
{
    if (auto* app = processor.getAppHost()) app->chooseAudioFile();
}

void TimingEditor::chooseLut()
{
    chooser = std::make_unique<juce::FileChooser>("Load a .cube LUT", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.cube");
    juce::Component::SafePointer<TimingEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe](const juce::FileChooser& fc)
                         {
                             const auto file = fc.getResult();
                             if (safe == nullptr || !file.existsAsFile()) return;
                             const auto error = safe->processor.setLutPath(file.getFullPathName());
                             safe->context.notice(error.isEmpty() ? "Loaded the LUT " + file.getFileNameWithoutExtension()
                                                                        + ": set its strength on the Color grade page"
                                                                  : "Could not load that LUT: " + error);
                         });
}

bool TimingEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    auto* app = processor.getAppHost();
    for (const auto& path : files)
    {
        const juce::File file(path);
        if (VideoReader::isVideoFile(file) || file.hasFileExtension(".xml") || file.hasFileExtension(LookLibrary::bankExtension)) return true;
        if (app != nullptr && (app->canLoadAudioFile(path) || app->isProjectFile(path))) return true;
    }
    return false;
}

void TimingEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    fileDragOver = true;
    repaint();
}

void TimingEditor::fileDragExit(const juce::StringArray&)
{
    fileDragOver = false;
    repaint();
}

void TimingEditor::filesDropped(const juce::StringArray& files, int, int)
{
    fileDragOver = false;
    repaint();
    auto* app = processor.getAppHost();
    juce::Array<juce::File> videos, looks;
    for (const auto& path : files)
    {
        const juce::File file(path);
        if (app != nullptr && app->isProjectFile(path))
        {
            app->openProject(file);
            return;
        }
        if (VideoReader::isVideoFile(file)) videos.add(file);
        else if (file.hasFileExtension(".xml")) looks.add(file);
        else if (file.hasFileExtension(LookLibrary::bankExtension)) context.notice(LookLibrary::importBank(file, presets));
        else if (app != nullptr && app->canLoadAudioFile(path)) app->loadAudioFile(file);
    }
    if (!looks.isEmpty()) context.notice(LookLibrary::importLookFiles(looks, presets));
    importVideos(videos, {}, -1, -1.0);
}

// --- Menus and overlays ---------------------------------------------------------------------------------------------

void TimingEditor::showProjectMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Import media...");
    menu.addItem(2, "Clear all timing...");
    menu.addSeparator();
    menu.addItem(6, "Quick start", true, showQuickStart);
    menu.addSeparator();
    menu.addItem(3, "Import look files...");
    menu.addItem(4, "Import a preset bank...");
    menu.addItem(5, "Export a preset bank...");
    juce::PopupMenu recent;
    juce::Array<juce::File> recentFiles;
    if (auto* app = processor.getAppHost()) recentFiles = app->getRecentProjects();
    for (int i = 0; i < recentFiles.size(); ++i) recent.addItem(100 + i, recentFiles[i].getFileNameWithoutExtension());
    menu.addSeparator();
    menu.addSubMenu("Open a recent project", recent, !recentFiles.isEmpty());
    juce::Component::SafePointer<TimingEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&projectButton), [safe, recentFiles](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& self = *safe;
        if (choice >= 100)
        {
            if (auto* app = self.processor.getAppHost()) app->openProject(recentFiles[choice - 100]);
            return;
        }
        switch (choice)
        {
            case 1: self.importMedia(); break;
            case 2: self.clearAllTiming(); break;
            case 6: self.setQuickStartOpen(!self.showQuickStart); break;
            case 3:
            {
                self.chooser = std::make_unique<juce::FileChooser>("Import look files", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.xml");
                self.chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                              | juce::FileBrowserComponent::canSelectMultipleItems,
                                          [safe](const juce::FileChooser& fc)
                                          {
                                              if (safe != nullptr && !fc.getResults().isEmpty())
                                                  safe->context.notice(LookLibrary::importLookFiles(fc.getResults(), safe->presets));
                                          });
                break;
            }
            case 4:
            {
                self.chooser = std::make_unique<juce::FileChooser>("Import a preset bank", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                                   juce::String("*") + LookLibrary::bankExtension);
                self.chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                          [safe](const juce::FileChooser& fc)
                                          {
                                              if (safe != nullptr && fc.getResult().existsAsFile())
                                                  safe->context.notice(LookLibrary::importBank(fc.getResult(), safe->presets));
                                          });
                break;
            }
            case 5:
            {
                const auto suggested = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
                                           .getChildFile(juce::String(Edition::productName) + " looks" + LookLibrary::bankExtension);
                self.chooser = std::make_unique<juce::FileChooser>("Export a preset bank", suggested, juce::String("*") + LookLibrary::bankExtension);
                self.chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                              | juce::FileBrowserComponent::warnAboutOverwriting,
                                          [safe](const juce::FileChooser& fc)
                                          {
                                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                                              const auto file = fc.getResult().withFileExtension(LookLibrary::bankExtension);
                                              safe->context.notice(LookLibrary::exportBank(file) ? "Exported your looks to " + file.getFileName()
                                                                                                  : "Could not write " + file.getFileName());
                                          });
                break;
            }
            default: break;
        }
    });
}

void TimingEditor::openLooks(bool save)
{
    if (save && context.getSelectedClips().isEmpty())
    {
        context.notice("Select the clip whose look to keep first");
        return;
    }
    setTimingArmed(false);
    // A visualizer clip wears Audio Playground's looks, as a lyric chunk wears Lyric Video Maker's.
    const auto primary = context.project.findClip(context.getPrimaryClip());
    const bool visualizer = primary.isValid() && TimingProject::kindOf(primary.getParent()) == LayerKind::visualizer;
    looksOverlay = std::make_unique<LooksLibrary>(context, visualizer ? visualizerPresets : presets, save);
    juce::Component::SafePointer<TimingEditor> safe(this);
    looksOverlay->onClose = [safe]
    {
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr) return;
            safe->looksOverlay.reset();
            safe->grabKeyboardFocus();
        });
    };
    addAndMakeVisible(*looksOverlay);
    looksOverlay->setBounds(getLocalBounds());
    looksOverlay->toFront(true);
    looksOverlay->focusInitialControl();
}

void TimingEditor::openFontBrowser(DesignPanel& panel, bool spamList)
{
    setTimingArmed(false);
    // The font for the selected chunks. The still is the chunk on the
    // timeline (as the Looks library shows it), in its look or, if that look
    // hides its words, in Tuff; nothing in the project changes.
    const auto primary = context.project.findClip(context.getPrimaryClip());
    if (!primary.isValid() || TimingProject::kindOf(primary.getParent()) != LayerKind::text)
    {
        context.notice("Select a lyric chunk to choose its font");
        return;
    }
    FontBrowser::Setup setup;
    const auto clipId = context.getPrimaryClip();
    setup.look = context.project.clipLook(primary);
    setup.look.customFont = processor.getCustomFont();
    setup.current = (int)std::lround(panel.valueOf("font_choice"));
    setup.fallback = TimingLooks::appliedTo(setup.look, presets.getPresetByName("Tuff").look, LayerKind::text);
    setup.fallback.customFont = setup.look.customFont;
    if (setup.look.customFont != nullptr && setup.look.customFont->typeface != nullptr)
        setup.customFontName = setup.look.customFont->file.getFileNameWithoutExtension();
    setup.spamList = spamList;
    setup.subtitle = spamList ? "The typefaces Font spam cycles through, for the selected lyric chunks."
                              : "The typeface of the selected lyric chunks.";
    const auto snapshot = processor.getSnapshot();
    const double playhead = context.getPlayhead();
    setup.renderStill = [snapshot, clipId, playhead, project = &context.project](const LookParams& look, bool withWords)
    {
        auto dressed = std::make_shared<TimingSnapshot>(*snapshot);
        double time = playhead;
        for (auto& layer : dressed->layers)
            for (auto& clip : layer.clips)
                if (clip.id == clipId)
                {
                    clip.look = look;
                    if (!withWords) clip.text = {};
                    if (time < clip.start || time >= clip.end) time = clip.start + juce::jmin(0.5, clip.length() * 0.5);
                }
        const auto size = FrameFormats::fit({ 0, 0, 640, 360 }, FrameFormats::fromIndex((int)project->getSetting("frameFormat", 0)));
        TimingRender::FrameRequest request;
        request.time = time;
        request.width = size.getWidth();
        request.height = size.getHeight();
        request.quality = 0.75f;
        request.opaque = true;
        request.audio = AudioVisual::demoFrame();
        request.bass = 0.45f;
        request.mid = 0.3f;
        request.treble = 0.2f;
        TimingRender::Renderer renderer;
        return renderer.render(*dressed, request);
    };
    juce::Component::SafePointer<TimingEditor> safe(this);
    juce::Component::SafePointer<DesignPanel> target(&panel);
    setup.onChoose = [safe, target](int choice)
    {
        if (safe == nullptr || target == nullptr) return;
        target->chooseFont(choice);
        safe->context.notice("Typeface: " + FontLibrary::menuName(choice));
    };
    setup.onChooseFile = [safe, target](const juce::File& file)
    {
        if (safe == nullptr || target == nullptr) return;
        target->chooseFontFile(file);
        safe->context.notice("Typeface: " + file.getFileNameWithoutExtension());
    };
    // Font spam's list (the checkboxes), in the selected chunks' look.
    setup.spamLeftOut = FontLibrary::spamMask(panel.valueOf("fsp_skip_a"), panel.valueOf("fsp_skip_b"), panel.valueOf("fsp_skip_c"));
    setup.onSpamFontsChanged = [safe, target](std::uint64_t leftOut)
    {
        if (safe == nullptr || target == nullptr) return;
        int part = 0;
        for (const auto* id : { "fsp_skip_a", "fsp_skip_b", "fsp_skip_c" })
            if (const float value = FontLibrary::spamMaskPart(leftOut, part++); value != target->valueOf(id))
                target->setControl(id, value);
        const auto count = FontLibrary::spamFonts(leftOut, safe->processor.getCustomFont() != nullptr).size();
        safe->context.notice("Font spam: " + juce::String((int)count) + (count == 1 ? " font" : " fonts")
                             + (count == 0 ? " (it keeps the Typeface)" : ""));
        target->showSpamFontCount();
    };
    fontsOverlay = std::make_unique<FontBrowser>(std::move(setup));
    fontsOverlay->onClose = [safe]
    {
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr) return;
            safe->fontsOverlay.reset();
            safe->grabKeyboardFocus();
        });
    };
    addAndMakeVisible(*fontsOverlay);
    fontsOverlay->setBounds(getLocalBounds());
    fontsOverlay->toFront(true);
    fontsOverlay->focusInitialControl();
}

void TimingEditor::openColourPicker(const ColourSpec& spec)
{
    setTimingArmed(false);
    const auto r = regions();
    const int width = juce::jmax(300, r.right.getWidth());
    auto panel = juce::Rectangle<int>(r.right.getRight() - width, r.right.getY(), width, 460);
    auto& parameters = processor.getAPVTS();
    colourPicker = std::make_unique<ColourPickerOverlay>(parameters, spec, panel, r.stage,
        [&parameters](const juce::String& parameterId)
        {
            if (const auto* value = parameters.getRawParameterValue(parameterId)) return value->load();
            return 0.0f;
        });
    juce::Component::SafePointer<TimingEditor> safe(this);
    colourPicker->onClose = [safe]
    {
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

void TimingEditor::startMasking(const juce::String& clipId)
{
    if (showQuickStart) setQuickStartOpen(false);
    showInspector(ClipWindow::tabCount + ProjectWindow::maskingTab);
    projectWindow.startMasking(clipId);
}

// --- The quick start (QuickStart.h) -------------------------------------------------------------------------------

int TimingEditor::countClips(LayerKind kind, bool timedOnly) const
{
    int count = 0;
    for (const auto& layer : processor.getProject().getLayers())
        if (TimingProject::kindOf(layer) == kind)
            for (const auto& clip : layer)
            {
                if (TimingProject::isCutout(clip)) continue; // (A cut-out is its clip's copy.)
                const double start = clip.getProperty(TimingIds::start, -1.0);
                count += !timedOnly || (std::isfinite(start) && start >= 0.0) ? 1 : 0;
            }
    return count;
}

void TimingEditor::setUpQuickStart()
{
    quickStartViewport.setViewedComponent(&quickStart, false);
    quickStartViewport.setScrollBarsShown(true, false);
    quickStartViewport.setScrollBarThickness(6);
    quickStartViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addChildComponent(quickStartViewport);
    quickStart.onClose = [this] { setQuickStartOpen(false); };
    const auto hasAudio = [this] { return processor.getAppHost() != nullptr && processor.getAppHost()->hasAudio(); };
    const auto allTimed = [this](LayerKind kind)
    {
        const int all = countClips(kind, false);
        return all > 0 && countClips(kind, true) == all;
    };
    quickStart.setSteps({
        { "Bring in your clips",
          "Import video files (or drop them on the window): they go into the media script in order. Drag the slots to reorder them.",
          "Import clips", [this] { return countClips(LayerKind::video, false) > 0; }, [this] { importMedia(); } },
        { "Cut them into pieces",
          "Cut each clip into pieces of a set length, or at its hard cuts (Auto), so every piece is timed on the beat next. "
          "Short shots already? Skip it.",
          "Subdivide clips",
          [this]
          {
              for (const auto& layer : processor.getProject().getLayers())
                  if (TimingProject::kindOf(layer) == LayerKind::video)
                      for (const auto& clip : layer)
                          if (!TimingProject::isCutout(clip) && (double)clip.getProperty(TimingIds::out, -1.0) >= 0.0) return true;
              return false;
          },
          [this]
          {
              // Every clip of the media script, unless some are selected.
              scripts.showTab(ScriptPanel::mediaTab);
              auto& media = scripts.getMediaEditor();
              if (media.subdivideTargets().isEmpty()) context.selectClips(media.getClips());
              media.openSubdivide();
          },
          {}, true },
        { "Add the song",
          "Choose the song (or drop it on the window): it goes on the audio track, and its tempo is found for the beat magnet.",
          "Choose a song", hasAudio, [this] { chooseSong(); } },
        { "Time the clips",
          "Start timing, press Space to play, and tap Down Arrow on each beat where the next clip should start.",
          "Time the clips", [allTimed] { return allTimed(LayerKind::video); },
          [this]
          {
              scripts.showTab(ScriptPanel::mediaTab);
              setTimingArmed(true);
              context.notice("Timing armed: press Space, then tap Down Arrow as each clip should start");
          } },
        { "Add the words",
          "Write or paste the lyrics in the lyric script (one line each), then time them the same way. Or select clips and use "
          "Edit > Generate Subtitles.",
          "Write lyrics", [allTimed] { return allTimed(LayerKind::text); },
          [this]
          {
              scripts.showTab(ScriptPanel::lyricTab);
              if (countClips(LayerKind::text, false) == 0 && processor.getLyricManager().getNumEvents() == 0)
              {
                  auto& lyrics = scripts.getLyricEditor();
                  lyrics.selectRow(lyrics.getNumEventRows());
              }
              else
              {
                  setTimingArmed(true);
                  context.notice("Timing armed: press Space, then tap Down Arrow as each line starts");
              }
          },
          [this] { return countClips(LayerKind::text, false) == 0 && processor.getLyricManager().getNumEvents() == 0
                              ? juce::String("Write lyrics") : juce::String("Time the lyrics"); } },
        { "Join clips with a transition",
          "Transitions opens in this column: drag one onto the timeline where two clips meet. The quick start comes back when it is placed.",
          "Show transitions", [this] { return processor.getProject().getTransitions().getNumChildren() > 0; },
          [this]
          {
              setQuickStartOpen(false);
              showInspector(ClipWindow::transitionsTab);
              quickStartAwaitsTransition = true;
          } },
        { "Give a clip a look",
          "Select clips, then apply a look from the Looks library (the first clip is selected if none is). Clip Effects fine-tunes it.",
          "Browse looks",
          [this]
          {
              for (const auto& layer : processor.getProject().getLayers())
                  if (TimingProject::kindOf(layer) == LayerKind::video)
                      for (const auto& clip : layer)
                          if (const auto look = clip.getChildWithName(TimingIds::Look); look.getNumProperties() > 0 || look.getNumChildren() > 0)
                              return true;
              return false;
          },
          [this]
          {
              if (context.getChosenClips().isEmpty())
              {
                  const auto clips = scripts.getMediaEditor().getClips();
                  if (!clips.isEmpty()) context.selectClips({ clips[0] });
              }
              openLooks(false);
          } },
        { "Export the video",
          "Export checks the project (untimed clips, missing files), then renders the whole video with the song.",
          "Export video", [this] { return processor.getExportProgress().state == VideoExporter::State::complete; },
          [this] { openExportPanel(); } },
    });
}

void TimingEditor::setQuickStartOpen(bool open)
{
    showQuickStart = open;
    if (open)
    {
        quickStartAwaitsTransition = false;
        setFocusMode(false);
        quickStart.refresh(true);
        quickStartViewport.setViewPosition(0, 0);
    }
    resized();
    repaint();
}

void TimingEditor::showQuickStartIfNew()
{
    // Once ever (kept with the panels' sizes), and only on an empty project.
    const auto file = panelSizesFile();
    if (file == nullptr || file->getBoolValue("quickStartShown", false)) return;
    if (countClips(LayerKind::video, false) > 0 || countClips(LayerKind::text, false) > 0) return;
    file->setValue("quickStartShown", true);
    file->saveIfNeeded();
    setQuickStartOpen(true);
}

// --- Export ----------------------------------------------------------------------------------------------------------

void TimingEditor::commitPendingEdits()
{
    scripts.getLyricEditor().commitPendingText();
}

void TimingEditor::openExportPanel()
{
    if (showExport) return;
    commitPendingEdits();
    setTimingArmed(false);
    setFocusMode(false);
    showExport = true;
    exportPanel.setExportData(processor.getSnapshot()->design, processor.getAudioSampleRate() > 0.0 ? processor.getAudioSampleRate() : 48000.0);
    exportPanel.setFrameFormat(frameFormat());
    exportPanel.setVisible(true);
    exportPanel.toFront(false);
    updateExportChecklist();
    resized();
    repaint();
}

void TimingEditor::updateExportChecklist()
{
    using Level = ExportPanel::ChecklistItem::Level;
    std::vector<ExportPanel::ChecklistItem> items;
    const auto snapshot = processor.getSnapshot();
    const auto& project = processor.getProject();
    int videoClips = 0, videoTimed = 0, lines = 0, linesTimed = 0, missing = 0, emptySubjects = 0, cutouts = 0;
    for (const auto& layer : project.getLayers())
        for (const auto& clip : layer)
        {
            const double start = clip[TimingIds::start];
            const bool timed = std::isfinite(start) && start >= 0.0;
            switch (TimingProject::kindOf(layer))
            {
                case LayerKind::video:
                    ++videoClips;
                    videoTimed += timed ? 1 : 0;
                    if (!TimingProject::mediaFile(project.findMedia(clip[TimingIds::media].toString())).existsAsFile()) ++missing;
                    if (TimingProject::isCutout(clip) && timed)
                    {
                        const auto brush = TimingProject::clipBrush(clip);
                        if (brush.empty() && TimingProject::clipMask(clip).empty()) ++emptySubjects;
                        if (!brush.empty()) ++cutouts;
                    }
                    break;
                case LayerKind::text:
                    ++lines;
                    linesTimed += timed ? 1 : 0;
                    break;
                case LayerKind::audio:
                    if (!TimingProject::mediaFile(project.findMedia(clip[TimingIds::media].toString())).existsAsFile()) ++missing;
                    break;
                case LayerKind::visualizer: // (Drawn from the song: nothing to check.)
                case LayerKind::subject: // (None: they open as video tracks.)
                    break;
            }
        }
    if (videoClips == 0 && lines == 0) items.push_back({ "Nothing on the timeline yet: put clips in the media script, or write lyrics", Level::warning });
    if (videoClips > 0)
        items.push_back(videoTimed == videoClips ? ExportPanel::ChecklistItem { "All " + juce::String(videoClips) + " video clips are timed", Level::ok }
                                                 : ExportPanel::ChecklistItem { juce::String(videoClips - videoTimed) + " of " + juce::String(videoClips)
                                                                                    + " video clips are not timed and will not appear", Level::warning });
    if (lines > 0)
        items.push_back(linesTimed == lines ? ExportPanel::ChecklistItem { "All " + juce::String(lines) + " lyric lines are timed", Level::ok }
                                            : ExportPanel::ChecklistItem { juce::String(lines - linesTimed) + " of " + juce::String(lines)
                                                                               + " lyric lines are not timed and will not appear", Level::warning });
    if (missing > 0)
        items.push_back({ juce::String(missing) + (missing == 1 ? " clip's file is" : " clips' files are") + " missing: right-click them in the media script to find them", Level::warning });
    if (emptySubjects > 0)
        items.push_back({ juce::String(emptySubjects) + (emptySubjects == 1 ? " cut-out has" : " cut-outs have") + " nothing painted yet and show nothing (Masking)", Level::warning });
    if (cutouts > 0)
    {
        // Cut-outs still tracking: the export waits for them.
        int tracking = 0;
        for (const auto& layer : processor.getSnapshot()->layers)
            for (const auto& clip : layer.clips)
                if (clip.roto != nullptr && tracker->progress(*clip.roto) < 0.999f) ++tracking;
        if (tracking > 0)
            items.push_back({ juce::String(tracking) + (tracking == 1 ? " cut-out is" : " cut-outs are") + " still being tracked: the export waits for it",
                              Level::warning });
    }
    const auto settings = exportPanel.getSettings();
    items.push_back({ juce::String(FrameFormats::description(frameFormat())) + " at " + juce::String(settings.width) + " x "
                      + juce::String(settings.height) + ", " + VideoExporter::rateName(settings.fps) + " fps", Level::info });
    if (auto* app = processor.getAppHost())
    {
        const double length = app->getTimelineLength();
        if (app->hasAudio())
            items.push_back({ "With the song " + app->getAudioFile().getFileName() + ": " + TimingUI::clock(length, false) + " of video", Level::ok });
        else if (length > 0.0)
            items.push_back({ "No song: a silent video of " + TimingUI::clock(length, false) + " (to the last clip's end)", Level::info });
    }
    if (snapshot->design.effects.bgTransparent >= 0.5f)
        items.push_back({ VideoExporter::alphaEncoderAvailable()
                              ? "Transparent background: a MOV with alpha (" + VideoExporter::alphaFormatName() + ") for your video editor"
                              : juce::String("Transparent background cannot be exported: the ffmpeg program installed with ")
                                    + Edition::productName + " is missing",
                          VideoExporter::alphaEncoderAvailable() ? Level::info : Level::warning });
    exportPanel.setChecklist(std::move(items));
}

// --- Automatic subtitles (Subtitles.h) ----------------------------------------------------------

void TimingEditor::stopSubtitleThread()
{
    stopSubtitles.store(true);
    if (subtitleThread.joinable()) subtitleThread.join();
    subtitlesBusy.store(false);
}

void TimingEditor::generateSubtitles()
{
    if (subtitlesBusy.load())
    {
        context.notice("Still listening for subtitles...");
        return;
    }
    juce::String why;
    if (!Subtitles::available(why))
    {
        context.notice(why);
        return;
    }
    if (!hasSubtitleSource())
    {
        context.notice("Select the video or audio clips to make subtitles from");
        return;
    }
    auto* window = new juce::AlertWindow("Generate subtitles",
                                         "Listens to the sound of each selected video or audio clip "
                                         "on this computer with Whisper, and adds the words it hears as lyric chunks on a new lyric track "
                                         "(a second one where selected clips play at the same time). "
                                         "A song takes about a tenth of its length or less.",
                                         juce::MessageBoxIconType::NoIcon, this);
    auto languages = Subtitles::languages();
    languages.insert(0, "Told by the sound");
    window->addComboBox("language", languages, "Language");
    const auto stored = processor.getProject().getSetting("subtitleLanguage", juce::String()).toString();
    if (auto* box = window->getComboBoxComponent("language"))
        box->setSelectedItemIndex(juce::jmax(0, languages.indexOf(stored)), juce::dontSendNotification);
    window->addTextEditor("length", juce::String((int)processor.getProject().getSetting("subtitleWords", 7)), "Longest line (words)");
    window->addButton("Generate", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TimingEditor> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int chosen)
    {
        if (safe == nullptr || chosen != 1) return;
        Subtitles::Options options;
        if (auto* box = window->getComboBoxComponent("language"); box != nullptr && box->getSelectedItemIndex() > 0) options.language = box->getText();
        options.maximumWords = juce::jlimit(1, 30, window->getTextEditorContents("length").getIntValue());
        safe->processor.getProject().setSetting("subtitleLanguage", options.language, false);
        safe->processor.getProject().setSetting("subtitleWords", options.maximumWords, false);
        safe->startSubtitles(options);
    }), true);
}

// What subtitles can be made from: the selected video or audio clips, or
// the song while its waveform is selected. (The song works poorly, Whisper
// being made for speech, not singing over music: it is reached only that
// way, and nothing points to it.)
bool TimingEditor::hasSubtitleSource() const
{
    const auto snapshot = processor.getSnapshot();
    const auto selected = context.getSelectedClips();
    if (snapshot != nullptr && !selected.isEmpty())
        for (const auto& layer : snapshot->layers)
            if (layer.kind == LayerKind::video || layer.kind == LayerKind::audio)
                for (const auto& clip : layer.clips)
                    if (selected.contains(clip.id) && snapshot->mediaOf(clip) != nullptr) return true;
    auto* app = processor.getAppHost();
    return selected.isEmpty() && timeline.isSongSelected() && app != nullptr && app->hasAudio();
}

void TimingEditor::startSubtitles(const Subtitles::Options& options)
{
    stopSubtitleThread();
    // What to listen to: every selected video or audio clip's own sound, else the song.
    struct Source { juce::File media; Subtitles::ClipPlacement placement; };
    std::vector<Source> sources;
    juce::File song;
    const auto snapshot = processor.getSnapshot();
    const auto selected = context.getSelectedClips();
    if (snapshot != nullptr && !selected.isEmpty())
        for (const auto& layer : snapshot->layers)
            if (layer.kind == LayerKind::video || layer.kind == LayerKind::audio)
                for (const auto& clip : layer.clips)
                    if (selected.contains(clip.id))
                        if (const auto* file = snapshot->mediaOf(clip))
                            sources.push_back({ file->file, { clip.start, clip.end, clip.in, clip.speed > 1.0e-3 ? clip.speed : 1.0 } });
    if (sources.empty())
    {
        if (auto* app = processor.getAppHost(); app != nullptr && app->hasAudio() && selected.isEmpty() && timeline.isSongSelected())
            song = app->getAudioFile();
        if (!song.existsAsFile())
        {
            context.notice("Select the video or audio clips to make subtitles from");
            return;
        }
    }
    const int clipCount = (int)sources.size();
    context.notice(clipCount > 1 ? "Listening to " + juce::String(clipCount) + " clips for subtitles..."
                   : clipCount == 1 ? juce::String("Listening to the clip for subtitles...") : juce::String("Listening to the song for subtitles..."));
    stopSubtitles.store(false);
    subtitlesBusy.store(true);
    juce::Component::SafePointer<TimingEditor> safe(this);
    subtitleThread = std::thread([this, safe, options, sources, song, token = std::weak_ptr<bool>(subtitleAlive)]
    {
        const auto keepGoing = [this] { return !stopSubtitles.load(); };
        std::vector<Subtitles::Line> lines;
        juce::String error;
        if (sources.empty())
        {
            const auto result = Subtitles::transcribe(song, options, keepGoing);
            error = result.error;
            lines = Subtitles::linesFromWords(result.words, options);
        }
        else
        {
            // Each file is listened to once, however many clips play it; each
            // clip keeps its part, at its speed, where it is on the timeline.
            std::map<juce::String, Subtitles::Result> heard;
            for (const auto& source : sources)
            {
                if (stopSubtitles.load()) return;
                auto found = heard.find(source.media.getFullPathName());
                if (found == heard.end())
                {
                    Subtitles::Result result;
                    // A video's sound, as the audio tracks use it (extracted once, kept
                    // in the cache, put there whole as the mixer puts it).
                    const auto sound = ClipAudio::cachedWavFor(source.media);
                    if (const auto extracted = ClipAudio::extractToCache(source.media, sound); extracted.failed()) result.error = extracted.getErrorMessage();
                    if (result.error.isEmpty()) result = Subtitles::transcribe(sound, options, keepGoing);
                    found = heard.emplace(source.media.getFullPathName(), std::move(result)).first;
                }
                if (found->second.error.isNotEmpty() && error.isEmpty()) error = found->second.error;
                const auto clipLines = Subtitles::linesFromWords(Subtitles::wordsInClip(found->second.words, source.placement), options);
                lines.insert(lines.end(), clipLines.begin(), clipLines.end());
            }
            if (lines.empty() && error.isEmpty()) error = sources.size() > 1 ? "No words were heard in the clips." : "No words were heard in the clip.";
        }
        if (stopSubtitles.load()) return;
        juce::MessageManager::callAsync([safe, token, lines = std::move(lines), error]
        {
            if (token.lock() == nullptr || safe == nullptr) return;
            if (safe->subtitleThread.joinable()) safe->subtitleThread.join();
            safe->subtitlesBusy.store(false);
            if (lines.empty())
            {
                safe->context.notice(error.isNotEmpty() ? "Subtitles: " + error : juce::String("Subtitles: no words were heard"));
                return;
            }
            const auto tracks = Subtitles::intoTracks(lines);
            const int added = safe->addSubtitleLines(lines);
            safe->context.notice("Added " + juce::String(added) + (added == 1 ? " subtitle" : " subtitles")
                                 + (tracks.size() > 1 ? " on " + juce::String((int)tracks.size()) + " new lyric tracks" : juce::String(" on a new lyric track"))
                                 + " (Undo takes them away)");
        });
    });
}

int TimingEditor::addSubtitleLines(const std::vector<Subtitles::Line>& lines)
{
    if (lines.empty()) return 0;
    auto& project = processor.getProject();
    project.beginTransaction("Generate subtitles");
    // Lines that overlap (from clips that play at the same time) go on a
    // track of their own: "Subtitles", "Subtitles 2"...
    const auto tracks = Subtitles::intoTracks(lines);
    juce::StringArray added;
    for (size_t t = 0; t < tracks.size(); ++t)
    {
        const auto layer = project.addLayer(LayerKind::text, t == 0 ? juce::String("Subtitles") : "Subtitles " + juce::String((int)t + 1));
        for (const auto& line : tracks[t])
        {
            const auto clip = project.addTextClip(layer, line.text);
            if (clip.isEmpty()) continue;
            project.setClipTiming(clip, line.start, line.end);
            added.add(clip);
        }
    }
    context.selectClips(added);
    return added.size();
}
