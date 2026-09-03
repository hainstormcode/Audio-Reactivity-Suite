#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "VideoExporter.h"
#include "CrtRenderer.h"

class ExportPanel : public juce::Component,
                    private juce::Timer
{
public:
    ExportPanel();
    ~ExportPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void setExportData(const CrtParams& params, double sampleRate = 44100.0);
    void updateCrtParams(const CrtParams& params);
    void setProcessor(LyricVSTAudioProcessor* processor);
    bool isExportActive() const;

    std::function<void()> onBack;

private:
    void timerCallback() override;
    void armExport();
    void updateStateDisplay(const VideoExporter::ExportProgress& progress);
    void setControlsEnabled(bool enabled);
    VideoExporter::ExportSettings collectSettings() const;
    juce::String getOutputPath() const;
    static juce::String formatTime(double seconds);

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label stateLabel;
    juce::Label stateDetailLabel;

    juce::ComboBox resolutionBox;
    juce::Label resolutionLabel;
    juce::Label customResLabel;
    juce::TextEditor customWidth;
    juce::TextEditor customHeight;

    juce::ComboBox fpsBox;
    juce::Label fpsLabel;

    juce::Slider bitrateSlider;
    juce::Label bitrateLabel;

    juce::ComboBox formatBox;
    juce::Label formatLabel;

    juce::Slider cpuSlider;
    juce::Label cpuLabel;

    juce::Label outputLabel;
    juce::TextEditor outputPath;
    juce::TextButton browseButton{"Choose File"};

    juce::TextButton backButton{"Back to editor"};
    juce::TextButton armButton{"Arm for DAW Export"};

    double progressValue = 0.0;
    juce::ProgressBar progressBar;

    LyricVSTAudioProcessor* processorPtr = nullptr;
    CrtParams crtParams;
    double audioSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportPanel)
};
