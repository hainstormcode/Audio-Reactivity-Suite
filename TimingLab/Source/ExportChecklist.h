#pragma once

#include "TimingProject.h"
#include <map>

// Project data belongs to the message thread. The worker sees only
// immutable filenames and multiplicities, never the editor or its trees.
class ExportChecklist
{
public:
    struct Counts
    {
        int videoClips = 0, videoTimed = 0, lines = 0, linesTimed = 0, emptySubjects = 0, cutouts = 0;
    };

    struct Sources
    {
        int visualizers = 0;
        bool clipAudio = false;
        bool songEnabled = false;

        juce::String soundDescription(const juce::String& songName) const
        {
            if (songEnabled && songName.isNotEmpty())
                return (clipAudio ? "Song and clip audio • " : "Song • ") + songName;
            return clipAudio ? "Clip audio" : "Silent video";
        }
    };

    const Sources& sources(const std::shared_ptr<const TimingSnapshot>& snapshot)
    {
        if (lastSnapshot.lock() == snapshot) return active;
        lastSnapshot = snapshot;
        active = {};
        const bool audioSolo = snapshot->audioSolo(), visualSolo = snapshot->visualSolo();
        active.songEnabled = snapshot->effectiveSongGain(audioSolo) > 0.0f;
        // The snapshot contains only timed clips. Unavailable sources are
        // reported by the file check and must be ready before export.
        for (const auto& layer : snapshot->layers)
        {
            if (layer.kind == LayerKind::visualizer && layer.enabledInMix(visualSolo))
                active.visualizers += (int)layer.clips.size();
            if (layer.kind == LayerKind::audio && layer.enabledInMix(audioSolo) && !active.clipAudio)
                for (const auto& clip : layer.clips)
                    if (clip.end > clip.start && clip.gain * layer.opacity > 0.0f)
                    {
                        active.clipAudio = true;
                        break;
                    }
        }
        return active;
    }

    ~ExportChecklist() { invalidate(); }

    void invalidate()
    {
        if (scan) scan->cancelled.store(true);
        scan.reset();
    }

    const Counts& refresh(const TimingProject& project, double nowMs)
    {
        if (!scan || version != project.getVersion())
        {
            invalidate();
            version = project.getVersion();
            counts = {};
            scan = std::make_shared<Scan>();
            std::map<juce::String, juce::File> files;
            for (const auto& item : project.getMedia())
                files.emplace(item[TimingIds::id].toString(), TimingProject::mediaFile(item));
            for (const auto& layer : project.getLayers())
            {
                const auto kind = TimingProject::kindOf(layer);
                for (const auto& clip : layer)
                {
                    const double start = clip[TimingIds::start];
                    const bool timed = std::isfinite(start) && start >= 0.0;
                    if (kind == LayerKind::video || kind == LayerKind::audio)
                    {
                        const auto file = files.find(clip[TimingIds::media].toString());
                        if (file == files.end() || file->second == juce::File()) ++scan->offline;
                        else ++scan->uses[file->second];
                    }
                    if (kind == LayerKind::video)
                    {
                        ++counts.videoClips;
                        if (timed) ++counts.videoTimed;
                        if (timed && TimingProject::isCutout(clip))
                        {
                            const auto brush = TimingProject::clipBrush(clip);
                            if (!brush.empty()) ++counts.cutouts;
                            else if (TimingProject::clipMask(clip).empty()) ++counts.emptySubjects;
                        }
                    }
                    else if (kind == LayerKind::text)
                    {
                        ++counts.lines;
                        if (timed) ++counts.linesTimed;
                    }
                }
            }
            nextCheck = nowMs;
            if (scan->uses.empty()) scan->missing.store(scan->offline);
        }
        // Files may disappear outside the editor. Check periodically while
        // open and keep the last complete result visible between passes.
        if (nowMs >= nextCheck && !scan->uses.empty() && !scan->running.load())
        {
            if (!worker) worker = std::make_unique<juce::ThreadPool>(1);
            nextCheck = nowMs + 2000.0;
            scan->running.store(true);
            worker->addJob([job = scan]
            {
                int missing = job->offline;
                for (const auto& [file, count] : job->uses)
                {
                    if (job->cancelled.load()) return;
                    if (!file.existsAsFile()) missing += count;
                }
                job->missing.store(missing);
                job->running.store(false);
            });
        }
        return counts;
    }

    int missingClips() const { return scan ? scan->missing.load() : -1; }
    bool checking() const { return scan && scan->running.load(); }
    size_t uniqueFiles() const { return scan ? scan->uses.size() : 0; }

private:
    struct Scan
    {
        std::map<juce::File, int> uses;
        int offline = 0;
        std::atomic<int> missing { -1 };
        std::atomic<bool> running { false }, cancelled { false };
    };
    std::shared_ptr<Scan> scan;
    std::unique_ptr<juce::ThreadPool> worker;
    double nextCheck = 0.0;
    int version = -1;
    Counts counts;
    Sources active;
    std::weak_ptr<const TimingSnapshot> lastSnapshot;
};
