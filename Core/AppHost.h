#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "VideoExporter.h"
#include "AppMode.h"

struct AudioVisualFrame;

struct TimingSnapshot;

// What the editor asks of the app: the audio track, the transport and the
// export. The processor holds a pointer to it only when running as the app.
class AppHost
{
public:
    virtual ~AppHost() = default;

    // The audio track (one song per project).
    virtual bool hasAudio() const = 0;
    virtual juce::File getAudioFile() const = 0;
    virtual double getAudioLength() const = 0;       // Seconds; 0 without audio.
    virtual juce::AudioThumbnail& getThumbnail() = 0; // The waveform.
    virtual int getAudioVersion() const = 0;          // Changes when the audio or its waveform does.
    virtual bool canLoadAudioFile(const juce::String& path) const = 0;
    virtual bool loadAudioFile(const juce::File& file) = 0; // Explains a failure to the user.
    virtual void chooseAudioFile() = 0;                     // Opens a file chooser.
    virtual void removeAudio() = 0;
    // A project file dropped on the window opens it.
    virtual bool isProjectFile(const juce::String& path) const = 0;
    virtual void openProject(const juce::File& file) = 0;
    // The app's recently opened or saved projects, newest first (Project > Load recent saves
    // opens them; Import snapshots from a recent save takes their snapshots).
    virtual juce::Array<juce::File> getRecentProjects() const { return {}; }

    // The timeline's length (Timing Lab): the song's, or to the end of the
    // last clip when that is later. Playback and the export go this far,
    // silent past the song's end (and throughout, without a song). The
    // window keeps it up to date.
    virtual double getTimelineLength() const { return getAudioLength(); }
    virtual void setTimelineLength(double) {}
    // There is something to play: a song, or clips on the timeline.
    bool canPlay() const { return hasAudio() || getTimelineLength() > 0.0; }

    // The transport.
    virtual bool isPlaying() const = 0;
    virtual void setPlaying(bool playing) = 0;
    virtual double getPlayPosition() const = 0;
    virtual void setPlayPosition(double seconds) = 0;
    // Tempo for beat effects; 0 = none (beat effects assume 120 BPM).
    virtual double getTempo() const = 0;
    virtual void setTempo(double bpm) = 0;
    // Where the beats line up with the song (Timing Lab): bar 1's downbeat,
    // in seconds; beats fall at it + k * 60 / tempo.
    virtual double getBeatOffset() const { return 0.0; }
    virtual void setBeatOffset(double) {}
    // Finding the song's tempo and its bar 1 from the song itself (it runs
    // on its own after a song is imported). Detecting: in the background.
    // Each finished run counts once, found or not.
    virtual void detectTempo() {}
    virtual bool isDetectingTempo() const { return false; }
    virtual int getTempoDetections() const { return 0; }
    virtual bool lastTempoDetectionFound() const { return false; }
    // How loud the song plays through the speakers, 0 to 1 (a slider's
    // position; 1 = as the file is). Only what is heard: the plug-in, its
    // lyrics and visualizers, and exports always take the song as it is.
    virtual float getMonitorVolume() const { return 1.0f; }
    virtual void setMonitorVolume(float) {}

    // The audio tracks' clips (Timing Lab): the snapshot's audio layers play
    // with the song and go into the export. Their files' sound is extracted
    // in the background; a waveform shows once it is (null before), and
    // why one cannot be ("" when it is fine).
    virtual void setTimelineSound(const TimingSnapshot&) {}
    virtual juce::AudioThumbnail* getClipWaveform(const juce::File&) { return nullptr; }
    virtual juce::String getClipSoundProblem(const juce::File&) const { return {}; }
    // The audio visualizers' view of the timeline at a moment (Timing Lab):
    // as if its sound had played from the start to there (null while it is
    // first worked out). The version changes when it is worked out again.
    virtual std::shared_ptr<const AudioVisualFrame> visualFrameAt(double) { return nullptr; }
    virtual int getVisualsVersion() const { return 0; }

    // Renders the whole timeline through the plug-in into a video.
    virtual bool startExport(const VideoExporter::ExportSettings& settings, const LookParams& look, juce::String& error) = 0;
    virtual bool isRenderingExport() const = 0;
};
