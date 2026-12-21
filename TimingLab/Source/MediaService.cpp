#include "MediaService.h"
#include <algorithm>

MediaService::MediaService() : juce::Thread("Video thumbnails")
{
    // Low, not background: macOS keeps background threads waiting while
    // anything else runs, and the stills then came seconds late.
    startThread(juce::Thread::Priority::low);
}

MediaService::~MediaService()
{
    signalThreadShouldExit();
    {
        const std::lock_guard<std::mutex> guard(lock);
        requests.clear();
    }
    wake.notify_all();
    stopThread(10000);
    cancelPendingUpdate();
}

MediaService::Facts MediaService::factsOf(const juce::File& file)
{
    const auto path = file.getFullPathName();
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (const auto found = facts.find(path); found != facts.end()) return found->second;
    }
    request({ path, -1, 0 });
    return {};
}

juce::Image MediaService::thumbnail(const juce::File& file, double seconds, int height)
{
    // Made at one of two sizes (drawn smaller): a reader decodes a file at
    // one size at a time, and a new size starts it again.
    const int made = height <= smallHeight ? smallHeight : largeHeight;
    // A picture looks the same throughout: one picture of it, at its start.
    if (VideoReader::isPictureFile(file)) seconds = 0.0;
    const Key key { file.getFullPathName(), juce::jmax(0, juce::roundToInt(seconds * 100.0) * 10), made };
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (const auto found = pictures.find(key); found != pictures.end()) return found->second;
        // A file that cannot be read has no pictures.
        if (const auto known = facts.find(key.path); known != facts.end() && known->second.known && !known->second.readable)
            return {};
    }
    request(key);
    return {};
}

void MediaService::forget(const juce::File& file)
{
    const auto path = file.getFullPathName();
    const std::lock_guard<std::mutex> guard(lock);
    facts.erase(path);
    for (auto it = pictures.begin(); it != pictures.end();)
        it = it->first.path == path ? pictures.erase(it) : std::next(it);
    pictureOrder.remove_if([&](const Key& key) { return key.path == path; });
    forgotten.insert(path); // The thread drops its reader of it.
}

void MediaService::waitUntilIdle()
{
    std::unique_lock<std::mutex> guard(lock);
    idle.wait_for(guard, std::chrono::seconds(30), [this] { return requests.empty() && !working; });
}

void MediaService::request(const Key& key)
{
    {
        const std::lock_guard<std::mutex> guard(lock);
        const auto existing = std::find(requests.begin(), requests.end(), key);
        if (existing != requests.end()) requests.erase(existing);
        requests.push_front(key);
        // Pictures scrolled past long ago are not wanted any more.
        while (requests.size() > 400) requests.pop_back();
    }
    wake.notify_one();
}

VideoReader* MediaService::readerFor(const juce::String& path, bool fresh)
{
    {
        const std::lock_guard<std::mutex> guard(lock);
        for (const auto& gone : forgotten)
            readers.remove_if([&](const auto& entry) { return entry.first == gone; });
        forgotten.clear();
    }
    if (fresh) readers.remove_if([&](const auto& entry) { return entry.first == path; });
    for (auto it = readers.begin(); it != readers.end(); ++it)
        if (it->first == path)
        {
            readers.splice(readers.begin(), readers, it); // Most recent first.
            return readers.front().second.get();
        }
    juce::String error;
    auto reader = VideoReader::open(juce::File(path), error);
    {
        const std::lock_guard<std::mutex> guard(lock);
        Facts found;
        found.known = true;
        found.readable = reader != nullptr;
        found.error = error;
        if (reader != nullptr) found.info = reader->getInfo();
        facts[path] = found;
    }
    if (reader == nullptr) return nullptr;
    readers.emplace_front(path, std::move(reader));
    while (readers.size() > 6) readers.pop_back();
    return readers.front().second.get();
}

void MediaService::run()
{
    while (!threadShouldExit())
    {
        Key key;
        {
            std::unique_lock<std::mutex> guard(lock);
            working = false;
            if (requests.empty()) idle.notify_all();
            wake.wait(guard, [this] { return threadShouldExit() || !requests.empty(); });
            if (threadShouldExit()) return;
            key = requests.front();
            requests.pop_front();
            working = true;
            // Already made (asked for twice before it was ready).
            if (key.milliseconds < 0 ? facts.count(key.path) > 0 : pictures.count(key) > 0) continue;
        }
        auto* reader = readerFor(key.path, key.milliseconds < 0);
        if (reader != nullptr && key.milliseconds >= 0)
        {
            const auto& info = reader->getInfo();
            const int height = key.height;
            const int width = juce::jmax(8, juce::roundToInt(height * (info.height > 0 ? (double)info.width / info.height : 16.0 / 9.0)));
            reader->setMaximumSize(width, height);
            juce::Image picture;
            if (reader->readFrame(key.milliseconds / 1000.0, picture) && picture.isValid())
            {
                const std::lock_guard<std::mutex> guard(lock);
                pictures[key] = picture;
                pictureOrder.push_back(key);
                while (pictureOrder.size() > maximumPictures)
                {
                    pictures.erase(pictureOrder.front());
                    pictureOrder.pop_front();
                }
            }
        }
        triggerAsyncUpdate();
    }
}
