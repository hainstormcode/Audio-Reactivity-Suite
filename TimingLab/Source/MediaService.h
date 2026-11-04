#pragma once

#include <juce_events/juce_events.h>
#include "VideoReader.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <set>

// What the window shows of video files: their facts (length, size, frame
// rate) and small pictures of them (the media pool, the media script's
// slots, the timeline's clips). Both are made on a thread of the service's
// own and kept; asking for one that is not ready asks for it, and listeners
// (ChangeListener) hear when it is. The message thread asks; nothing waits.
class MediaService : public juce::ChangeBroadcaster,
                     private juce::Thread,
                     private juce::AsyncUpdater
{
public:
    MediaService();
    ~MediaService() override;

    struct Facts
    {
        bool known = false;    // False: being read.
        bool readable = false; // Known, and a video this system can read.
        VideoInfo info;
        juce::String error;    // Why it cannot be read.
    };
    Facts factsOf(const juce::File& file);
    // A picture of the file at `seconds`, at least `height` pixels high (up
    // to 240; its shape kept: drawn to size by the caller), invalid while it
    // is being made.
    juce::Image thumbnail(const juce::File& file, double seconds, int height);
    static constexpr int smallHeight = 120, largeHeight = 240;
    // The file changed or went: read it again when next asked.
    void forget(const juce::File& file);

    // Waits until nothing is left to make (checks).
    void waitUntilIdle();

private:
    struct Key
    {
        juce::String path;
        int milliseconds = -1; // -1: the facts.
        int height = 0;
        bool operator<(const Key& other) const
        {
            if (path != other.path) return path < other.path;
            if (milliseconds != other.milliseconds) return milliseconds < other.milliseconds;
            return height < other.height;
        }
        bool operator==(const Key& other) const { return path == other.path && milliseconds == other.milliseconds && height == other.height; }
    };

    std::mutex lock;
    std::condition_variable wake, idle;
    std::deque<Key> requests;          // Newest first: what is on screen now.
    std::map<Key, juce::Image> pictures;
    std::list<Key> pictureOrder;       // Oldest first, to forget the oldest.
    std::map<juce::String, Facts> facts;
    std::set<juce::String> forgotten;  // Files whose readers the thread drops.
    bool working = false;
    static constexpr size_t maximumPictures = 600;

    // The thread's own readers, a few files at a time (only the thread
    // touches them). `fresh`: open the file again, and read its facts.
    std::list<std::pair<juce::String, std::unique_ptr<VideoReader>>> readers;
    VideoReader* readerFor(const juce::String& path, bool fresh);

    void request(const Key& key);
    void run() override;
    void handleAsyncUpdate() override { sendChangeMessage(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MediaService)
};
