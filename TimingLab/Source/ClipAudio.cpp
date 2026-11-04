#include "ClipAudio.h"
#include "Edition.h"
#include "SongDecoder.h"
#include <cmath>

namespace ClipAudio
{
#if ! JUCE_MAC
juce::Result extractToWav(const juce::File& video, const juce::File& wav)
{
    // Media Foundation reads a video file's sound as it reads a song's.
    auto result = SongDecoder::decodeToWav(video, wav);
    if (result.failed()) wav.deleteFile();
    return result;
}
#endif

static juce::File& testingFolder()
{
    static juce::File folder;
    return folder;
}

void setCacheFolderForTesting(const juce::File& folder) { testingFolder() = folder; }

juce::File cachedWavFor(const juce::File& video)
{
#if JUCE_MAC
    const auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Caches");
#elif JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation(juce::File::windowsLocalAppData);
#else
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
#endif
    const auto folder = testingFolder() != juce::File() ? testingFolder()
                                                        : base.getChildFile("Hainstorm").getChildFile(Edition::productName).getChildFile("Clip Audio");
    const auto key = video.getFullPathName() + "|" + juce::String(video.getSize()) + "|"
                   + juce::String(video.getLastModificationTime().toMilliseconds());
    return folder.getChildFile(video.getFileNameWithoutExtension().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ")
                                   .substring(0, 40)
                               + "-" + juce::String::toHexString(key.hashCode64()) + ".wav");
}

Mixer::Mixer()
{
    formats.registerFormat(new juce::WavAudioFormat(), true);
}

Mixer::~Mixer()
{
    *alive = false;
    extractor.removeAllJobs(true, 30000);
    for (auto& [path, source] : sources)
        if (source.thumbnail != nullptr) source.thumbnail->removeChangeListener(this);
}

void Mixer::setClips(std::vector<Clip> clips)
{
    wanted = std::move(clips);
    for (const auto& clip : wanted)
        if (sources.find(clip.media.getFullPathName()) == sources.end()) extract(clip.media);
    publish();
}

void Mixer::extract(const juce::File& media)
{
    const auto path = media.getFullPathName();
    auto& source = sources[path];
    source.extracting = true;
    source.problem = "Extracting its sound...";
    const auto wav = cachedWavFor(media);
    std::weak_ptr<bool> token = alive;
    extractor.addJob([this, token, path, media, wav]
    {
        juce::String problem;
        if (!wav.existsAsFile() || wav.getSize() == 0)
        {
            if (!media.existsAsFile()) problem = "The video file is missing.";
            else
            {
                wav.getParentDirectory().createDirectory();
                // Written beside it, then put in place: a half-written one is never read.
                const auto part = wav.getSiblingFile(wav.getFileNameWithoutExtension() + ".part.wav");
                const auto result = extractToWav(media, part);
                if (result.failed()) problem = result.getErrorMessage();
                else if (!part.moveFileTo(wav)) problem = "Its sound could not be kept in " + wav.getParentDirectory().getFullPathName() + ".";
                part.deleteFile();
            }
        }
        juce::MessageManager::callAsync([this, token, path, wav, problem]
        {
            if (const auto live = token.lock(); live != nullptr && *live) sourceReady(path, wav, problem);
        });
    });
}

void Mixer::sourceReady(const juce::String& path, const juce::File& wav, const juce::String& problem)
{
    auto& source = sources[path];
    source.extracting = false;
    source.problem = problem;
    if (problem.isEmpty())
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::MemoryMappedAudioFormatReader> mapped(format.createMemoryMappedReader(wav));
        if (mapped != nullptr && mapped->mapEntireFile() && mapped->lengthInSamples > 0 && mapped->sampleRate > 0.0)
        {
            source.wav = wav;
            source.reader = std::move(mapped);
            source.thumbnail = std::make_unique<juce::AudioThumbnail>(256, formats, thumbnailCache);
            source.thumbnail->addChangeListener(this);
            source.thumbnail->setSource(new juce::FileInputSource(wav));
        }
        else
        {
            source.problem = "Its sound could not be read.";
            wav.deleteFile(); // Extracted again next time.
        }
    }
    publish();
    if (onChanged) onChanged();
}

void Mixer::publish()
{
    auto next = std::make_shared<Plan>();
    for (const auto& clip : wanted)
        if (const auto found = sources.find(clip.media.getFullPathName()); found != sources.end() && found->second.reader != nullptr)
            if (clip.end > clip.start && clip.gain > 0.0f) next->clips.push_back({ clip, found->second.reader });
    const juce::SpinLock::ScopedLockType lock(planLock);
    plan = std::move(next);
}

void Mixer::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (onChanged) onChanged();
}

juce::AudioThumbnail* Mixer::thumbnailFor(const juce::File& media)
{
    const auto found = sources.find(media.getFullPathName());
    return found != sources.end() ? found->second.thumbnail.get() : nullptr;
}

juce::String Mixer::problemFor(const juce::File& media) const
{
    const auto found = sources.find(media.getFullPathName());
    return found != sources.end() ? found->second.problem : juce::String();
}

bool Mixer::isExtracting() const
{
    for (const auto& [path, source] : sources)
        if (source.extracting) return true;
    return false;
}

void Mixer::waitForExtractions()
{
    for (int i = 0; i < 6000 && isExtracting(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
}

void Mixer::mix(juce::AudioBuffer<float>& block, int numSamples, double from, double rate, juce::AudioBuffer<float>& scratch) const
{
    std::shared_ptr<const Plan> current;
    {
        const juce::SpinLock::ScopedLockType lock(planLock);
        current = plan;
    }
    if (current == nullptr || current->clips.empty() || numSamples <= 0 || rate <= 0.0 || scratch.getNumSamples() < 8) return;
    const double blockEnd = from + numSamples / rate;
    constexpr double edge = 0.004; // A clip fades in and out over this (no click at its cut).
    constexpr int segment = 512;
    for (const auto& playing : current->clips)
    {
        const auto& clip = playing.clip;
        auto& reader = *playing.reader;
        if (clip.end <= from || clip.start >= blockEnd) continue;
        const double sourceRate = reader.sampleRate;
        const double sourceLength = (double)reader.lengthInSamples / sourceRate;
        const double last = clip.out >= 0.0 ? juce::jmin(clip.out, sourceLength) : sourceLength;
        const double loopLength = last - clip.in;
        const double step = clip.speed * sourceRate / rate; // Source samples an output sample.
        int a = juce::jmax(0, (int)std::ceil((clip.start - from) * rate - 1.0e-9));
        const int end = juce::jmin(numSamples, (int)std::ceil((clip.end - from) * rate - 1.0e-9));
        while (a < end)
        {
            int b = juce::jmin(end, a + segment);
            const double t = from + a / rate;
            double seconds = clip.in + (t - clip.start) * clip.speed;
            if (clip.loop && loopLength > 1.0e-3)
            {
                if (seconds >= last) seconds = clip.in + std::fmod(seconds - clip.in, loopLength);
                // Not over the loop's end within the segment.
                const int untilWrap = (int)std::floor((last - seconds) * sourceRate / step);
                b = juce::jmin(b, a + juce::jmax(1, untilWrap));
            }
            else if (seconds >= last)
                break;
            const double position = seconds * sourceRate;
            const auto first = (juce::int64)std::floor(position);
            const int needed = juce::jmin(scratch.getNumSamples(), (int)std::ceil((b - a) * step) + 3);
            reader.read(&scratch, 0, needed, first, true, true);
            for (int k = 0; k < b - a; ++k)
            {
                const double at = position - (double)first + k * step;
                const int j = (int)at;
                if (j + 1 >= needed) break;
                const float f = (float)(at - j);
                const double now = t + k / rate;
                const float fade = (float)juce::jlimit(0.0, 1.0, juce::jmin((now - clip.start) / edge, (clip.end - now) / edge));
                const float g = clip.gain * fade;
                for (int channel = 0; channel < juce::jmin(2, block.getNumChannels()); ++channel)
                {
                    const float* in = scratch.getReadPointer(juce::jmin(channel, scratch.getNumChannels() - 1));
                    block.addSample(channel, a + k, (in[j] * (1.0f - f) + in[j + 1] * f) * g);
                }
            }
            a = b;
        }
    }
}
}
