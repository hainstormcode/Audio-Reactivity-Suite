#include "ClipAudio.h"
#include "Edition.h"
#include "SongDecoder.h"
#include "StagedFile.h"
#include <cmath>
#include <condition_variable>
#include <mutex>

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

static juce::File cacheFolder()
{
    if (testingFolder() != juce::File()) return testingFolder();
#if JUCE_MAC
    const auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Caches");
#elif JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation(juce::File::windowsLocalAppData);
#else
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
#endif
    return base.getChildFile("Hainstorm").getChildFile(Edition::productName).getChildFile("Clip Audio");
}

static constexpr auto stemCharacters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ ";

int clearCachedAudio()
{
    const auto folder = cacheFolder();
    if (!folder.isDirectory() || folder.isSymbolicLink()) return 0;
    int removed = 0;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.wav"))
    {
        if (file.isSymbolicLink()) continue;
        auto name = file.getFileNameWithoutExtension();
        // Generated names end in a hex hash, optionally followed by -x<speed>.
        // Leave partial writes, subfolders and other audio alone.
        const auto suffix = name.fromLastOccurrenceOf("-", false, false);
        if (suffix.startsWithChar('x') && suffix.length() > 1 && suffix.substring(1).containsOnly("0123456789"))
            name = name.upToLastOccurrenceOf("-", false, false);
        const int dash = name.lastIndexOfChar('-');
        if (dash < 0 || dash > 40 || !name.substring(0, dash).containsOnly(stemCharacters)) continue;
        const auto hash = name.substring(dash + 1);
        if (hash.length() < 12 || hash.length() > 16 || !hash.containsOnly("0123456789abcdef")) continue;
        if (file.deleteFile()) ++removed;
    }
    return removed;
}

juce::File cachedWavFor(const juce::File& video)
{
    const auto folder = cacheFolder();
    const auto key = video.getFullPathName() + "|" + juce::String(video.getSize()) + "|"
                   + juce::String(video.getLastModificationTime().toMilliseconds());
    return folder.getChildFile(video.getFileNameWithoutExtension().retainCharacters(stemCharacters)
                                   .substring(0, 40)
                               + "-" + juce::String::toHexString(key.hashCode64()) + ".wav");
}

juce::Result extractToCache(const juce::File& video, const juce::File& wav)
{
    // (The mixer and the subtitles can want the same file at once.)
    static std::mutex lock;
    static std::condition_variable freed;
    static std::set<juce::String> busy;
    const auto key = wav.getFullPathName();
    {
        std::unique_lock<std::mutex> guard(lock);
        freed.wait(guard, [&] { return busy.count(key) == 0; });
        busy.insert(key);
    }
    struct Done
    {
        const juce::String& key;
        ~Done()
        {
            {
                const std::lock_guard<std::mutex> guard(lock);
                busy.erase(key);
            }
            freed.notify_all();
        }
    } done { key };
    if (wav.existsAsFile() && wav.getSize() > 0) return juce::Result::ok();
    if (!video.existsAsFile()) return juce::Result::fail("The video file is missing.");
    wav.getParentDirectory().createDirectory();
    // Written beside it, then put in place: a half-written one is never read.
    const auto part = wav.getSiblingFile(wav.getFileNameWithoutExtension() + ".part.wav");
    auto result = extractToWav(video, part);
    if (result.wasOk() && !part.moveFileTo(wav))
        result = juce::Result::fail("Its sound could not be kept in " + wav.getParentDirectory().getFullPathName() + ".");
    part.deleteFile();
    return result;
}

juce::File cachedStretchFor(const juce::File& wav, double speed)
{
    return wav.getSiblingFile(wav.getFileNameWithoutExtension() + "-x" + juce::String(speedKey(speed)) + ".wav");
}

juce::Result stretchToWav(const juce::File& source, const juce::File& target, double speed, const std::function<bool()>& keepGoing)
{
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(new juce::FileInputStream(source), true));
    if (reader == nullptr || reader->lengthInSamples <= 0) return juce::Result::fail("Its sound could not be read.");
    speed = juce::jlimit(0.05, 16.0, speed);
    constexpr int window = 2048, hop = window / 2, tolerance = 512, overlap = window / 2;
    const auto inputLength = reader->lengthInSamples;
    const double analysisHop = hop * speed;
    const int channels = 2;
    SongDecoder::FloatWavWriter writer;
    if (const auto opened = writer.open(target, reader->sampleRate, channels); opened.failed()) return opened;
    // A Hann window: at half overlap they sum to one.
    std::vector<float> hann((size_t)window);
    for (int i = 0; i < window; ++i) hann[(size_t)i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float)i / (float)window);
    juce::AudioBuffer<float> grain(channels, window), around(channels, window + 2 * tolerance + hop), natural(channels, overlap);
    std::vector<float> pending((size_t)window * channels, 0.0f), out((size_t)hop * channels);
    juce::int64 previous = 0;
    const auto outputLength = (juce::int64)std::ceil((double)inputLength / speed);
    juce::int64 written = 0;
    for (juce::int64 k = 0; written < outputLength; ++k)
    {
        if (keepGoing && (k & 63) == 0 && !keepGoing()) return juce::Result::fail("Stopped.");
        const auto ideal = (juce::int64)std::llround((double)k * analysisHop);
        juce::int64 position = ideal;
        if (k > 0)
        {
            // Where the last window's waveform would carry on, and the place
            // near the ideal one that is most like it.
            reader->read(&natural, 0, overlap, previous + hop, true, true);
            const auto from = juce::jmax<juce::int64>(0, ideal - tolerance);
            reader->read(&around, 0, around.getNumSamples(), from, true, true);
            const float* n0 = natural.getReadPointer(0);
            const float* n1 = natural.getReadPointer(1);
            double best = -1.0e30;
            juce::int64 bestShift = ideal - from;
            const int span = (int)juce::jmin<juce::int64>(2 * tolerance, around.getNumSamples() - overlap);
            const auto score = [&](int shift)
            {
                const float* a0 = around.getReadPointer(0) + shift;
                const float* a1 = around.getReadPointer(1) + shift;
                double dot = 0.0, energy = 1.0e-9;
                for (int i = 0; i < overlap; i += 2)
                {
                    const float a = a0[i] + a1[i], b = n0[i] + n1[i];
                    dot += (double)a * b;
                    energy += (double)a * a;
                }
                return dot / std::sqrt(energy);
            };
            // Coarse, then fine around the best.
            for (int shift = 0; shift <= span; shift += 8)
                if (const double value = score(shift); value > best) { best = value; bestShift = shift; }
            const int centre = (int)bestShift;
            for (int shift = juce::jmax(0, centre - 7); shift <= juce::jmin(span, centre + 7); ++shift)
                if (const double value = score(shift); value > best) { best = value; bestShift = shift; }
            position = from + bestShift;
        }
        previous = position;
        grain.clear();
        if (position < inputLength) reader->read(&grain, 0, window, position, true, true);
        for (int c = 0; c < channels; ++c)
        {
            const float* g = grain.getReadPointer(c);
            for (int i = 0; i < window; ++i) pending[(size_t)i * channels + (size_t)c] += g[i] * hann[(size_t)i];
        }
        // The first hop is complete: out it goes.
        const int frames = (int)juce::jmin<juce::int64>(hop, outputLength - written);
        std::copy(pending.begin(), pending.begin() + (std::ptrdiff_t)frames * channels, out.begin());
        if (!writer.write(out.data(), frames)) return juce::Result::fail("The stretched sound could not be written.");
        written += frames;
        std::copy(pending.begin() + (std::ptrdiff_t)hop * channels, pending.end(), pending.begin());
        std::fill(pending.end() - (std::ptrdiff_t)hop * channels, pending.end(), 0.0f);
    }
    writer.close();
    return juce::Result::ok();
}

Mixer::Mixer()
{
    formats.registerFormat(new juce::WavAudioFormat(), true);
}

Mixer::~Mixer()
{
    stopTimer();
    *alive = false;
    for (auto& [path, source] : sources)
        for (auto& [key, cancelled] : source.stretching) cancelled->store(true);
    extractor.removeAllJobs(true, 30000);
    for (auto& [path, source] : sources)
        if (source.thumbnail != nullptr) source.thumbnail->removeChangeListener(this);
    // The waveforms go before the cache and the formats they use (members
    // declared after `sources`, so otherwise gone first).
    sources.clear();
}

void Mixer::setClips(std::vector<Clip> clips)
{
    if (wanted == clips && hold() != nullptr) return;
    wanted = std::move(clips);
    for (const auto& clip : wanted)
        if (clip.media != juce::File() && sources.find(clip.media.getFullPathName()) == sources.end()) extract(clip.media);
    requestStretches();
    publish();
}

void Mixer::requestStretches()
{
    // Share speed variants across clips. A render holds only completed
    // readers, so cancelling an obsolete job cannot change its mix.
    std::set<StretchKey> needed;
    for (const auto& clip : wanted)
    {
        if (clip.gain <= 0.0f || clip.end <= clip.start || std::abs(clip.speed - 1.0) < 0.0005) continue;
        const auto path = clip.media.getFullPathName();
        const auto found = sources.find(path);
        if (found == sources.end() || found->second.reader == nullptr) continue;
        const int key = speedKey(clip.speed);
        if (!found->second.stretched.count(key)) needed.emplace(path, key);
    }
    for (auto& [path, source] : sources)
        for (auto job = source.stretching.begin(); job != source.stretching.end();)
        {
            if (needed.erase({ path, job->first }) != 0) ++job;
            else
            {
                job->second->store(true);
                job = source.stretching.erase(job);
            }
        }

    if (pending == needed) return;
    pending = std::move(needed);
    if (pending.empty()) stopTimer();
    else startTimer(120); // During a speed drag the preview resamples directly.
}

void Mixer::timerCallback()
{
    stopTimer();
    for (const auto& [path, key] : pending) stretch(path, key);
    pending.clear();
}

void Mixer::stretch(const juce::String& path, int key)
{
    auto& source = sources[path];
    const auto cancelled = std::make_shared<std::atomic<bool>>(false);
    source.stretching.emplace(key, cancelled);
    const auto wav = source.wav;
    const auto target = cachedStretchFor(wav, key / 1000.0);
    std::weak_ptr<bool> token = alive;
    extractor.addJob([this, token, path, key, wav, target, cancelled]
    {
        if (cancelled->load()) return;
        bool ok = target.existsAsFile() && target.getSize() > 0;
        if (!ok)
            ok = SafeFiles::writeStaged(target, [&](const juce::File& part)
            {
                const auto result = stretchToWav(wav, part, key / 1000.0, [cancelled] { return !cancelled->load(); });
                return result.wasOk() && !cancelled->load();
            }).wasOk();
        if (cancelled->load()) return;
        juce::MessageManager::callAsync([this, token, path, key, target, ok, cancelled]
        {
            if (const auto live = token.lock(); live != nullptr && *live && !cancelled->load())
                stretchReady(path, key, ok ? target : juce::File());
        });
    });
}

void Mixer::stretchReady(const juce::String& path, int key, const juce::File& wav)
{
    auto& source = sources[path];
    source.stretching.erase(key);
    if (wav != juce::File())
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::MemoryMappedAudioFormatReader> mapped(format.createMemoryMappedReader(wav));
        if (mapped != nullptr && mapped->mapEntireFile() && mapped->lengthInSamples > 0)
            source.stretched[key] = std::shared_ptr<juce::AudioFormatReader>(mapped.release());
    }
    if (source.stretched.count(key) == 0) source.stretched[key] = nullptr; // (Not again: it failed.)
    publish();
}

bool Mixer::isStretching() const
{
    if (!pending.empty()) return true;
    for (const auto& [path, source] : sources)
        if (!source.stretching.empty()) return true;
    return false;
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
        if (const auto result = extractToCache(media, wav); result.failed()) problem = result.getErrorMessage();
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
    requestStretches();
    publish();
    if (onChanged) onChanged();
}

void Mixer::publish()
{
    auto next = std::make_shared<Plan>();
    for (const auto& clip : wanted)
    {
        if (clip.end <= clip.start || clip.gain <= 0.0f) continue;
        const auto report = [&](const juce::String& reason)
        {
            if (next->exportProblem.isNotEmpty()) return;
            const auto name = clip.media == juce::File() ? juce::String("Offline clip") : clip.media.getFileName();
            next->exportProblem = name + " at " + juce::String(clip.start, 2) + " s. " + reason;
        };
        const auto found = sources.find(clip.media.getFullPathName());
        if (found == sources.end() || found->second.reader == nullptr)
        {
            if (found == sources.end()) report("Relink the audio or mute its track.");
            else if (found->second.extracting) report("Preparing audio. Try exporting again when ready.");
            else report(found->second.problem + " Relink the audio or mute its track.");
            continue;
        }
        const auto& source = found->second;
        if (std::abs(clip.speed - 1.0) >= 0.0005)
        {
            const auto stretched = source.stretched.find(speedKey(clip.speed));
            if (stretched != source.stretched.end() && stretched->second != nullptr)
            {
                auto warped = clip;
                warped.in = clip.in / clip.speed;
                warped.out = clip.out >= 0.0 ? clip.out / clip.speed : -1.0;
                warped.speed = 1.0;
                next->clips.push_back({ warped, stretched->second });
                continue;
            }
            report(stretched == source.stretched.end() ? "Preparing pitch. Try exporting again when ready."
                                                       : "Pitch processing failed. Reset the speed or mute this track.");
        }
        next->clips.push_back({ clip, source.reader });
    }
    {
        const juce::SpinLock::ScopedLockType lock(planLock);
        plan = std::move(next);
    }
    if (onPlanChanged) onPlanChanged();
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
    for (int i = 0; i < 6000 && (isExtracting() || isStretching()); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
}

std::shared_ptr<const Mixer::Plan> Mixer::hold() const
{
    const juce::SpinLock::ScopedLockType lock(planLock);
    return plan;
}

void Mixer::mix(juce::AudioBuffer<float>& block, int numSamples, double from, double rate, juce::AudioBuffer<float>& scratch) const
{
    mix(hold(), block, numSamples, from, rate, scratch);
}

void Mixer::mix(const std::shared_ptr<const Plan>& current, juce::AudioBuffer<float>& block, int numSamples, double from, double rate,
                juce::AudioBuffer<float>& scratch)
{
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
                const float fade = (float)juce::jlimit(0.0, 1.0, juce::jmin((now - clip.start) / juce::jmax(edge, clip.fadeIn),
                                                                           (clip.end - now) / juce::jmax(edge, clip.fadeOut)));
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
