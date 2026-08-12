#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "VideoExporter.h"
#include "CrtRenderer.h"
#include "LyricManager.h"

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

    void feedAudioData(double time, float bass, float mid, float treble, float rms);
    void feedRawAudio(const std::vector<float>& samples);
    bool isCaching() const { return state == CacheState::Caching; }
    bool isIdle() const { return state == CacheState::Idle; }
    void resetCache();

    std::function<void()> onBack;
    std::function<void()> onCacheStart;

private:
    enum class CacheState { Idle, Caching, Ready, Exporting };

    void timerCallback() override;
    void drawWaveform(juce::Graphics& g, juce::Rectangle<int> bounds);

    CacheState state = CacheState::Idle;

    // Cache data
    std::vector<CachedAudioSample> audioCache;
    std::vector<float> rawAudioSamples;
    double cacheStartTime = 0.0;
    double cacheEndTime = 0.0;

    // Cache UI
    juce::TextButton cacheButton{"Start Caching"};
    juce::Label cacheStatusLabel;
    juce::Label cacheTimeLabel;

    // Resolution
    juce::ComboBox resolutionBox;
    juce::Label resolutionLabel;
    juce::Label customResLabel;
    juce::TextEditor customWidth;
    juce::TextEditor customHeight;

    // FPS
    juce::ComboBox fpsBox;
    juce::Label fpsLabel;

    // Bitrate
    juce::Slider bitrateSlider;
    juce::Label bitrateLabel;
    juce::Label bitrateValueLabel;

    // Format
    juce::ComboBox formatBox;
    juce::Label formatLabel;

    // CPU usage
    juce::Label cpuLabel;
    juce::Slider cpuSlider;
    juce::Label cpuValueLabel;

    // Buttons
    juce::TextButton backButton{"Back"};
    juce::TextButton exportButton{"Start Export"};
    juce::TextButton browseButton{"Browse..."};

    // File path
    juce::Label outputLabel;
    juce::TextEditor outputPath;

    // Progress
    double progressValue = 0.0;
    juce::ProgressBar progressBar;

    LyricVSTAudioProcessor* processorPtr = nullptr;
    CrtParams crtParams;
    double audioSampleRate = 44100.0;

    void startExport();
    void startCaching();
    void showCacheControls(bool show);
    void showExportControls(bool show);
    juce::String getOutputPath();
    juce::String formatTime(double seconds);
};
