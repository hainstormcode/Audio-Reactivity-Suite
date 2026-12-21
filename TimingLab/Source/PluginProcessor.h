#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AppHost.h"
#include "AudioAnalyzer.h"
#include "AudioVisual.h"
#include "LyricManager.h"
#include "RenderKit.h"
#include "TimingProject.h"
#include "VideoExporter.h"
#include <atomic>
#include <map>

// Timing Lab's processor (TIMING_LAB.md): the project, the song's analysis
// (for the looks' audio response and visualizers) and the export. It is built
// as a plug-in of type Standalone only: the app's engine (AppEngine) plays
// the song through it as a DAW would, and renders exports the same way.
//
// Its parameters are not for a host. They are the controls Clip Effects and
// Project Design show: the look being edited. The clip controls hold the
// look of the clips being edited (the first of them; an edit goes to all of
// them), the project controls hold Project Design; each edit is made in the
// project (one undo step a gesture), and the project's changes (undo, a look
// applied) come back into them.
//
// The lyric script on show is a LyricManager kept in step with one lyric
// layer of the project (the script editor is Lyric Video Maker's), each line
// knowing its chunk by id.
class LyricVSTAudioProcessor : public juce::AudioProcessor,
                               private juce::AudioProcessorValueTreeState::Listener,
                               private juce::AudioProcessorListener,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    LyricVSTAudioProcessor();
    ~LyricVSTAudioProcessor() override;
    // The app's processor: a plug-in of type Standalone (wrapperType).
    static std::unique_ptr<LyricVSTAudioProcessor> createForApp();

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

    // The project, as the project file keeps it (a Lyric Video Maker project
    // is converted: its script a lyric layer, its look each line's).
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    // The state as a project file keeps it: its media also found from the
    // file's folder (TimingProject::toXml).
    void getStateForProjectFile(juce::MemoryBlock& destData, const juce::File& projectFile);
    // Why the last state given could not be restored ("" when it was): a
    // project file then does not open, rather than opening as an empty
    // project that saving would put in its place.
    const juce::String& getStateProblem() const { return stateProblem; }

    TimingProject& getProject() { return project; }
    const TimingProject& getProject() const { return project; }
    // The export page's settings, kept with the project's settings (the
    // frame rate under the name it has always had; 0: Match clips). Saved
    // with it, but not undo steps (dragging the bitrate is not an edit to
    // undo), and the timeline's snapshot stands (nothing drawn changes).
    static juce::String exportSettingName(const juce::String& name)
    {
        return name == "fps" ? juce::String("exportFrameRate") : "export_" + name;
    }
    juce::var getExportSetting(const juce::String& name, const juce::var& fallback) const
    {
        return project.getSetting(exportSettingName(name), fallback);
    }
    void setExportSetting(const juce::String& name, const juce::var& value)
    {
        if (project.getSetting(exportSettingName(name), juce::var()) != value) project.setUnseenSetting(exportSettingName(name), value);
    }

    // --- The lyric script on show -------------------------------------------------------
    LyricManager& getLyricManager() { return lyrics; }
    // Shows a lyric layer's script (and times it); an unknown id shows the first.
    void showLyricLayer(const juce::String& layerId);
    juce::String getLyricLayer() const { return lyricLayer; }

    // --- What Clip Effects edits ----------------------------------------------------------
    // The clips the clip controls edit (the first shows its values); none:
    // the controls show the default look and edit nothing.
    void setEditingClips(const juce::StringArray& clipIds);
    const juce::StringArray& getEditingClips() const { return editingClips; }
    juce::AudioProcessorValueTreeState& getAPVTS() { return parameters; }
    const juce::AudioProcessorValueTreeState& getAPVTS() const { return parameters; }
    // A look applied to the clips being edited (their clip settings only).
    void applyLookToEditingClips(const LookParams& look, const juce::String& name);
    // The playhead (the window's): a keyframed control is edited, and shown,
    // at it (the edit a key there).
    void setEditPlayhead(double seconds);
    double getEditPlayhead() const { return editPlayhead; }
    // Whether the Clip window shows (else Project Design): the colour grade's
    // controls edit the selected video clips' own grade then, else the
    // project's (one set of controls for both).
    void setClipGradeShown(bool shown);
    // Keyframes on a clip control or placement setting (Clip Effects' diamonds):
    // 0 none, 1 keyframed, 2 a key at the playhead (of the first clip edited).
    // (A key is "at the playhead" when its value first shows whole on the
    // frame the playhead is on: frameOf, at the video's frame rate.)
    int keyframeState(const juce::String& param) const;
    // Every key of a setting on the clips edited removed (the diamond's
    // right-click): each keeps the value it has at the playhead.
    void clearKeyframes(const juce::String& param);
    // The video's frame rate (the export page's), for which frame a key is on.
    void setFrameRate(double framesPerSecond);
    // A diamond clicked: keyframes started (a key at the playhead with the
    // value now), a key added at the playhead, or the key there removed
    // (the last one gone: no longer keyframed). For the clips being edited.
    void toggleKeyframe(const juce::String& param);
    // A placement setting edited (keyed: a key at the playhead).
    void setPlacement(const juce::String& clipId, const juce::String& param, float value);

    // --- The song, as the plug-in hears it ------------------------------------------------
    AudioAnalyzer& getAnalyzer() { return analyzer; }
    std::shared_ptr<const AudioVisualFrame> getAudioVisualFrame() const { return visualFeed.snapshot(); }
    double getAudioSampleRate() const { return getSampleRate(); }
    // The transport time the preview shows (from the play head, or the editor while stopped).
    void setPreviewTime(double seconds) { transportSeconds.store(seconds); }
    double getTransportSeconds() const { return transportSeconds.load(); }

    // --- Project Design's typeface and LUT, loaded from their files ------------------------
    void setCustomFontPath(const juce::String& path);
    std::shared_ptr<const CustomFontState> getCustomFont() const;
    // An error message, or empty on success; an empty path clears it.
    juce::String setLutPath(const juce::String& path);
    std::shared_ptr<const ColourLut> getLut() const;

    // --- Rendering --------------------------------------------------------------------------
    // What the preview and the export render (message thread: made from the
    // project when it changed).
    std::shared_ptr<const TimingSnapshot> getSnapshot();

    // --- Export ------------------------------------------------------------------------------
    // Arms the export of the project as it is now (`look` is not used: the
    // project's clips carry their looks).
    bool armDawExport(const VideoExporter::ExportSettings& settings, const LookParams& look = {});
    bool isExporting() const { return exporter.isActive(); }
    void requestExportCancel()
    {
        // (First, so a frame waiting for a cut-out's tracking lets the exporter stop.)
        if (exportCancelled != nullptr) exportCancelled->store(true);
        exporter.requestCancel();
    }
    VideoExporter::ExportProgress getExportProgress() const { return exporter.getProgress(); }
    VideoExporter& getExporter() { return exporter; }

    // Running as the app: its song, transport and export (always, in Timing Lab).
    void setAppHost(AppHost* host) { appHost = host; }
    AppHost* getAppHost() const { return appHost; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    // The control a parameter is (nullptr for the typeface and preview quality).
    static const LookControl* controlFor(const juce::String& parameterId);

private:
    // First, so it goes last: after the exporter's thread has stopped, the
    // last instance stops the render workers (see RowThreadPool::User).
    RenderKit::RowThreadPool::User renderWorkers;
    TimingProject project;
    LyricManager lyrics;
    juce::String stateProblem;
    juce::String lyricLayer;
    AudioAnalyzer analyzer;
    AudioVisualFeed visualFeed;
    std::atomic<bool> visualsShown { false };
    VideoExporter exporter;
    // The running export's cancel, shared with its frame source (a new one an export).
    std::shared_ptr<std::atomic<bool>> exportCancelled;
    AppHost* appHost = nullptr;
    juce::AudioProcessorValueTreeState parameters;
    juce::StringArray editingClips;
    double editPlayhead = 0.0;
    // Where a key at the playhead goes on a clip: the playhead's moment in it
    // (seconds from its start), within the clip as `shown` shows it (with the
    // playhead past its end, its last moment: a key further on could not be
    // seen or reached on the timeline).
    double keyTimeIn(const juce::ValueTree& clip, const TimingSnapshot* shown) const;
    std::shared_ptr<const TimingSnapshot> shownSnapshot() const;
    bool loadingParameters = false;
    bool clipGradeShown = false;
    double frameRate = 30.0;
    // The frame a moment of the timeline first shows whole on (the first at or after it).
    juce::int64 frameOf(double seconds) const;
    // A setting's key (seconds from the clip's start) on the playhead's frame, or -1.
    double keyInPlayheadFrame(const juce::ValueTree& clip, const juce::String& param) const;
    // Where a key set now goes: onto the key in this frame, else at the playhead.
    double keyTimeFor(const juce::ValueTree& clip, const juce::String& param, const TimingSnapshot* shown) const;
    // The grade's controls edit clips now: the Clip window shows and a video clip is edited.
    bool gradesClips() const;
    bool syncingLyrics = false;
    int lastProjectVersion = -1;
    std::atomic<double> transportSeconds { 0.0 };

    mutable juce::SpinLock assetLock;
    std::shared_ptr<const CustomFontState> customFont;
    std::shared_ptr<const ColourLut> lut;
    juce::String loadedFontPath, loadedLutPath;
    void refreshAssets(const juce::String& selectedFile = {});

    // The project and the controls, the project and the lyric script.
    void loadEditingLook();
    void pushLyricsToProject();
    void pullLyricsFromProject();
    void projectChanged();
    void convertLyricVideoMakerState(const juce::XmlElement& wrapper);

    void parameterChanged(const juce::String& parameterId, float value) override;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override;
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { projectChanged(); }
    void timerCallback() override { projectChanged(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricVSTAudioProcessor)
};
