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

    // The exporter and audio cache live in the processor, not the editor, so an
    // export keeps running and keeps its cached audio even if the plugin window
    // is closed while the plugin is still instantiated on the track. Progress
    // is polled via getExportProgress().
    void startAudioCache();
    void feedAudioCache(double time, float bass, float mid, float treble, float rms);
    void feedRawAudioSamples(const std::vector<float>& samples);
    void clearAudioCache();
    bool hasAudioCache() const;
    double getCacheStartTime() const;
    double getCacheEndTime() const;
    const std::vector<CachedAudioSample>& getAudioCache() const;

    void startExport(const VideoExporter::ExportSettings& settings,
                     const CrtParams& crtParams,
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

    // Audio captured while caching, owned here so it survives window close.
    std::vector<CachedAudioSample> audioCache;
    std::vector<float> audioRawSamples;
    double audioCacheStartTime = 0.0;
    double audioCacheEndTime = 0.0;

    int lastLyricIndex = -1;
    bool isRecording = false;

    std::vector<float> rawAudioBuffer;
    std::mutex rawAudioMutex;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
