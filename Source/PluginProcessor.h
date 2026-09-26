#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "AudioAnalyzer.h"
#include "VideoExporter.h"
#include "PresetBlend.h"
#include "AudioVisual.h"
#include <map>

class LyricVSTAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::Timer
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
    // Live audio for visualizations in the preview.
    std::shared_ptr<const AudioVisualFrame> getAudioVisualFrame() const { return visualFeed.snapshot(); }
    juce::AudioProcessorValueTreeState& getAPVTS() { return parameters; }
    const juce::AudioProcessorValueTreeState& getAPVTS() const { return parameters; }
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
    // The look being edited, read from the look layer (see below).
    CrtParams getRawCrtParams() const;
    // The host-visible parameter values (only differ from the layer after a
    // snapshot was entered, until the user or host changes a parameter).
    CrtParams readHostLook() const;

    // Look layer: an internal copy of every visual parameter. It is what
    // renders and what Design shows. Host parameter changes (slider drags,
    // automation, presets) are copied into it; entering snapshots (clicks,
    // Blend moving between snapshots, removal) reloads it silently, so Blend
    // never writes parameter values, gestures or undo steps to the DAW.
    void loadLayer(const CrtParams& look);
    float getLayerValue(const juce::String& parameterID) const; // NaN if not a look parameter.
    int getLayerVersion() const { return layerVersion.load(); }
    // The bank and custom font are immutable snapshots, swapped under a
    // per-instance spin lock (std::atomic_load on shared_ptr hides a global
    // mutex pool shared by every plugin instance).
    std::shared_ptr<const PresetBlendBank> getBlendBank() const
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        return blendBank;
    }
    std::shared_ptr<const CustomFontState> getCustomFont() const
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        return customFont;
    }
    // Undoable edits (adding/removing snapshots, presets) create a content
    // revision; transitions and entering snapshots do not.
    void setBlendBank(PresetBlendBank bank, bool undoable = true);
    // Home is the snapshot nearest Blend. When Blend moves, the nearest
    // snapshot is entered (keeping the edits of the one being left).
    int getHomeSnapshot() const;
    void followBlendHome();
    CrtParams getPreviewCrtParams() const;
    // Store the live parameters in the entered slot, then load another slot's
    // look into the parameters so Design edits that slot.
    void enterBlendSlot(int index);
    // Undoable. Removing the entered snapshot enters the new home snapshot.
    void removeSnapshot(int index);
    // Replaces every snapshot (undoable), loads the entered one into the look
    // layer and moves Blend. Used by templates.
    void applyTemplateBank(PresetBlendBank bank, float blend);
    const CrtParams& getDefaultLook() const { return defaultLook; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    // Non-numeric content is represented to the host by an append-only edit
    // revision. Its snapshots travel with the project, including redo branches.
    static constexpr int maximumContentRevision = 1000000;
    void applyPendingContentEdit();
    void setCustomFontPath(const juce::String& path);

private:
    LyricManager lyricManager;
    AudioAnalyzer analyzer;
    AudioVisualFeed visualFeed;
    VideoExporter exporter;
    juce::AudioProcessorValueTreeState parameters;
    std::shared_ptr<const PresetBlendBank> blendBank;
    std::shared_ptr<const CustomFontState> customFont;
    juce::String loadedCustomFontPath;
    mutable juce::SpinLock snapshotLock;
    // Loads the custom font whenever the project's font path changes.
    void refreshCustomFont();
    // Parameter value pointers resolved once, instead of a string lookup per
    // field on every getRawCrtParams call.
    std::vector<std::pair<float CrtParams::*, std::atomic<float>*>> rawFields;
    std::vector<std::pair<float CreativeEffects::*, std::atomic<float>*>> rawEffects;
    std::atomic<float>* rawFontChoice = nullptr;
    std::atomic<float>* rawBlend = nullptr;
    // Look layer storage: one value per visual field, effect and the font.
    std::vector<std::pair<float CrtParams::*, std::unique_ptr<std::atomic<float>>>> layerFields;
    std::vector<std::pair<float CreativeEffects::*, std::unique_ptr<std::atomic<float>>>> layerEffects;
    std::atomic<float> layerFontChoice { 0.0f };
    std::map<juce::String, std::atomic<float>*> layerById; // Built once; read-only after.
    std::atomic<int> layerVersion { 0 };
    CrtParams defaultLook;
    float blendAtEnter = 0.0f;
    void restoreBlendBank(const juce::ValueTree& state);
    juce::CriticalSection contentLock;
    // Undo snapshots hold references to immutable trees: the lyric state and
    // the published snapshot bank are replaced on edit, never mutated in place,
    // so unchanged parts are shared between revisions rather than copied.
    struct ContentSnapshot
    {
        juce::ValueTree lyrics, blend;
        juce::var customFontPath;
    };
    std::map<int, ContentSnapshot> contentHistory;
    juce::ValueTree blendBankState; // Serialised form of blendBank (shared, immutable).
    void publishBlendBank(PresetBlendBank bank);
    std::atomic<int> requestedContentRevision { -1 };
    std::atomic<bool> publishingContent { false };
    int currentContentRevision = 0;
    int nextContentRevision = 1;
    juce::RangedAudioParameter* activeContentParameter = nullptr;
    void beginContentEdit(bool scriptEdit = false);
    int readContentRevision() const;
    void endContentEdit();
    ContentSnapshot captureContent() const;
    void restoreContentHistory(const juce::XmlElement* history);
    void parameterChanged(const juce::String&, float) override;
    void timerCallback() override
    {
        applyPendingContentEdit();
        followBlendHome();
    }


    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
