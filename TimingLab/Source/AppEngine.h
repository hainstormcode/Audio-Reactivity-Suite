#pragma once

#include "AppHost.h"
#include "OfflineSong.h"
#include "SongTransport.h"
#include "ClipAudio.h"
#include "TimelineVisuals.h"
#include <atomic>
#include <thread>
#include "TempoFinder.h"

class LyricVSTAudioProcessor;

// The app's audio engine, standing in for a DAW. It plays the project's
// audio file through the plug-in (its transport position is the plug-in's
// play head, so the preview, timeline and timing taps follow it), and
// renders exports by feeding the whole file through the plug-in offline on a
// worker thread: the exporter sees exactly what a DAW's offline bounce gives.
// Timing Lab's timeline can be longer than the song, or have none: past the
// song's end (or without one) the engine plays a silent clock to the
// timeline's end, and the export renders that far, the rest silent.
class AppEngine final : public AppHost,
                        public juce::AudioIODeviceCallback,
                        private juce::ChangeListener
{
public:
    explicit AppEngine(LyricVSTAudioProcessor& processor);
    ~AppEngine() override;

    // AppHost
    bool hasAudio() const override { return audioLength.load() > 0.0; }
    bool hasOfflineSong() const { return !offlineSong.empty(); }
    juce::File getAudioFile() const override { return audioFile; }
    double getAudioLength() const override { return audioLength.load(); }
    juce::AudioThumbnail& getThumbnail() override { return thumbnail; }
    int getAudioVersion() const override { return audioVersion.load(); }
    bool canLoadAudioFile(const juce::String& path) const override;
    bool loadAudioFile(const juce::File& file) override { return loadAudioFile(file, true); }
    // `findTempo`: detect the song's tempo afterwards (not for a saved
    // project's song, whose tempo it keeps).
    bool loadAudioFile(const juce::File& file, bool findTempo);
    void chooseAudioFile() override;
    void removeAudio() override;
    bool isProjectFile(const juce::String& path) const override;
    void openProject(const juce::File& file) override { if (onOpenProject) onOpenProject(file); }
    juce::Array<juce::File> getRecentProjects() const override { return recentProjects ? recentProjects() : juce::Array<juce::File> {}; }
    double getTimelineLength() const override { return juce::jmax(songLength(), timelineLength.load()); }
    void setTimelineLength(double seconds) override;
    bool isPlaying() const override;
    void setPlaying(bool playing) override;
    double getPlayPosition() const override;
    void setPlayPosition(double seconds) override;
    double getTempo() const override { return tempo.load(); }
    void setTempo(double bpm) override;
    double getBeatOffset() const override { return beatOffset.load(); }
    void setBeatOffset(double seconds) override;
    void detectTempo() override;
    bool isDetectingTempo() const override { return tempoFinder.isRunning(); }
    int getTempoDetections() const override { return tempoFinder.getFinishedRuns(); }
    bool lastTempoDetectionFound() const override { return tempoFinder.lastFound(); }
    // Waits for a tempo detection to finish and applies it (tests).
    void waitForTempoDetection();
    float getMonitorVolume() const override { return monitorVolume.load(); }
    void setMonitorVolume(float volume) override;
    // The gain a monitor volume plays at: the slider's position squared, so
    // that it moves evenly to the ear (50% is about -12 dB).
    static float monitorGainFor(float volume) { return juce::jlimit(0.0f, 1.0f, volume) * juce::jlimit(0.0f, 1.0f, volume); }
    void setTimelineSound(const TimingSnapshot& snapshot) override;
    juce::AudioThumbnail* getClipWaveform(const juce::File& media) override { return clipSound.thumbnailFor(media); }
    juce::String getClipSoundProblem(const juce::File& media) const override { return clipSound.problemFor(media); }
    std::shared_ptr<const AudioVisualFrame> visualFrameAt(double seconds) override;
    int getVisualsVersion() const override { return visuals != nullptr ? visuals->getVersion() : 0; }
    // The visualizers' analysis of the timeline (the checks wait for it).
    TimelineVisuals* getTimelineVisuals() { return visuals.get(); }
    // The audio tracks' sound (the checks wait for it).
    ClipAudio::Mixer& getClipSound() { return clipSound; }
    bool startExport(const VideoExporter::ExportSettings& settings, const LookParams& look, juce::String& error) override;
    bool isRenderingExport() const override { return exporting.load(); }

    // Stops a running export and waits for its worker (quitting, closing).
    void cancelExport();
    // Waits for the export worker to finish (tests).
    void waitForExport();

    // The project's audio file and tempo, saved with the project. Paths are
    // kept absolute and relative to the project, so a moved folder still
    // finds its song.
    juce::ValueTree getSessionState(const juce::File& projectFile) const;
    // Restores the song and tempo; returns the song file when it is missing.
    juce::File setSessionState(const juce::ValueTree& state, const juce::File& projectFile);
    // A Session tree: the song's path (none without a song), with its path
    // relative to `projectFile` when saving into a project, the tempo and the
    // playhead. What a project keeps of the app's session.
    static juce::ValueTree makeSessionState(const juce::File& song, double tempo, double position,
                                            const juce::File& projectFile = {}, double beatOffset = 0.0);
    // A saved session's song: beside the project first (a moved or copied
    // folder), then where it was. When it is missing, where it was (or none).
    static juce::File findSong(const juce::ValueTree& state, const juce::File& projectFile);

    // The app opens a project dropped on the window.
    std::function<void(const juce::File&)> onOpenProject;
    // The app's recent projects (getRecentProjects).
    std::function<juce::Array<juce::File>()> recentProjects;
    // The project changed (the song or the tempo).
    std::function<void()> onSessionChanged;
    // The monitor volume changed (the app remembers it for the user, not the project).
    std::function<void(float)> onMonitorVolumeChanged;
    // Problems to show the user (an unreadable file); an alert when unset.
    std::function<void(const juce::String& title, const juce::String& message)> onError;

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                          int numOutputs, int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // The same without an audio device (tests).
    void prepare(double sampleRate, int blockSize);
    void release();
    void renderBlock(float* const* outputs, int numOutputs, int numSamples);

    juce::AudioFormatManager& getFormats() { return formats; }
    static constexpr int exportBlockSize = 1024;

private:
    // The plug-in's play head: the transport's time (or the export's).
    struct PlayHead final : juce::AudioPlayHead
    {
        explicit PlayHead(AppEngine& e) : engine(e) {}
        juce::Optional<PositionInfo> getPosition() const override;
        AppEngine& engine;
    };

    LyricVSTAudioProcessor& processor;
    PlayHead playHead { *this };
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 4 };
    juce::AudioThumbnail thumbnail;
    juce::TimeSliceThread readAheadThread { "Audio read-ahead" };
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    SongTransport transport;
    // The audio device is calling back: its thread plays the transport. Set
    // by its blocks and cleared when it starts and stops, so a device that
    // started without ever calling back (Core Audio can fail to start one it
    // has opened) is not running. The checks render blocks themselves, on the
    // thread that pauses: no device runs there.
    std::atomic<bool> deviceRunning { false };
    // Stops the transport: with the device running, once it has played the
    // song's last block, faded out (so a pause does not click); without one,
    // at once, where it is (nothing would ever play that block).
    void stopTransport();
    // The block to the speakers, at the monitor volume.
    void toSpeakers(const juce::AudioBuffer<float>& block, float* const* outputs, int numOutputs, int numSamples);
    juce::File audioFile;
    OfflineSong offlineSong;
    // The song decoded to a temporary WAV, for a song JUCE cannot read
    // (SongDecoder: M4A on Windows); empty when the song is read directly.
    juce::File decodedSong;
    bool readsDirectly(const juce::File& file) const;
    juce::String songWildcard() const;
    std::atomic<double> audioLength { 0.0 };
    // The timeline's own length (the clips'), and the silent clock that
    // plays past the song's end: running, the audio thread moves the play
    // head on by each block's length.
    std::atomic<double> timelineLength { 0.0 };
    std::atomic<bool> clockRunning { false };
    double blockRate() const { const auto rate = deviceRate.load(); return rate > 0.0 ? rate : 44100.0; }
    static constexpr double silentExportRate = 48000.0;
    std::atomic<int> audioVersion { 0 };
    // Another song (or none): unlike audioVersion, not a waveform drawn in more detail.
    std::atomic<int> songVersion { 0 };
    std::atomic<double> tempo { 0.0 }, beatOffset { 0.0 };
    // The audio tracks, mixed into the song's blocks (each thread its own scratch).
    ClipAudio::Mixer clipSound;
    juce::AudioBuffer<float> deviceScratch, exportScratch;
    // Tempo detection: a worker reading its own copy of the song, its result
    // applied on the message thread (Core/TempoFinder.h).
    TempoFinder tempoFinder;
    void stopTempoDetection() { tempoFinder.stop(); }
    void applyTempoDetection(const TempoDetection::Result& result);
    std::atomic<float> monitorVolume { 1.0f };
    float lastMonitorGain = 1.0f; // Audio thread: where the last block's gain ended.
    std::unique_ptr<juce::FileChooser> chooser;

    // What the play head reports, written by whichever thread drives the
    // plug-in (the audio device, or the export worker).
    std::atomic<double> playheadSeconds { 0.0 };
    std::atomic<bool> playheadPlaying { false };
    // The transport moved the play head in the last audio block (it was
    // playing): see renderBlock.
    std::atomic<bool> transportMoving { false };

    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    // The song as the timeline has it: its volume, and where it is cut off
    // (< 0: its end); muted while another audio track is soloed.
    std::atomic<float> songGain { 1.0f };
    std::atomic<double> songEnd { -1.0 };
    double songLength() const
    {
        const double end = songEnd.load();
        return end > 0.0 ? juce::jmin(end, audioLength.load()) : audioLength.load();
    }
    // Held sound: stopped or scrubbing, the sound at the playhead (the song
    // and the audio tracks just before it) is what the plug-in analyses, so
    // the audio response and the visualizers show that moment, not silence.
    // Read on a thread of its own, handed to the audio thread; the speakers
    // stay quiet.
    class HeldSound;
    std::unique_ptr<HeldSound> held;
    // The visualizers' view of the timeline (TimelineVisuals): its sound read
    // by a reader of its own on each thread, analysed again when it changes.
    class TimelineSound;
    std::unique_ptr<TimelineVisuals> visuals;
    std::vector<ClipAudio::Mixer::Clip> soundedClips; // The audio tracks, as last set.
    juce::String visualsKey() const;
    juce::File visualsSongFile;    // (Message thread: the song's rate, read once a song.)
    double visualsSongRate = 0.0;
    // The window is heard once, in order, ending at the playhead; then
    // nothing more is fed, so the analysis holds still on that moment (a
    // window heard over and over made it flicker).
    std::shared_ptr<const juce::AudioBuffer<float>> heldWindow; // At the device's rate.
    double heldAt = -1.0;                                       // The playhead it ends at.
    int heldSerial = 0;                                         // Counts the windows.
    juce::SpinLock heldLock;
    juce::AudioBuffer<float> heldBlock; // Audio thread.
    int heldFed = -1; // The window being (or last) heard (audio thread).
    int heldPosition = 0;
    std::atomic<int> soundVersion { 0 };
    juce::CriticalSection songFileLock;
    juce::File songForReading; // The file the song is read from (its decoded copy, if any).
    void setSongForReading(const juce::File& file)
    {
        const juce::ScopedLock lock(songFileLock);
        songForReading = file;
    }
    std::atomic<bool> prepared { false };
    // Publish both fields and switch export ownership under the processor
    // callback lock. Timing Lab also reads the rate alone for held audio.
    std::atomic<double> deviceRate { 0.0 };
    int deviceBlock = 512;

    std::atomic<bool> exporting { false }, stopExport { false };
    std::thread exportThread;
    // What an export's sound is made of, as it was when it started.
    struct ExportSound
    {
        float songGain = 1.0f;
        double songLength = 0.0, timelineLength = 0.0;
        std::shared_ptr<const ClipAudio::Mixer::Plan> clips;
    };
    void runExport(std::unique_ptr<juce::AudioFormatReader> reader, const ExportSound& sound);
    void prepareProcessorLocked(double sampleRate, int blockSize);
    void restoreAfterExport();

    void showError(const juce::String& title, const juce::String& message);
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppEngine)
};
