#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "VideoExporter.h"
#include "AppMode.h"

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

    // The transport.
    virtual bool isPlaying() const = 0;
    virtual void setPlaying(bool playing) = 0;
    virtual double getPlayPosition() const = 0;
    virtual void setPlayPosition(double seconds) = 0;
    // Tempo for beat effects; 0 = none (beat effects assume 120 BPM).
    virtual double getTempo() const = 0;
    virtual void setTempo(double bpm) = 0;
    // How loud the song plays through the speakers, 0 to 1 (a slider's
    // position; 1 = as the file is). Only what is heard: the plug-in, its
    // lyrics and visualizers, and exports always take the song as it is.
    virtual float getMonitorVolume() const { return 1.0f; }
    virtual void setMonitorVolume(float) {}

    // Renders the whole song through the plug-in into a video.
    virtual bool startExport(const VideoExporter::ExportSettings& settings, const LookParams& look, juce::String& error) = 0;
    virtual bool isRenderingExport() const = 0;
};
