#pragma once

#include "VideoExporter.h"
#include "AudioVisual.h"
#include "TimingRender.h"
#include "TimingSnapshot.h"

// What Timing Lab exports: a project's snapshot as it was when the export
// started (later edits do not reach it), drawn by a renderer of the export's
// own, with its own video readers. `cancelled` (or null) is set when the
// export is cancelled (LyricVSTAudioProcessor::requestExportCancel), so a
// frame waiting for a cut-out's tracking stops waiting.
class TimelineFrameSource final : public VideoExporter::FrameSource
{
public:
    explicit TimelineFrameSource(std::shared_ptr<const TimingSnapshot> project, std::shared_ptr<const std::atomic<bool>> cancel = {})
        : snapshot(std::move(project)), cancelled(std::move(cancel))
    {
        // The audio is analysed for visualizers only when some clip shows one.
        visuals = AudioVisual::active(snapshot->design.effects);
        for (const auto& layer : snapshot->layers)
            for (const auto& clip : layer.clips)
                visuals = visuals || AudioVisual::active(clip.look.effects);
    }

    // Transparent background (Project Design).
    bool transparent() const override { return snapshot->design.effects.bgTransparent >= 0.5f; }
    bool showsVisualizers(const LookParams&) const override { return visuals; }

    juce::Image render(const VideoExporter::Frame& frame) override
    {
        TimingRender::FrameRequest request;
        request.time = frame.time;
        request.width = frame.width;
        request.height = frame.height;
        request.quality = 1.0f;
        request.bass = frame.bass;
        request.mid = frame.mid;
        request.treble = frame.treble;
        request.threads = frame.threads;
        request.opaque = frame.opaque;
        request.waitForTracking = true;
        request.cancelled = cancelled.get();
        request.untrackedFrames = &untracked;
        request.frameRate = frame.frameRate;
        request.audio = frame.audio;
        request.beat = frame.beat;
        request.beatValid = frame.beatValid;
        return renderer.render(*snapshot, request);
    }

    // Cut-outs whose subject was not tracked where the video shows them: the
    // export says so (those frames were drawn without the subject).
    juce::String problem() const override
    {
        const int frames = untracked.load();
        if (frames == 0) return {};
        return juce::String(frames) + (frames == 1 ? " cut-out frame was" : " cut-out frames were")
             + " not tracked and show no subject: finish tracking in Masking, then export again";
    }

private:
    std::atomic<int> untracked { 0 };
    std::shared_ptr<const TimingSnapshot> snapshot;
    std::shared_ptr<const std::atomic<bool>> cancelled;
    TimingRender::Renderer renderer;
    bool visuals = false;
};
