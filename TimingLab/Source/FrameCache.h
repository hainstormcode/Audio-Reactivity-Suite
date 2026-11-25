#pragma once

#include <juce_graphics/juce_graphics.h>
#include <map>
#include <mutex>

// The preview's cache of decoded video frames (TIMING_LAB.md, "The preview"):
// as DaVinci Resolve keeps frames it has played, a stretch played again is
// shown from memory instead of decoded again. Light: a budget of memory
// (a sixteenth of the computer's, between 256 MB and 1 GB); past it, the
// frames used longest ago go to make room. Frames are kept as the file
// gives them (before a clip's key, grade and effects), so an edit never
// leaves a stale picture: only the file's own frames are kept. The export
// decodes for itself, and keeps nothing here.
class FrameCache
{
public:
    FrameCache();

    // The one the preview uses.
    static FrameCache& shared();

    // The frame of `file` on show at `seconds`, decoded at `box` (the size
    // it was asked for), if kept: its picture and when it starts in the file.
    bool find(const juce::String& file, juce::Point<int> box, double seconds, juce::Image& frame, double& frameTime);
    // A frame decoded: it starts at `frameTime` in the file and shows for
    // `frameLength` seconds (a picture's: all of it).
    void store(const juce::String& file, juce::Point<int> box, double frameTime, double frameLength, const juce::Image& frame);

    // Every frame let go (a project closed, a file changed).
    void clear();
    void setBudget(size_t bytes);
    size_t getBudget() const;
    size_t getBytes() const;
    int getFrames() const;
    // Frames found and frames stored since the last clear (the checks).
    int getHits() const;
    int getStores() const;

private:
    struct Key
    {
        juce::String file;
        int width = 0, height = 0;
        bool operator<(const Key& other) const
        {
            if (file != other.file) return file < other.file;
            if (width != other.width) return width < other.width;
            return height < other.height;
        }
    };
    struct Entry
    {
        juce::Image image;
        double length = 0.0;
        juce::uint64 lastUse = 0;
        size_t bytes = 0;
    };
    mutable std::mutex lock;
    std::map<Key, std::map<double, Entry>> frames; // Each file's frames by when they start.
    size_t bytes = 0, budget = 0;
    int count = 0, hits = 0, stores = 0;
    juce::uint64 clock = 0;

    void makeRoom(size_t wanted); // (Lock held.)
};
