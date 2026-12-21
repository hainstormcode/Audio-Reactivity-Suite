#pragma once

#include "PluginProcessor.h"
#include "LyricPreview.h"
#include "LookParams.h"
#include "TimelineComponent.h"
#include "DesignPanel.h"
#include "ExportPanel.h"
#include "PresetManager.h"
#include "LyricLineEditor.h"
#include "LyricLookAndFeel.h"
#include "QuickMacros.h"
#include "MonitorVolume.h"
#include "HoverHelp.h"
#include "LookLibrary.h"
#include "NewcomerTour.h"
#include "PresetBlendBar.h"
#include "LookAdvice.h"
#include "RenderCost.h"
#include "FrameFormats.h"
#include "QuickStart.h"
#include <optional>

class AudioMeterStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setLevels(float bass, float mid, float treble);
    void setTransportRunning(bool running);
    void paint(juce::Graphics&) override;

private:
    float bassLevel = 0.0f;
    float midLevel = 0.0f;
    float trebleLevel = 0.0f;
    bool transportRunning = false;
    std::array<float, 3> paintedLevels {}; // Levels as last drawn.
};

// Preview header: how heavy the look is to render, and which part of it
// costs the most. Click to open that part on the look stack.
class RenderCostMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    RenderCostMeter();
    // `busyMs`: the preview's total render time so far; the meter shows the
    // share of real time spent rendering (0 while nothing renders).
    void update(double busyMs, const RenderCost& lastFrame, float quality, int framesPerSecond);
    std::function<void(int part)> onShowPart;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    RenderCost cost;
    bool known = false;
    float load = 0.0f;       // Smoothed share of time busy (1 = rendering non-stop).
    float paintedLoad = -1.0f;
    double lastBusyMs = -1.0, lastSampleMs = 0.0;
};

// Drawn over the preview: the platform-safe part of the frame, with the
// rest dimmed.
class SafeAreaOverlay final : public juce::Component
{
public:
    SafeAreaOverlay() { setInterceptsMouseClicks(false, false); }
    FrameFormat format = FrameFormat::landscape;
    void paint(juce::Graphics& g) override;
};

class LyricVSTAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public juce::FileDragAndDropTarget,
                                     private juce::Timer,
                                     private juce::AudioProcessorValueTreeState::Listener
{
public:
    LyricVSTAudioProcessorEditor(LyricVSTAudioProcessor&);
    ~LyricVSTAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;
    
    void timerCallback() override;

    void parameterChanged(const juce::String& parameterID, float newValue) override;

    // The app: shows the export page (File > Export Video).
    void openExportPanel();
    // The app, before it saves or asks to save: a script line still being
    // typed becomes part of the project.
    void commitPendingEdits();
    // Edit > Quantize to the Beat (Command-U, Ctrl-U on Windows): the selected
    // lines' cues (every timed cue when none of them is) onto the beats: the
    // song's in the app, the DAW project's in a plug-in. One undo.
    bool quantizeCues();
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    // Project > Newcomer Demo: three example looks, demo lines in an empty
    // script, then the guided tour and the quick start.
    void startNewcomerDemo();
    // Project > Import snapshots: another project's snapshots and settings
    // replace this one's (not its script, Blend lane or song). Also a project
    // dropped on the plug-in.
    void importProjectSnapshots(const juce::File& project);
    // The first time Lyric Video Maker is opened on a computer (the app, or
    // the plug-in in a host), on an empty project, the Newcomer Demo starts
    // by itself, once: a file in the user's library remembers it. Called a
    // moment after the editor opens. True if it started the demo.
    bool runFirstLaunchDemoIfDue();
    // Tests: 1 always allows the first-launch demo, 0 never; -1 (the
    // default) allows it in the products only (a plug-in format or the app),
    // never in a test program.
    static void setFirstLaunchDemoForTesting(int allowed);
    static juce::File firstLaunchMarker();
    // The app: moves the playhead by whole frames of the export's frame rate
    // (Left and Right arrows), pausing playback first. False without a song.
    bool stepFrames(int frames);
    // The app: drop a song anywhere on the window (or a project to open it).
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    LyricVSTAudioProcessor& processor;
    LyricLookAndFeel lookAndFeel;
    HoverHelp hoverHelp;

    // Top panel: CRT preview + lyrics input
    LyricLineEditorComponent lyricEditor;
    LyricPreview lyricPreview;
    
    // Bottom panel: Timeline + Inspector
    TimelineComponent timeline;
    DesignPanel inspector;
    juce::Viewport settingsViewport;

    // Export
    juce::TextButton exportButton{"Export Video"};
    ExportPanel exportPanel;
    bool showExportPanel = false;
    bool exportPanelAutoShown = false;

    // Timeline
    juce::TextButton clearTimingButton{"Clear timing"};
    juce::TextButton timingModeButton{"Start timing"};
    juce::TextButton timelineZoomOutButton{"-"};
    juce::TextButton timelineFitButton{"Fit"};
    juce::TextButton timelineZoomInButton{"+"};
    bool timingModeActive = false;
    void recordTimingTap(double time);
    // The keyboard is the editor's for timing keys (not a text field, menu or slider).
    bool timingKeysReachEditor() const;
    void confirmClearTiming();
    bool timingPlaybackObserved = false;
    double timingGlowStartedMs = 0.0;

    // Fullscreen preview
    juce::TextButton fullscreenButton{"Fullscreen"};
    bool previewFullscreen = false;

    // Looks: the library window (browse, apply, save).
    PresetManager presetManager;
    PresetBlendBar blendBar { processor, presetManager };
    juce::TextButton aboutButton { "About" }; // Version, third-party notices and the licence.
    juce::TextButton looksButton { "Looks" };
    int transitionPreview = -1;           // A transition node under the pointer (loops in the preview).
    double transitionPreviewStartMs = 0.0;
    int lastPreviewState = 0;
    juce::String lastEnteredName; // The snapshot named in the Design header.
    std::unique_ptr<juce::Component> presetOverlay;
    // Quick start: the guided first run, in the Design column.
    QuickStartPanel quickStart { processor.getAPVTS() };
    juce::Viewport quickStartViewport;
    bool showQuickStart = false;
    bool quickStartLookPicked = false, quickStartSectionsTried = false, snapshotsPerSectionMade = false;
    void setQuickStartOpen(bool open);
    // First-use tips for effect combinations (each shown once per project).
    double lastTipMs = 0.0;
    void showCombinationTips();
    // Replaces the edited look (one host edit per control) and names the step.
    void applyLook(const LookParams& look, const juce::String& label, const juce::String& snapshotName = {});
    // Project: another project's snapshots, look files and banks, the demo and tour.
    juce::TextButton projectButton { "Project" };
    // Control search, beside Project and Looks: results show on the look stack.
    ClickToFocusEditor controlSearch;
    // Energy, Grit and Chaos, beside the search (Lyric Video Maker only).
    QuickMacros quickMacros;
    std::unique_ptr<NewcomerTour> tour;
    std::unique_ptr<juce::FileChooser> bankChooser;
    void showProjectMenu();
    // Another project's snapshots and settings (AppProject::readSnapshots):
    // not its script, Blend lane or song.
    void chooseProjectToImport();
    // In a DAW: the plug-in's state as a project file (no song), for the app
    // to open or another project to import.
    void chooseProjectFileToSave(bool sharing = false);
    void chooseLookFilesToImport();
    juce::File lastImportFolder; // Where projects were last imported from or saved.
    void exportPresetBank();
    void importPresetBank();
    void startTour();
    // Selects the Script's new-line row, with the script shown, for typing or
    // pasting the first lyric (the quick start's Add lyrics).
    void focusScriptForNewLine();

    juce::Label statusLabel;
    
    juce::String lastLyricText;
    bool wasDownArrowDown = false;
    bool wasDeleteDown = false;
    int lastSeenStateVersion = 0;
    int lastLayerVersion = -1; // Look layer reloads shown in Design.
    // Previous/next cue details for the preview depend only on the active cue
    // and the script; only elapsed/timeline time change between frames.
    int contextCueIndex = -2;
    int contextStateVersion = -1;
    LyricRenderContext cueContext;
    std::vector<juce::String> normalisedLines; // The script's lines for Repetition, per script version.

    // Preview quality slider (top right)
    juce::Slider previewQualitySlider;
    juce::Label previewQualityLabel;
    // Auto: lower quality while something changes, full again when idle.
    juce::TextButton autoQualityButton { "Auto" };
    RenderCostMeter costMeter;
    // The video's shape (preview, safe areas, export sizes).
    juce::TextButton formatButton { "16:9" };
    SafeAreaOverlay safeArea;
    FrameFormat frameFormat() const;
    bool showSafeAreas() const;
    void showFormatMenu();
    void updateExportChecklist();
    // The colour picker (over the editor, leaving the preview clear).
    std::unique_ptr<ColourPickerOverlay> colourPicker;
    void openColourPicker(const ColourSpec& spec);
    std::pair<juce::Rectangle<int>, juce::Rectangle<int>> colourPickerAreas() const;
    std::unique_ptr<juce::FileChooser> lutChooser;
    void chooseLut();
    LookParams lastQualityLook;
    int lastQualityLayer = -1;
    double lastQualityTime = -1.0, lastInteractionMs = 0.0;
    void updatePreviewQuality();
    // What a preview frame is drawn from (see feedPreviewAudio).
    static constexpr int editorTimerHz = 15;
    void feedPreview();
    void feedPreviewAudio();
    void feedPreviewLyric(bool isPlaying, bool hasTransportPosition, double currentTime);
    AudioMeterStrip audioMeters;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> previewQualityAttachment;

    bool transportPlaying = false;
    double transportTime = 0.0;
    // The app's transport, in the timeline's header: play, the time, the
    // tempo and the monitor volume.
    juce::TextButton transportPlayButton { "Play" };
    juce::Label transportTimeLabel, tempoLabel;
    LyricTextEditor tempoEditor;
    std::unique_ptr<MonitorVolume> monitorVolume;
    void setTransportVisible(bool visible);
    void updateTransportDisplay();
    void applyTempo();
    // The tempo as the field last showed it, and the tempo detections seen.
    double shownTempo = -1.0;
    int seenTempoDetections = 0;
    bool wasDetectingTempo = false;
    void updateTempo();
    juce::TextButton scriptTabButton{"Script"};
    juce::TextButton designTabButton{"Design"};
    bool compactDesignPage = false;

    void updateLook();
    std::shared_ptr<const PresetBlendBank> previewBankSource, previewBank;
    PreviewOverride previewBankView;
    // Gives each tagged section its own snapshot (in the app, also a Blend lane
    // that moves between them at the section starts).
    void makeSnapshotPerSection();
    void wireParameters();
    void loadPreset(const VisualPreset& preset);
    // The Looks library over the editor; saveMode names and saves the edited look.
    void openLooksLibrary(bool saveMode);
    // The font browser (FontBrowser.h), for the Typeface of the look being edited.
    // (`spamList`: as Font spam's list of fonts, from that effect's page.)
    void openFontBrowser(bool spamList = false);
    void setTimingArmed(bool armed);
    void updatePreviewVisibility();
    static juce::String previewPlaceholder();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessorEditor)
};
