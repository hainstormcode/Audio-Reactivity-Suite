#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "AudioAnalyzer.h"
#include "VideoExporter.h"
#include "PresetBlend.h"
#include "AudioVisual.h"
#include "AppHost.h"
#include "RenderKit.h"
#include "BeatGrid.h"
#include <array>
#include <map>
#include <functional>

class LyricVSTAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AudioProcessorParameter::Listener,
                              private juce::Timer
{
public:
    LyricVSTAudioProcessor();
    ~LyricVSTAudioProcessor() override;
    // The app's processor: a plug-in of type Standalone (wrapperType). JUCE 8
    // gives a new processor the type set by setTypeOfNextNewPlugin, not
    // PluginHostType's global, so this sets it around the construction.
    static std::unique_ptr<LyricVSTAudioProcessor> createForApp();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    // As many channels out as in (the sound passes through), mono or stereo.
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
        return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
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
    void getStateForSharing(juce::MemoryBlock& destData) { captureState(true)(destData); }
    // Capture on the message thread for autosave. The encoder owns all its
    // data and can outlive the session. Hosts still get a synchronous result.
    using StateEncoder = std::function<void(juce::MemoryBlock&)>;
    StateEncoder captureState(bool sharing = false);
    void setStateInformation(const void* data, int sizeInBytes) override;

    LyricManager& getLyricManager() { return lyricManager; }
    // The export page's settings (frame rate, size, bitrate, format, colour),
    // kept with the project: in the plug-in's state (the DAW's session, and
    // project files). Absent: the fallback.
    juce::var getExportSetting(const juce::String& name, const juce::var& fallback) const
    {
        return parameters.state.getProperty("export_" + name, fallback);
    }
    void setExportSetting(const juce::String& name, const juce::var& value)
    {
        if (parameters.state.getProperty("export_" + name) != value) parameters.state.setProperty("export_" + name, value, nullptr);
    }
    AudioAnalyzer& getAnalyzer() { return analyzer; }
    // Live audio for visualizations in the preview.
    std::shared_ptr<const AudioVisualFrame> getAudioVisualFrame() const { return visualFeed.snapshot(); }
    juce::AudioProcessorValueTreeState& getAPVTS() { return parameters; }
    const juce::AudioProcessorValueTreeState& getAPVTS() const { return parameters; }
    double getAudioSampleRate() const { return getSampleRate(); }

    // Export lives in the processor so it remains armed when the editor is
    // closed. Audio/video are streamed from the DAW's offline process calls.
    bool armDawExport(const VideoExporter::ExportSettings& settings,
                      const LookParams& crtParams);
    bool isExporting() const { return exporter.isActive(); }
    void requestExportCancel() { exporter.requestCancel(); }
    VideoExporter::ExportProgress getExportProgress() const { return exporter.getProgress(); }
    VideoExporter& getExporter() { return exporter; }

    // Running as the Lyric Video Maker / Audio Playground app: the app's audio track,
    // transport and export (nullptr inside a DAW).
    void setAppHost(AppHost* host) { appHost = host; }
    AppHost* getAppHost() const { return appHost; }

    LookParams getCurrentLook() const;
    // The Blend position in use: the Blend parameter, or the script's Blend
    // lane at the transport time when the lane is followed.
    float getEffectiveBlend() const;
    float getEffectiveBlendAt(double time) const;
    // The transport time the preview shows (from the host, or the editor
    // while stopped), for the Blend lane.
    void setPreviewTime(double seconds) { transportSeconds.store(seconds); }
    double getTransportSeconds() const { return transportSeconds.load(); }
    // The beats the timeline draws and quantizes to: in the app, the song's
    // (its tempo, found or typed, and bar 1); in a DAW, the project's tempo,
    // time signature and bars as its play head last gave them (none when it
    // gives no tempo).
    BeatGrid getBeatGrid() const;
    // Drop markers and Blend lane, copied from the script for the audio thread.
    struct Arrangement
    {
        std::vector<DropMarker> drops;
        std::vector<BlendKey> blendLane;
        bool followBlendLane = false;
    };
    std::shared_ptr<const Arrangement> getArrangement() const
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        return arrangement;
    }
    // The look being edited, read from the look layer (see below).
    LookParams getRawLook() const;
    // The host-visible parameter values (only differ from the layer after a
    // snapshot was entered, until the user or host changes a parameter).
    LookParams readHostLook() const;

    // Look layer: an internal copy of every visual parameter. It is what
    // renders and what Design shows. Host parameter changes (slider drags,
    // automation, presets) are copied into it; entering snapshots (clicks,
    // Blend moving between snapshots, removal) reloads it silently, so Blend
    // never writes parameter values, gestures or undo steps to the DAW.
    void loadLayer(const LookParams& look);
    float getLayerValue(const juce::String& parameterID) const; // NaN if not a look parameter.
    // An edit from the editor, straight into the entered snapshot. Editor
    // controls also set the host parameter, but when the host already holds
    // that value (left there by another snapshot) no change reaches
    // parameterChanged, so the edit would otherwise be lost.
    void setLayerValue(const juce::String& parameterID, float value);
    int getLayerVersion() const { return layerVersion.load(); }
    // The bank and custom font are immutable snapshots, swapped under a
    // per-instance spin lock (std::atomic_load on shared_ptr hides a global
    // mutex pool shared by every plugin instance).
    std::shared_ptr<const PresetBlendBank> getBlendBank() const
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        return blendBank;
    }
    // The project's colour LUT (.cube), or nullptr. Loading returns an error
    // message, or an empty string on success; an empty path clears it.
    std::shared_ptr<const ColourLut> getLut() const
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        return lut;
    }
    juce::String setLutPath(const juce::String& path);
    // A project setting outside the parameters changed (the LUT, the frame,
    // safe areas, Auto quality): the host, and the app, mark the project as
    // changed, so it is saved (and asked about on Quit). Not an undo step.
    void projectSettingChanged() { updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); }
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
    LookParams getPreviewLook() const;
    // Store the live parameters in the entered slot, then load another slot's
    // look into the parameters so Design edits that slot.
    void enterBlendSlot(int index);
    // Undoable. Removing the entered snapshot enters the new home snapshot.
    void removeSnapshot(int index);
    void removeSnapshots(std::vector<int> indices); // One undo step; the last snapshot stays.
    // Replaces every snapshot (undoable), loads the entered one into the look
    // layer and moves Blend. Used by project imports and the Newcomer Demo.
    void applySnapshotBank(PresetBlendBank bank, float blend);
    const LookParams& getDefaultLook() const { return defaultLook; }
    bool isPristineForDemo() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    // Non-numeric content is represented to the host by an append-only edit
    // revision. Its snapshots travel with the project, including redo branches.
    static constexpr int maximumContentRevision = 1000000;
    static constexpr size_t maximumKeptRevisions = 400;
    void applyPendingContentEdit();
    void setCustomFontPath(const juce::String& path);
    // The app's undo is replaying look values (it wraps them in gestures, as
    // a host's undo does not): they are an undo's, not an edit from here.
    void setReplayingUndo(bool replaying) { replayingUndo.store(replaying); }

private:
    // First, so it goes last: after the exporter's thread has stopped, the
    // last instance stops the render workers (see RowThreadPool::User).
    RenderKit::RowThreadPool::User renderWorkers;
    LyricManager lyricManager;
    AudioAnalyzer analyzer;
    AudioVisualFeed visualFeed;
    std::atomic<bool> visualsShown { true }; // Any snapshot shows a visualizer (message thread writes).
    VideoExporter exporter;
    AppHost* appHost = nullptr;
    juce::AudioProcessorValueTreeState parameters;
    std::shared_ptr<const PresetBlendBank> blendBank;
    std::atomic<bool> initialContent { true };
    std::shared_ptr<const CustomFontState> customFont;
    std::shared_ptr<const ColourLut> lut;
    juce::String loadedLutPath;
    void refreshLut();
    std::shared_ptr<const Arrangement> arrangement = std::make_shared<Arrangement>();
    int arrangementVersion = -1;
    void refreshArrangement();
    std::atomic<double> transportSeconds { 0.0 };
    // The DAW's grid (processBlock writes it, the editor reads it).
    std::atomic<double> hostBpm { 0.0 }, hostBeatOffset { 0.0 }, hostBeatUnit { 1.0 };
    std::atomic<int> hostBeatsPerBar { 4 };
    juce::String loadedCustomFontPath;
    mutable juce::SpinLock snapshotLock;
    // Loads the custom font whenever the project's font path changes.
    void refreshCustomFont(bool userSelected = false);
    // Parameter value pointers resolved once, instead of a string lookup per
    // field on every getRawLook call.
    std::vector<std::pair<const struct LookControl*, std::atomic<float>*>> rawControls;
    std::atomic<float>* rawFontChoice = nullptr;
    std::atomic<float>* rawBlend = nullptr;
    // Look layer storage: one value per look control, and the font.
    struct LayerValue
    {
        const struct LookControl* control;
        std::unique_ptr<std::atomic<float>> value;
    };
    std::vector<LayerValue> layerControls;
    std::atomic<float> layerFontChoice { 0.0f };
    std::map<juce::String, std::atomic<float>*> layerById; // Built once; read-only after.
    std::atomic<int> layerVersion { 0 };
    LookParams defaultLook;
    float blendAtEnter = 0.0f;
    void restoreBlendBank(const juce::ValueTree& state);
    juce::CriticalSection contentLock;
    // State given off the message thread, until the message thread restores it.
    juce::MemoryBlock deferredState;
    std::shared_ptr<int> aliveToken = std::make_shared<int>(0);
    // Undo snapshots hold references to immutable trees: the lyric state and
    // the published snapshot bank are replaced on edit, never mutated in place,
    // so unchanged parts are shared between revisions rather than copied.
    struct ContentSnapshot
    {
        juce::ValueTree lyrics, blend;
        juce::var customFontPath;
        // An optional set of replacements against a complete lyric tree.
        // Never a chain. Undo materialises only the requested revision.
        juce::ValueTree changedRows;
        void compactAgainst(const juce::ValueTree& checkpoint);
        bool validRows() const;
        juce::ValueTree restoredLyrics() const;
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
    ContentSnapshot captureContent(bool withLayer = true) const;
    // The published bank's state with the look layer in the entered snapshot.
    juce::ValueTree blendBankWithLayer() const;
    // Its last result, and the published bank and layer look it was made from.
    mutable juce::ValueTree flushedState, flushedFrom;
    mutable LookParams flushedLook;
    void keepLeftRevision();
    void restoreContentHistory(const juce::XmlElement* history);
    void parameterChanged(const juce::String&, float) override;

    // Where a look control's host value came from, so that an undo or redo
    // of it goes back to the snapshot it was made in. The host parameters
    // hold the look of whichever snapshot was last edited; entering another
    // snapshot leaves them, so an undo after that replayed the old value into
    // the snapshot entered now (and the snapshot edited kept its edit). Each
    // point: the host value, the snapshot it belonged to, and that
    // snapshot's own value then (what an undo to this host value restores).
    // Message thread only; forgotten when snapshots are added or removed.
    struct LookPoint { float host; int slot; float look; };
    std::map<juce::String, std::vector<LookPoint>> lookHistory;
    std::map<int, juce::String> lookParameterIds; // Parameter index -> id.
    std::map<juce::String, int> openGestures;      // Our own gestures in progress.
    std::atomic<bool> replayingUndo { false };
    void remember(const juce::String& id, LookPoint point);
    void routeLookChange(const juce::String& id, float value, std::atomic<float>& layer);
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void timerCallback() override
    {
        applyPendingContentEdit();
        refreshArrangement();
        followBlendHome();
        visualsShown.store(PresetBlend::showsVisualizers(getCurrentLook()), std::memory_order_relaxed);
    }


    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
