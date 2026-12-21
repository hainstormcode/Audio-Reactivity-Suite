#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "VideoExporter.h"
#include "LookParams.h"
#include "LyricRenderContext.h"
#include "LyricTextEditor.h"
#include "HoverHelp.h"
#include "FrameFormats.h"

#include <memory>

// Paint the reported value directly. DAWs may starve the message thread during
// an offline bounce, so neither an activity sweep nor timer interpolation is useful.
class ExportProgressBar final : public juce::ProgressBar
{
public:
    explicit ExportProgressBar(double& value) : juce::ProgressBar(value), displayedValue(value)
    {
        setPercentageDisplay(false);
        setTitle("Export stage progress");
        setTooltip(AppMode::pick("Shows export stages. The DAW does not report the total bounce length; rendered time and frames show the work completed.",
                                 "Shows how much of the song has been rendered."));
    }

    void paint(juce::Graphics& g) override
    {
        getLookAndFeel().drawProgressBar(g, *this, getWidth(), getHeight(), displayedValue, {});
    }

    void visibilityChanged() override {} // Intentionally no animation timer.

private:
    double& displayedValue;
};

class ExportPanel : public juce::Component,
                    private juce::Timer
{
public:
    ExportPanel();
    ~ExportPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void setExportData(const LookParams& params, double sampleRate = 44100.0);
    void updateLook(const LookParams& params);
    void setProcessor(LyricVSTAudioProcessor* processor);
    bool isExportActive() const;
    // Brings the page up to date with the export now (its timer does this ten times a second).
    void refresh() { timerCallback(); }

    std::function<void()> onBack;

    // Sizes follow the project's frame format.
    // `chosen`: the user picked this frame just now. A custom size then takes
    // the new shape and the project keeps it (a project being shown keeps its
    // own stored size).
    void setFrameFormat(FrameFormat format, bool chosen = false);
    VideoExporter::ExportSettings getSettings() const { return collectSettings(); }
    // The export's frames a second (the app's arrow keys step one frame).
    double getFrameRate() const;
    // The fastest imported clip's frame rate (0: none yet), which the frame
    // rate's "Match clips" (the default) follows.
    void setClipFrameRate(double fps);
    static constexpr int matchClipsId = 100;

    // What to check before bouncing (lines timed, readable, frame, length,
    // render estimate, Blend source), shown beside the settings.
    struct ChecklistItem
    {
        enum class Level { ok, warning, info };
        juce::String text;
        Level level = Level::info;
        bool operator==(const ChecklistItem&) const = default;
    };
    void setChecklist(std::vector<ChecklistItem> items);

private:
    void timerCallback() override;
    // Progress is only polled while the panel is showing.
    void visibilityChanged() override;
    void armExport();
    void chooseDestination();
    void showCompletedFile();
    void updateStateDisplay(const VideoExporter::ExportProgress& progress);
    void setControlsEnabled(bool enabled);
    void updateSettingsSummary();
    // The project's export frame rate (0: none chosen), kept with its settings.
    double storedFrameRate() const;
    void storeFrameRate(double fps);
    void showStoredFrameRate();
    // Every setting of this page is the project's (PluginProcessor's
    // getExportSetting): a project opens with the size, rate, format,
    // bitrate, colour and effort it was saved with.
    juce::var stored(const juce::String& name, const juce::var& fallback) const;
    void store(const juce::String& name, const juce::var& value);
    void storeSettings();      // What the controls show now.
    void showStoredSettings(); // The project's, in the controls (a project opened since).
    juce::NamedValueSet storedWithoutProject; // (Before a processor is set.)
    bool showingStored = false;
    void updateHint();
    VideoExporter::ExportSettings collectSettings() const;
    juce::String getOutputPath() const;
    juce::String createTimestampedOutputPath(const juce::String& extension) const;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label stateLabel;
    juce::Label stateDetailLabel;
    juce::Label settingsSummary;
    HoverHelp qualityHint;

    juce::ComboBox resolutionBox;
    juce::Label resolutionLabel;
    juce::Label customResLabel;
    LyricTextEditor customWidth;
    LyricTextEditor customHeight;

    juce::ComboBox fpsBox;
    double clipFrameRate = 0.0;
    juce::Label fpsLabel;

    juce::Slider bitrateSlider;
    juce::Label bitrateLabel;

    juce::ComboBox formatBox;
    juce::Label formatLabel;
    // Transparent background in the look (or a snapshot): MOV with alpha
    // only; MP4 is not offered, the bitrate and GPU encoding do not apply.
    bool transparentLook = false;
    void updateTransparency(const LookParams& params);

    juce::Slider cpuSlider;
    juce::Label cpuLabel;
    // The video's colour space (VideoExporter::ColourSpace).
    juce::ComboBox colourBox;
    juce::Label colourLabel;

    // GPU encoding (Windows builds: NVIDIA NVENC, AMD AMF), shown when the
    // build has GPU encoders; available when this machine has one.
    juce::ToggleButton hardwareToggle { "Hardware acceleration" };
    juce::Label hardwareStatus;
    bool hardwareKnown = false;
    bool hardwareWanted = true; // The user's choice, kept while transparency overrides it.
    void updateHardwareStatus();

    juce::Label outputLabel;
    LyricTextEditor outputPath;
    juce::TextButton browseButton{"Choose File"};

    juce::TextButton backButton{"Back to editor"};
    juce::TextButton armButton{"Arm for DAW Export"};
    bool app() const { return processorPtr != nullptr && processorPtr->getAppHost() != nullptr; }
    juce::TextButton showInFinderButton{"Show in Finder"};
    juce::TextButton playButton{"Play video"};
    FrameFormat frameFormat = FrameFormat::landscape;
    std::vector<ChecklistItem> checklist;

    double progressValue = 0.0;
    ExportProgressBar progressBar;

    LyricVSTAudioProcessor* processorPtr = nullptr;
    LookParams crtParams;
    double audioSampleRate = 44100.0;
    VideoExporter::State displayedState = VideoExporter::State::idle;
    juce::String lastShownState; // What updateStateDisplay last drew.
    juce::String completedOutputPath;
    // A destination the file chooser confirmed replacing (until an export starts).
    juce::String confirmedOverwrite;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportPanel)
};
