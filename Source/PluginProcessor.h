#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "AudioAnalyzer.h"
#include "VideoExporter.h"

class LyricVSTAudioProcessor : public juce::AudioProcessor
{
public:
    LyricVSTAudioProcessor();
    ~LyricVSTAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    LyricManager& getLyricManager() { return lyricManager; }
    AudioAnalyzer& getAnalyzer() { return analyzer; }
    juce::AudioProcessorValueTreeState& getAPVTS() { return parameters; }
    double getAudioSampleRate() const { return getSampleRate(); }

    // Export lives in the processor so it remains armed when the editor is
    // closed. Audio/video are streamed from the DAW's offline process calls.
    bool armDawExport(const VideoExporter::ExportSettings& settings,
                      const CrtParams& crtParams);
    bool isExporting() const { return exporter.isActive(); }
    void requestExportCancel() { exporter.requestCancel(); }
    VideoExporter::ExportProgress getExportProgress() const { return exporter.getProgress(); }
    VideoExporter& getExporter() { return exporter; }

    CrtParams getCurrentCrtParams() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    LyricManager lyricManager;
    AudioAnalyzer analyzer;
    VideoExporter exporter;
    juce::AudioProcessorValueTreeState parameters;

    int lastLyricIndex = -1;
    bool isRecording = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
