#pragma once

#include "PluginProcessor.h"
#include "CrtRenderer.h"
#include "TimelineComponent.h"
#include "PropertyInspector.h"
#include "ExportPanel.h"
#include "PresetManager.h"
#include "LyricLineEditor.h"
#include "ResonanceEngine.h"
#include "LyricLookAndFeel.h"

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
    juce::TooltipWindow tooltipWindow{this, 700};

    // Top panel: CRT preview + lyrics input
    LyricLineEditorComponent lyricEditor;
    CrtRenderer crtRenderer;
    
    // Bottom panel: Timeline + Inspector
    TimelineComponent timeline;
    PropertyInspector inspector;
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
    juce::ComboBox presetSelector;
    juce::TextButton savePresetButton{"Save"};
    juce::TextButton loadPresetButton{"Load"};
    std::unique_ptr<juce::Component> presetOverlay;

    juce::Label statusLabel;
    
    juce::String lastLyricText;
    bool wasDownArrowDown = false;
    bool wasDeleteDown = false;
    int lastSeenStateVersion = 0;
    bool localLyricChange = false;

    // APVTS parameter listeners
    std::atomic<float> glowParam{0.5f};
    std::atomic<float> bloomParam{0.3f};
    std::atomic<float> scanlinesParam{0.2f};
    std::atomic<float> warpParam{0.1f};
    std::atomic<float> noiseParam{0.05f};
    std::atomic<float> chromaticParam{0.1f};
    std::atomic<float> bgBrightnessParam{0.1f};
    std::atomic<float> textSizeParam{60.0f};
    std::atomic<float> opacityParam{1.0f};
    std::atomic<float> shakeParam{0.0f};
    std::atomic<float> sensitivityParam{1.0f};
    std::atomic<float> crtStaticParam{0.0f};
    std::atomic<float> staticBrightnessParam{0.3f};
    std::atomic<float> textBrightnessParam{0.8f};
    std::atomic<float> fontChoiceParam{0.0f};
    std::atomic<float> textHueParam{0.0f};
    std::atomic<float> textSaturationParam{0.0f};
    std::atomic<float> renderScaleParam{0.5f};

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

    // Stub parameters (previously unused)
    std::atomic<float> bgRotationParam{0.0f};
    std::atomic<float> bgScaleParam{1.0f};
    std::atomic<float> bgBlurParam{0.0f};
    std::atomic<float> trackingParam{0.0f};
    std::atomic<float> cameraZoomParam{1.0f};
    std::atomic<float> cameraRotationParam{0.0f};
    std::atomic<float> spectrumInfluenceParam{0.5f};
    std::atomic<float> bassSensParam{1.0f};
    std::atomic<float> midSensParam{1.0f};
    std::atomic<float> trebleSensParam{1.0f};
    std::atomic<float> colorTintParam{0.0f};

    // New effects
    std::atomic<float> shadowOffsetXParam{2.0f};
    std::atomic<float> shadowOffsetYParam{2.0f};
    std::atomic<float> shadowBlurParam{4.0f};
    std::atomic<float> shadowBrightnessParam{0.3f};
    std::atomic<float> filmGrainParam{0.0f};
    std::atomic<float> lightLeakParam{0.0f};
    std::atomic<float> lightLeakHueParam{30.0f};
    std::atomic<float> lineSpacingParam{1.2f};

    // Resonance animation
    std::atomic<float> resonanceAmountParam{0.0f};
    std::atomic<float> resonanceNodeSizeParam{4.0f};
    std::atomic<float> resonanceLineWidthParam{1.5f};
    std::atomic<float> resonanceSpringParam{0.5f};
    std::atomic<float> resonanceDampingParam{0.3f};

    ResonanceEngine resonanceEngine;
    juce::String lastResonanceText;

    void updateCrtParams();
    CrtParams getCurrentCrtParams();
    void wireParameters();
    void refreshPresetList();
    void loadPreset(const VisualPreset& preset);
    void openPresetDialog(bool saveMode);
    void setTimingArmed(bool armed);
    void showCrt() { crtRenderer.setVisible(true); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessorEditor)
};
