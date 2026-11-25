#include "FrameCache.h"
#include <algorithm>
#include <cmath>
#include <vector>

FrameCache::FrameCache()
{
    const size_t megabytes = (size_t)juce::jmax(1, juce::SystemStats::getMemorySizeInMegabytes());
    budget = juce::jlimit<size_t>(256, 1024, megabytes / 16) * 1024 * 1024;
}

FrameCache& FrameCache::shared()
{
    static FrameCache cache;
    return cache;
}

bool FrameCache::find(const juce::String& file, juce::Point<int> box, double seconds, juce::Image& frame, double& frameTime)
{
    const std::lock_guard<std::mutex> held(lock);
    const auto found = frames.find({ file, box.x, box.y });
    if (found == frames.end()) return false;
    auto& byTime = found->second;
    // The last frame starting at or before then, if it still shows then.
    auto it = byTime.upper_bound(seconds + 1.0e-6);
    if (it == byTime.begin()) return false;
    --it;
    if (seconds >= it->first + it->second.length - 1.0e-6) return false;
    it->second.lastUse = ++clock;
    frame = it->second.image;
    frameTime = it->first;
    ++hits;
    return true;
}

void FrameCache::store(const juce::String& file, juce::Point<int> box, double frameTime, double frameLength, const juce::Image& frame)
{
    if (!frame.isValid() || !std::isfinite(frameTime) || !(frameLength > 0.0)) return;
    const size_t size = (size_t)frame.getWidth() * (size_t)frame.getHeight() * 4;
    const std::lock_guard<std::mutex> held(lock);
    if (size > budget / 4) return; // (One frame never takes most of it.)
    auto& byTime = frames[{ file, box.x, box.y }];
    if (const auto there = byTime.find(frameTime); there != byTime.end())
    {
        bytes -= there->second.bytes;
        --count;
        byTime.erase(there);
    }
    makeRoom(size);
    Entry entry;
    entry.image = frame;
    entry.length = frameLength;
    entry.lastUse = ++clock;
    entry.bytes = size;
    auto& kept = frames[{ file, box.x, box.y }];
    const auto placed = kept.emplace(frameTime, std::move(entry)).first;
    // A frame shows until the next starts (a file whose frames are not all
    // the same length): neither it nor the one before runs over the other.
    if (const auto next = std::next(placed); next != kept.end())
        placed->second.length = juce::jmin(placed->second.length, next->first - frameTime);
    if (placed != kept.begin())
    {
        auto before = std::prev(placed);
        before->second.length = juce::jmin(before->second.length, frameTime - before->first);
    }
    bytes += size;
    ++count;
    ++stores;
}

void FrameCache::makeRoom(size_t wanted)
{
    if (bytes + wanted <= budget) return;
    // The frames used longest ago go, down to nine tenths of the budget (so
    // it is not done again for the very next frame).
    struct Use { juce::uint64 lastUse; Key key; double time; size_t bytes; };
    std::vector<Use> uses;
    uses.reserve((size_t)count);
    for (const auto& [key, byTime] : frames)
        for (const auto& [time, entry] : byTime) uses.push_back({ entry.lastUse, key, time, entry.bytes });
    std::sort(uses.begin(), uses.end(), [](const Use& a, const Use& b) { return a.lastUse < b.lastUse; });
    const size_t target = budget / 10 * 9;
    for (const auto& use : uses)
    {
        if (bytes + wanted <= target) break;
        auto found = frames.find(use.key);
        if (found == frames.end()) continue;
        found->second.erase(use.time);
        if (found->second.empty()) frames.erase(found);
        bytes -= use.bytes;
        --count;
    }
}

void FrameCache::clear()
{
    const std::lock_guard<std::mutex> held(lock);
    frames.clear();
    bytes = 0;
    count = hits = stores = 0;
}

void FrameCache::setBudget(size_t newBudget)
{
    const std::lock_guard<std::mutex> held(lock);
    budget = juce::jmax<size_t>(1, newBudget);
    makeRoom(0);
}

size_t FrameCache::getBudget() const { const std::lock_guard<std::mutex> held(lock); return budget; }
size_t FrameCache::getBytes() const { const std::lock_guard<std::mutex> held(lock); return bytes; }
int FrameCache::getFrames() const { const std::lock_guard<std::mutex> held(lock); return count; }
int FrameCache::getHits() const { const std::lock_guard<std::mutex> held(lock); return hits; }
int FrameCache::getStores() const { const std::lock_guard<std::mutex> held(lock); return stores; }
