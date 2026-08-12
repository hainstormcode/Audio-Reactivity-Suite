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

    const juce::String getName() const override { return "LyricVST"; }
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
    std::vector<float> getAndClearRawAudio();
    void clearRawAudio();
    double getAudioSampleRate() const { return getSampleRate(); }

    // The exporter lives in the processor, not the editor, so an export keeps
    // running even if the plugin window is closed while the plugin is still
    // instantiated on the track. Progress is polled via getExportProgress().
    void startExport(const VideoExporter::ExportSettings& settings,
                     const CrtParams& crtParams,
                     const std::vector<CachedAudioSample>& cachedAudio,
                     const std::vector<float>& rawAudioSamples,
                     double cacheStartTime,
                     double cacheEndTime,
                     double audioSampleRate);
    bool isExporting() const { return exporter.isExporting(); }
    void requestExportCancel() { exporter.requestCancel(); }
    VideoExporter::ExportProgress getExportProgress() const { return exporter.getProgress(); }
    VideoExporter& getExporter() { return exporter; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    LyricManager lyricManager;
    AudioAnalyzer analyzer;
    VideoExporter exporter;
    juce::AudioProcessorValueTreeState parameters;

    int lastLyricIndex = -1;
    bool isRecording = false;

    std::vector<float> rawAudioBuffer;
    std::mutex rawAudioMutex;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
