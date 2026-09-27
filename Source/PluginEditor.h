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
#include "PreviewWelcome.h"
#include "HoverHelp.h"
#include "TemplateManager.h"
#include "NewcomerTour.h"
#include "PresetBlendBar.h"
#include "LookAdvice.h"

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

class LyricVSTAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer,
                                     private juce::AudioProcessorValueTreeState::Listener,
                                     private juce::ComboBox::Listener
{
public:
    LyricVSTAudioProcessorEditor(LyricVSTAudioProcessor&);
    ~LyricVSTAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    
    void timerCallback() override;

    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void comboBoxChanged(juce::ComboBox* comboBoxThatHasChanged) override;

private:
    LyricVSTAudioProcessor& processor;
    LyricLookAndFeel lookAndFeel;
    HoverHelp hoverHelp;

    // Top panel: CRT preview + lyrics input
    LyricLineEditorComponent lyricEditor;
    LyricPreview lyricPreview;
    PreviewWelcome previewWelcome;
    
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
    juce::TextButton clearTimingButton{"Clear Timing"};
    juce::TextButton timingModeButton{"Start timing"};
    juce::TextButton timelineZoomOutButton{"-"};
    juce::TextButton timelineFitButton{"Fit"};
    juce::TextButton timelineZoomInButton{"+"};
    bool timingModeActive = false;
    bool timingPlaybackObserved = false;
    double timingGlowStartedMs = 0.0;

    // Fullscreen preview
    juce::TextButton fullscreenButton{"Fullscreen"};
    bool previewFullscreen = false;

    // Presets
    PresetManager presetManager;
    PresetBlendBar blendBar { processor, presetManager };
    juce::ComboBox presetSelector;
    juce::TextButton savePresetButton{"Save"};
    juce::TextButton loadPresetButton{"Load"};
    std::unique_ptr<juce::Component> presetOverlay;
    // Templates (all snapshots), preset banks and the newcomer demo/tour.
    TemplateManager templates { presetManager };
    juce::TextButton templatesButton { "Templates" };
    std::unique_ptr<NewcomerTour> tour;
    std::unique_ptr<juce::FileChooser> bankChooser;
    void showTemplatesMenu();
    void promptSaveTemplate();
    void exportPresetBank();
    void importPresetBank();
    void startNewcomerDemo();
    void startTour();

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

    // Preview quality slider (top right)
    juce::Slider previewQualitySlider;
    juce::Label previewQualityLabel;
    AudioMeterStrip audioMeters;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> previewQualityAttachment;

    bool transportPlaying = false;
    double transportTime = 0.0;
    juce::TextButton scriptTabButton{"Script"};
    juce::TextButton designTabButton{"Design"};
    bool compactDesignPage = false;

    void updateLook();
    bool comparingKeyHeld = false;
    std::shared_ptr<const PresetBlendBank> previewBankSource, previewBank;
    PreviewOverride previewBankView;
    // Gives each tagged section its own snapshot and a Blend lane that
    // moves between them at the section starts.
    void makeSnapshotPerSection();
    void wireParameters();
    void refreshPresetList();
    void loadPreset(const VisualPreset& preset);
    void openPresetDialog(bool saveMode);
    void setTimingArmed(bool armed);
    void updatePreviewVisibility();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessorEditor)
};
