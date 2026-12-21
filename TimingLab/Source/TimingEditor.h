#pragma once

#include "PluginProcessor.h"
#include "ClipWindow.h"
#include "ColourPicker.h"
#include "ExportPanel.h"
#include "ExportChecklist.h"
#include "HoverHelp.h"
#include "LayerTimeline.h"
#include "LooksLibrary.h"
#include "FontBrowser.h"
#include "Subtitles.h"
#include <thread>
#include "LyricLookAndFeel.h"
#include "MediaService.h"
#include "MonitorVolume.h"
#include "PresetManager.h"
#include "ProjectWindow.h"
#include "QuickStart.h"
#include "ScriptPanel.h"
#include "TimingPreview.h"
#include "TimingWindow.h"
#include "TransformTool.h"
#include "KeyPicker.h"

// The sound the song makes now, low to high (the status bar).
class TimingMeters final : public juce::Component, public juce::SettableTooltipClient
{
public:
    TimingMeters() { setTooltip("The song's lows, mids and highs, as the looks' audio response hears them"); }
    void setLevels(float bass, float mid, float treble, bool running);
    void paint(juce::Graphics& g) override;

private:
    float levels[3] {};
    float painted[3] { -1.0f, -1.0f, -1.0f };
    bool transportRunning = false;
};

// Timing Lab's window (TIMING_LAB.md, "The window"):
//
//   app bar:   mark, Project, Import, Looks         Preview quality, Auto, Export video
//   left:      the scripts (Lyric script | Media script)
//   middle:    the preview, the transport under it
//   right:     Clip Effects | Transitions    Project Design | Masking
//   bottom:    the timeline: every layer, the song, the ruler
//   status:    help and notices, the song's levels, the preview's load, About
//
// A clip selected anywhere (a script, the timeline) is the one Clip Effects
// edits. Timing is the scripts': Start timing, play, Down Arrow for each
// line or clip in turn. Files dropped anywhere come in: videos into the
// media script (onto a slot or a video layer: there, in order), a
// song, a project, looks.
class TimingEditor final : public juce::AudioProcessorEditor,
                           public juce::DragAndDropContainer,
                           public juce::FileDragAndDropTarget,
                           private juce::Timer,
                           private juce::ChangeListener
{
public:
    explicit TimingEditor(LyricVSTAudioProcessor& processor);
    ~TimingEditor() override;

    // Automatic subtitles (Subtitles.h): asks for the language and the line
    // length, listens to the selected clip's sound (or, with no such clip
    // selected, the song) in the background, and adds the lines heard as
    // lyric chunks on a new lyric track (one undo step).
    void generateSubtitles();
    bool isGeneratingSubtitles() const { return subtitlesBusy.load(); }
    // The lines, as chunks on a new lyric track. Returns how many were added.
    int addSubtitleLines(const std::vector<Subtitles::Line>& lines);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    // Every click in the window (a mouse listener on all of it): a clicked
    // button does not keep the keyboard focus (no focus ring, Return does not
    // press it again), and a click on a surface that takes no keys hands them
    // back to the window's shortcuts (Space, the arrows, timing taps).
    void mouseDown(const juce::MouseEvent& e) override;
    // Tab moves between what takes keys, never onto a button.
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

    // The app's menus.
    void openExportPanel();
    void importMedia();
    // A line being typed in the lyric script goes into the project now (the
    // app saves after this).
    void commitPendingEdits();
    // Left and Right step the playhead whole frames of the export's frame rate.
    bool stepFrames(int frames);

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // For the checks.
    TimingContext& getContext() { return context; }
    ScriptPanel& getScripts() { return scripts; }
    LayerTimeline& getTimeline() { return timeline; }
    juce::String getTempoText() const { return tempoEditor.getText(); }
    // The BPM magnet (moved clips snap to the beat), and the playhead's
    // magnet (it snaps to clips' starts and ends), as their buttons set them.
    void setBeatSnap(bool on);
    void setPlayheadSnap(bool on);

    // Edit > Cut, Copy, Paste, Duplicate (the selected clips; the clipboard
    // is the app's, so clips paste into another project too) and Quantize
    // (Cmd-U: the selected clips' starts, and set ends, to the nearest beat;
    // nothing selected: the clips of the script on show). Each says what it
    // did on the status bar; false when there was nothing to do.
    bool copyClips(bool cut);
    bool pasteClips();
    bool duplicateClips();
    // The selected clip's settings (the first chosen), and pasted onto the selected clips.
    bool copyClipSettings();
    bool pasteClipSettings();
    bool quantizeClips();
    // Edit > Split at Playhead (Cmd-E): the selected video and audio clips
    // under the playhead each become two clips there (only the selected
    // ones; with none selected, nothing is split). One undo joins them all.
    bool splitClips();
    bool canPaste() const { return !clipboard().empty(); }
    bool hasSelectedClips() const { return !context.getSelectedClips().isEmpty(); }
    ClipWindow& getClipWindow() { return clipWindow; }
    ExportPanel& getExportPanel() { return exportPanel; }
    ProjectWindow& getProjectWindow() { return projectWindow; }
    TimingPreview& getPreview() { return preview; }
    // The preview's move tool, on or off (its icon at the preview's bottom left).
    void setMoveTool(bool on);
    bool isMoveToolOn() const { return moveButton.getToggleState(); }
    TransformTool& getTransformTool() { return transformTool; }
    bool isTimingArmed() const { return timingArmed; }
    // Project > Clear all timing, once it is confirmed: every clip of a
    // script (video clips, lyric lines) leaves the timeline, to be timed
    // again; cut-outs and audio clips, in no script, keep their timing. One
    // undo step; the status bar says how many clips it cleared.
    void clearScriptTiming();
    void setTimingArmed(bool armed);
    // Down Arrow while timing is armed (the window, or the app's content
    // around it, was sent the key): times the next line or clip, once per
    // press. False when not armed (the key is someone else's then).
    bool timingKeyPressed();
    // A timing tap now (Down Arrow), on the script on show.
    void recordTimingTap(double time);
    // The right column's tab: 0 Clip Effects, 1 Transitions, 2 Project Design, 3 Masking.
    void showInspector(int tab);
    int getInspector() const { return inspectorTabs.getCurrent(); }
    // Imports video files (TimingContext::importVideos).
    void importVideos(const juce::Array<juce::File>& files, const juce::String& layerId, int index, double start);

    // The quick start (QuickStart.h), in the right column in place of the
    // tab on show. Help > Quick Start and Project > Quick start open it; the
    // app opens it once by itself, the first time it starts on an empty project.
    void setQuickStartOpen(bool open);
    bool isQuickStartOpen() const { return showQuickStart; }
    void showQuickStartIfNew();
    TimingQuickStart& getQuickStart() { return quickStart; }
    // Its steps, in order.
    enum QuickStep { clipsStep, subdivideStep, songStep, timeClipsStep, wordsStep, transitionStep, lookStep, exportStep };

private:
    LyricVSTAudioProcessor& processor;
    LyricLookAndFeel lookAndFeel;
    HoverHelp hoverHelp;
    MediaService media;
    TimingContext context;
    PresetManager presets;
    // Audio Playground's looks (its factory looks and its library): a visualizer clip's.
    PresetManager visualizerPresets { true };

    // The app bar.
    juce::TextButton projectButton { "Project" }, importButton { "Import" }, looksButton { "Looks" };
    // The magnet: clips, their edges and transitions snap to the song's beats.
    juce::TextButton magnetButton, beatMagnetButton;
    juce::Slider qualitySlider;
    juce::Label qualityLabel;
    juce::TextButton autoQualityButton { "Auto" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> qualityAttachment;
    juce::TextButton exportButton { "Export video" };

    // The panels.
    ScriptPanel scripts;
    TimingPreview preview;
    // The move tool (its icon at the preview's bottom left): clips and
    // subjects dragged, scaled and turned on the preview.
    TransformTool transformTool { context };
    // Masking > Key's eyedropper, over the preview while picking.
    KeyPicker keyPicker { context };
    bool pickingKey = false;
    void startKeyPicker();
    juce::TextButton moveButton;
    LayerTimeline timeline;
    TimingUI::TabStrip inspectorTabs { { "Clip Effects", "Position", "Transitions", "Project Design", "Masking" },
                                       { "The selected clips' own look: playback and effects",
                                         "Where the selected clips sit: position, size, rotation, crop (or drag them on the preview)",
                                         "Transitions between clips: drag one onto the timeline",
                                         "What the whole video shares: frame, background, scene and movement",
                                         "Cut a video clip's subject out (the masking brush): paint it, and it is tracked through the clip" } };
    ClipWindow clipWindow;
    ProjectWindow projectWindow;
    TimingQuickStart quickStart;
    juce::Viewport quickStartViewport;
    // Open; and closed by its transition step, to come back with the first transition.
    bool showQuickStart = false, quickStartAwaitsTransition = false;
    void setUpQuickStart();
    int countClips(LayerKind kind, bool timedOnly) const;

    // Under the preview: the transport.
    // The transport: rewind, a frame back, play / pause, a frame on, fast forward (icons).
    juce::TextButton rewindButton, backButton, playButton, forwardButton, fastButton, focusButton { "Focus" };
    // Rewind and fast forward: a second a click (held: on and on); Shift: to the start or end.
    void shuttle(int direction, bool toEnd);
    juce::Label timeLabel, tempoLabel;
    LyricTextEditor tempoEditor;
    // The tempo as the field last showed it, and the tempo detections seen.
    double shownTempo = -1.0;
    int seenDetections = 0;
    bool wasDetecting = false;
    void updateTempo();
    std::unique_ptr<MonitorVolume> monitorVolume;
    bool focusMode = false;

    // Timing: each script's Start timing, and the line under its tools.
    juce::TextButton lyricTimingButton { "Start timing" }, mediaTimingButton { "Start timing" };
    juce::Label lyricHint, mediaHint;
    bool timingArmed = false, timingPlaybackObserved = false, wasDownDown = false, recordingTap = false;
    bool keysAreOurs() const;
    void tapNow();
    void pollTimingKey();
    double armedAt = 0.0;

    // The status bar.
    TimingMeters meters;
    juce::Label loadLabel;
    juce::TextButton aboutButton { "About" };
    double lastBusyMs = 0.0, lastLoadSampleMs = 0.0;
    float load = 0.0f;

    // The export page, and what lies over the window.
    ExportPanel exportPanel;
    ExportChecklist exportChecklist;
    bool showExport = false;
    std::unique_ptr<LooksLibrary> looksOverlay;
    std::unique_ptr<FontBrowser> fontsOverlay;
    // Subtitles being listened for (a thread of its own; stopped with the window).
    std::thread subtitleThread;
    std::atomic<bool> subtitlesBusy { false }, stopSubtitles { false };
    std::shared_ptr<bool> subtitleAlive = std::make_shared<bool>(true);
    void startSubtitles(const Subtitles::Options& options);
    bool hasSubtitleSource() const;
    void stopSubtitleThread();
    std::unique_ptr<ColourPickerOverlay> colourPicker;
    std::unique_ptr<juce::FileChooser> chooser;
    bool fileDragOver = false;

    // What the preview showed last.
    double playhead = 0.0;
    bool playing = false;
    double lastInteractionMs = 0.0;
    int lastVersion = -1;
    juce::String lastSolo;
    std::shared_ptr<const TimingSnapshot> soundedSnapshot; // The one the audio tracks play from.

    // The panels' edges, dragged to resize them (the timeline's top, the
    // scripts' right edge, the right column's left edge); double-clicked,
    // back to their size for the window. Kept for the next time the app opens.
    class PanelDivider final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit PanelDivider(bool acrossTheWindow);
        std::function<void()> onStart, onEnd, onReset;
        std::function<void(int moved)> onDrag; // Pixels from where the drag began.
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override { repaint(); }
        void mouseExit(const juce::MouseEvent&) override { repaint(); }
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;

    private:
        const bool horizontal; // A line across the window (moved up and down).
        bool dragging = false;
    };
    PanelDivider timelineDivider { true }, leftDivider { false }, rightDivider { false };
    // The panels' sizes as dragged (-1: for the window, as it opens).
    int timelineSize = -1, leftSize = -1, rightSize = -1, sizeAtDragStart = 0;
    void loadPanelSizes();
    void savePanelSizes();
    int clampedTimeline(int wanted) const;
    int clampedLeft(int wanted) const;
    int clampedRight(int wanted) const;

public:
    // The panels' sizes (the checks; -1: for the window).
    void setPanelSizes(int timeline, int left, int right);
    juce::Rectangle<int> getTimelineBounds() const { return timeline.getBounds(); }

private:
    struct Regions
    {
        juce::Rectangle<int> appBar, status, left, scripts, stage, preview, stageBar, right, inspectorHeader, inspector, timeline;
    };
    Regions regions() const;

    void layOutAppBar(juce::Rectangle<int> bar);
    void layOutStageBar(juce::Rectangle<int> bar);
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    // Cut-outs' tracking (the masking brush), kept up with the project: each
    // painted cut-out tracked in the background as it is now.
    juce::SharedResourcePointer<Roto::Tracker> tracker;
    std::shared_ptr<const TimingSnapshot> trackedSnapshot;
    juce::StringArray trackedClips;
    int lastRotoVersion = -1;
    void updateTracking(const std::shared_ptr<const TimingSnapshot>& snapshot);
    void feedPreview();
    void updateTransport();
    void updateTiming();
    void updateExportChecklist();
    void updateLoad();
    FrameFormat frameFormat() const;

    void chooseVideos(const juce::String& layerId, int index);
    void chooseSong();
    void chooseLut();
    void showProjectMenu();
    void openLooks(bool save);
    // The font browser (FontBrowser.h), for the Typeface the panel edits.
    // (`spamList`: as Font spam's list of fonts, from that effect's page.)
    void openFontBrowser(DesignPanel& panel, bool spamList = false);
    void openColourPicker(const ColourSpec& spec);
    void startMasking(const juce::String& clipId);
    void setFocusMode(bool focus);
    void applyTempo();
    void clearAllTiming();
    static std::vector<TimingProject::ClipCopy>& clipboard();
    // New clips from copies at `at` (the clips' moment), selected; the
    // playhead goes to their end, so pasting again puts the next after them.
    void placeCopies(const std::vector<TimingProject::ClipCopy>& copies, double at, const juce::String& what, bool movePlayhead);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimingEditor)
};
