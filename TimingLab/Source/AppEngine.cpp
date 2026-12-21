#include "AppEngine.h"
#include "PluginProcessor.h"
#include "Edition.h"
#include "SongDecoder.h"
#include "TempoDetection.h"
#include "TimingSnapshot.h"
#include <cmath>
#include <utility>

// --- Held sound ------------------------------------------------------------------

class AppEngine::HeldSound final : public juce::Thread
{
public:
    explicit HeldSound(AppEngine& e) : juce::Thread("Held sound"), engine(e)
    {
        ClipAudio::Mixer::prepareScratch(scratch);
        startThread();
    }
    ~HeldSound() override { stopThread(3000); }

    void run() override
    {
        while (!threadShouldExit())
        {
            wait(35);
            if (!engine.prepared.load() || engine.exporting.load() || engine.playheadPlaying.load())
            {
                lastAt = -1.0; // Stopped again: heard afresh, even where it started.
                continue;
            }
            const double at = engine.playheadSeconds.load();
            // (The song's own serial: a waveform drawn in more detail is not another song.)
            const int version = engine.songVersion.load(), sound = engine.soundVersion.load();
            const double rate = engine.blockRate();
            if (at == lastAt && version == lastVersion && sound == lastSound && rate == lastRate) continue;
            lastAt = at;
            lastSound = sound;
            lastRate = rate;
            if (version != lastVersion)
            {
                lastVersion = version;
                juce::File file;
                {
                    const juce::ScopedLock lock(engine.songFileLock);
                    file = engine.songForReading;
                }
                reader.reset(file.existsAsFile() ? engine.formats.createReaderFor(file) : nullptr);
            }
            // The half second before the playhead (long enough for the analysis to settle as it plays).
            const int count = juce::jmax(64, juce::roundToInt(rate * 0.5));
            const double from = juce::jmax(0.0, at - (double)count / rate);
            auto window = std::make_shared<juce::AudioBuffer<float>>(2, count);
            window->clear();
            if (reader != nullptr && reader->sampleRate > 0.0)
            {
                const double sourceRate = reader->sampleRate;
                const auto first = (juce::int64)std::floor(from * sourceRate);
                const int needed = (int)std::ceil((double)count * sourceRate / rate) + 2;
                juce::AudioBuffer<float> source(2, needed);
                source.clear();
                if (first < reader->lengthInSamples) reader->read(&source, 0, needed, first, true, true);
                const float gain = engine.songGain.load();
                const double end = engine.songLength();
                for (int channel = 0; channel < 2; ++channel)
                {
                    const float* in = source.getReadPointer(channel);
                    float* out = window->getWritePointer(channel);
                    for (int i = 0; i < count; ++i)
                    {
                        const double t = from + (double)i / rate;
                        if (t >= end) break;
                        const double position = t * sourceRate - (double)first;
                        const int j = juce::jlimit(0, needed - 2, (int)position);
                        const float f = (float)(position - j);
                        out[i] = (in[j] * (1.0f - f) + in[j + 1] * f) * gain;
                    }
                }
            }
            engine.clipSound.mix(*window, count, from, rate, scratch);
            const juce::SpinLock::ScopedLockType lock(engine.heldLock);
            engine.heldWindow = std::move(window);
            engine.heldAt = at;
            ++engine.heldSerial;
        }
    }

private:
    AppEngine& engine;
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::AudioBuffer<float> scratch;
    double lastAt = -1.0, lastRate = 0.0;
    int lastVersion = -1, lastSound = -1;
};

// --- The timeline's sound, for the visualizers ------------------------------------

class AppEngine::TimelineSound final : public TimelineVisuals::Sound
{
public:
    explicit TimelineSound(AppEngine& e) : engine(e)
    {
        ClipAudio::Mixer::prepareScratch(scratch);
        juce::File file;
        {
            const juce::ScopedLock lock(engine.songFileLock);
            file = engine.songForReading;
        }
        if (engine.hasAudio() && file.existsAsFile()) song.reset(engine.formats.createReaderFor(file));
    }

    // The song (its volume, cut off where it is), then the audio tracks, as the export mixes them.
    void read(juce::AudioBuffer<float>& block, int numSamples, double from, double rate) override
    {
        block.setSize(2, numSamples, false, false, true);
        block.clear();
        if (song != nullptr && song->sampleRate > 0.0)
        {
            const double end = engine.songLength();
            const float gain = engine.songGain.load();
            const double sourceRate = song->sampleRate;
            if (std::abs(sourceRate - rate) < 1.0e-6)
            {
                const auto first = (juce::int64)std::llround(from * rate);
                const auto cut = (juce::int64)std::floor(end * rate);
                const int count = (int)juce::jlimit((juce::int64)0, (juce::int64)numSamples, cut - first);
                if (count > 0 && first >= 0) song->read(&block, 0, count, first, true, true);
            }
            else
            {
                const auto first = (juce::int64)std::floor(from * sourceRate);
                const int needed = (int)std::ceil((double)numSamples * sourceRate / rate) + 2;
                source.setSize(2, needed, false, false, true);
                source.clear();
                if (first < song->lengthInSamples) song->read(&source, 0, needed, juce::jmax((juce::int64)0, first), true, true);
                for (int channel = 0; channel < 2; ++channel)
                {
                    const float* in = source.getReadPointer(channel);
                    float* out = block.getWritePointer(channel);
                    for (int i = 0; i < numSamples; ++i)
                    {
                        const double t = from + (double)i / rate;
                        if (t >= end) break;
                        const double position = t * sourceRate - (double)first;
                        const int j = juce::jlimit(0, needed - 2, (int)position);
                        const float f = (float)(position - j);
                        out[i] = in[j] * (1.0f - f) + in[j + 1] * f;
                    }
                }
            }
            block.applyGain(gain);
        }
        // (In blocks the mixer's scratch holds.)
        for (int done = 0; done < numSamples;)
        {
            const int count = juce::jmin(numSamples - done, 4096);
            juce::AudioBuffer<float> part(block.getArrayOfWritePointers(), 2, done, count);
            engine.clipSound.mix(part, count, from + (double)done / rate, rate, scratch);
            done += count;
        }
    }

private:
    AppEngine& engine;
    std::unique_ptr<juce::AudioFormatReader> song;
    juce::AudioBuffer<float> scratch, source;
};

juce::String AppEngine::visualsKey() const
{
    // What the timeline's sound depends on: the song (its file, volume and
    // end), the audio tracks' clips, and whether their sound is ready yet.
    juce::String key;
    {
        const juce::ScopedLock lock(songFileLock);
        key << songForReading.getFullPathName();
    }
    key << "|" << audioLength.load() << "|" << songGain.load() << "|" << songEnd.load() << "|" << getTimelineLength();
    for (const auto& clip : soundedClips)
        key << "|" << clip.media.getFullPathName() << ":" << clip.start << ":" << clip.end << ":" << clip.in << ":" << clip.out << ":"
            << clip.speed << ":" << clip.gain << ":" << (int)clip.loop << ":" << clip.fadeIn << ":" << clip.fadeOut << ":"
            << clipSound.problemFor(clip.media);
    key << "|" << (int)clipSound.isStretching();
    return key;
}

std::shared_ptr<const AudioVisualFrame> AppEngine::visualFrameAt(double seconds)
{
    if (visuals == nullptr) return nullptr;
    // (The song's own rate, as the export runs at it; else the silent export's.)
    double rate = silentExportRate;
    {
        juce::File file;
        {
            const juce::ScopedLock lock(songFileLock);
            file = songForReading;
        }
        if (hasAudio() && file != visualsSongFile)
        {
            visualsSongFile = file;
            std::unique_ptr<juce::AudioFormatReader> reader(file.existsAsFile() ? formats.createReaderFor(file) : nullptr);
            visualsSongRate = reader != nullptr ? reader->sampleRate : silentExportRate;
        }
        if (hasAudio() && visualsSongRate > 0.0) rate = visualsSongRate;
    }
    visuals->analyse(visualsKey() + "|" + juce::String(rate), getTimelineLength(), rate);
    return visuals->frameAt(seconds);
}

AppEngine::AppEngine(LyricVSTAudioProcessor& p)
    : processor(p), thumbnail(512, formats, thumbnailCache)
{
    formats.registerBasicFormats();
    SongDecoder::removeStaleFiles();
    readAheadThread.startThread(juce::Thread::Priority::normal);
    thumbnail.addChangeListener(this);
    ClipAudio::Mixer::prepareScratch(deviceScratch);
    ClipAudio::Mixer::prepareScratch(exportScratch);
    clipSound.onChanged = [this] { ++audioVersion; }; // A clip's waveform to draw.
    processor.setPlayHead(&playHead);
    processor.setAppHost(this);
    held = std::make_unique<HeldSound>(*this);
    visuals = std::make_unique<TimelineVisuals>([this] { return std::make_unique<TimelineSound>(*this); });
}

AppEngine::~AppEngine()
{
    visuals.reset();
    held.reset();
    cancelExport();
    stopTempoDetection();
    thumbnail.removeChangeListener(this);
    transport.setSource(nullptr);
    readerSource.reset();
    thumbnail.clear();
    decodedSong.deleteFile(); // Once nothing reads it.
    processor.setAppHost(nullptr);
    processor.setPlayHead(nullptr);
    readAheadThread.stopThread(2000);
}

// --- The audio track -------------------------------------------------------------

bool AppEngine::canLoadAudioFile(const juce::String& path) const
{
    const juce::File file(path);
    return file.existsAsFile() && (readsDirectly(file) || SongDecoder::canDecode(file));
}

bool AppEngine::readsDirectly(const juce::File& file) const
{
    return const_cast<juce::AudioFormatManager&>(formats).findFormatForFileExtension(file.getFileExtension()) != nullptr;
}

juce::String AppEngine::songWildcard() const
{
    juce::StringArray patterns;
    patterns.addTokens(const_cast<juce::AudioFormatManager&>(formats).getWildcardForAllFormats(), ";", {});
    for (const auto& extension : SongDecoder::extensions()) patterns.add("*" + extension);
    patterns.trim();
    patterns.removeEmptyStrings();
    patterns.removeDuplicates(true);
    return patterns.joinIntoString(";");
}

bool AppEngine::loadAudioFile(const juce::File& file, bool findTempo)
{
    if (exporting.load())
    {
        showError("Export in progress", "The song can be changed when the export has finished.");
        return false;
    }
    // A song the system decodes (M4A on Windows) plays, draws and exports
    // from a temporary WAV decoded from it.
    juce::File decoded;
    juce::String decodeProblem;
    std::unique_ptr<juce::AudioFormatReader> reader;
    if (file.existsAsFile() && !readsDirectly(file) && SongDecoder::canDecode(file))
    {
        decoded = SongDecoder::newTemporaryFile();
        juce::MouseCursor::showWaitCursor(); // A few seconds for a long song.
        const auto result = SongDecoder::decodeToWav(file, decoded);
        juce::MouseCursor::hideWaitCursor();
        if (result.wasOk()) reader.reset(formats.createReaderFor(decoded));
        else decodeProblem = result.getErrorMessage();
    }
    else
        reader.reset(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        reader.reset();
        decoded.deleteFile();
        showError("Could not open the audio file",
                  file.getFileName() + " is not an audio file " + Edition::productName + " can read."
                      + (decodeProblem.isNotEmpty() ? " " + decodeProblem : juce::String())
                      + "\n\nSupported: " + songWildcard().replace("*", "").replace(";", ", "));
        return false;
    }

    stopTempoDetection(); // It reads the previous song (or its decoded copy).
    stopTransport();
    const double sampleRate = reader->sampleRate;
    const double length = (double)reader->lengthInSamples / sampleRate;
    auto source = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);
    transport.setSource(source.get(), 32768, &readAheadThread, sampleRate, 2);
    readerSource = std::move(source); // After the transport lets go of the previous one.
    offlineSong = {};
    audioFile = file;
    setSongForReading(decoded != juce::File() ? decoded : file);
    audioLength.store(length);
    thumbnail.setSource(new juce::FileInputSource(decoded != juce::File() ? decoded : file));
    // The previous song's decoded copy, now that nothing reads it.
    std::exchange(decodedSong, decoded).deleteFile();
    transport.setPosition(0.0);
    playheadSeconds.store(0.0);
    ++songVersion;
    ++audioVersion;
    if (onSessionChanged) onSessionChanged();
    if (findTempo) detectTempo();
    return true;
}

bool AppEngine::isProjectFile(const juce::String& path) const
{
    return juce::File(path).hasFileExtension(juce::String(Edition::projectExtensionOf(Edition::audioLab)) + ";"
                                             + Edition::formerProjectExtensionOf(Edition::audioLab));
}

void AppEngine::chooseAudioFile()
{
    const auto start = audioFile.existsAsFile() ? audioFile.getParentDirectory()
                                                : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser>("Choose the song", start, songWildcard());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc)
                         {
                             if (const auto file = fc.getResult(); file.existsAsFile()) loadAudioFile(file);
                         });
}

void AppEngine::removeAudio()
{
    if (exporting.load()) return;
    if (!hasAudio())
    {
        if (offlineSong.empty()) return;
        offlineSong = {};
        if (onSessionChanged) onSessionChanged();
        return;
    }
    stopTempoDetection();
    stopTransport();
    transport.setSource(nullptr);
    readerSource.reset();
    thumbnail.clear();
    setSongForReading({});
    std::exchange(decodedSong, juce::File()).deleteFile();
    audioFile = juce::File();
    audioLength.store(0.0);
    playheadSeconds.store(0.0);
    ++songVersion;
    ++audioVersion;
    if (onSessionChanged) onSessionChanged();
}

void AppEngine::changeListenerCallback(juce::ChangeBroadcaster*)
{
    ++audioVersion; // The waveform has more detail.
}

void AppEngine::showError(const juce::String& title, const juce::String& message)
{
    if (onError) onError(title, message);
    else juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, title, message);
}

// --- The transport ---------------------------------------------------------------

bool AppEngine::isPlaying() const
{
    return !exporting.load() && (transport.isPlaying() || clockRunning.load());
}

void AppEngine::stopTransport()
{
    clockRunning.store(false);
    transport.stop(deviceRunning.load());
}

void AppEngine::setTimelineLength(double seconds)
{
    timelineLength.store(std::isfinite(seconds) ? juce::jmax(0.0, seconds) : 0.0);
}

void AppEngine::setPlaying(bool playing)
{
    if (exporting.load()) return;
    if (!playing)
    {
        // (The transport has stopped: with the device running, after its
        // last block, so this is where that block ended. The clock stops
        // where it is.)
        const bool songWasPlaying = transport.isPlaying();
        stopTransport();
        transportMoving.store(false);
        if (songWasPlaying) playheadSeconds.store(transport.getCurrentPosition());
        return;
    }
    const double end = getTimelineLength();
    if (end <= 0.0) return;
    double from = playheadSeconds.load();
    if (from >= end - 0.05) from = 0.0;
    setPlayPosition(from);
    // The song while it lasts; past its end (or without one), the clock.
    if (hasAudio() && from < songLength() - 0.01) transport.start();
    else clockRunning.store(true);
}

double AppEngine::getPlayPosition() const
{
    return playheadSeconds.load();
}

void AppEngine::setPlayPosition(double seconds)
{
    if (exporting.load()) return;
    if (!std::isfinite(seconds)) seconds = 0.0; // (A damaged project's playhead.)
    seconds = juce::jlimit(0.0, getTimelineLength(), seconds);
    const bool playing = isPlaying();
    const bool inSong = hasAudio() && seconds < songLength() - 0.01;
    // Playing on from there: the song, or the clock past its end.
    if (playing && !inSong && transport.isPlaying())
    {
        transport.stop(deviceRunning.load());
        clockRunning.store(true);
    }
    if (hasAudio()) transport.setPosition(juce::jmin(seconds, audioLength.load()));
    transportMoving.store(false);
    playheadSeconds.store(seconds); // Exactly this, and seen at once (also without an audio device).
    if (playing && inSong && clockRunning.load())
    {
        clockRunning.store(false);
        transport.start();
    }
}

void AppEngine::setMonitorVolume(float volume)
{
    volume = std::isfinite(volume) ? juce::jlimit(0.0f, 1.0f, volume) : 1.0f;
    if (monitorVolume.exchange(volume) == volume) return;
    if (onMonitorVolumeChanged) onMonitorVolumeChanged(volume);
}

void AppEngine::setTempo(double bpm)
{
    bpm = bpm > 0.0 ? juce::jlimit(20.0, 400.0, bpm) : 0.0;
    if (std::abs(bpm - tempo.load()) < 1.0e-6) return;
    tempo.store(bpm);
    if (onSessionChanged) onSessionChanged();
}

void AppEngine::setBeatOffset(double seconds)
{
    if (!std::isfinite(seconds)) return;
    if (std::abs(seconds - beatOffset.load()) < 1.0e-9) return;
    beatOffset.store(seconds);
    if (onSessionChanged) onSessionChanged();
}

// --- The audio tracks -------------------------------------------------------------------

void AppEngine::setTimelineSound(const TimingSnapshot& snapshot)
{
    std::vector<ClipAudio::Mixer::Clip> clips;
    // Soloed audio tracks (the song's lane too): only they sound.
    bool anySolo = snapshot.songSolo;
    for (const auto& layer : snapshot.layers) anySolo = anySolo || (layer.kind == LayerKind::audio && layer.solo);
    songGain.store(anySolo && !snapshot.songSolo ? 0.0f : snapshot.songGain);
    songEnd.store(snapshot.songEnd);
    ++soundVersion;
    for (const auto& layer : snapshot.layers)
    {
        if (layer.kind != LayerKind::audio || !layer.visible) continue; // Hidden: muted.
        if (anySolo && !layer.solo) continue;
        for (const auto& c : layer.clips)
        {
            ClipAudio::Mixer::Clip clip;
            if (c.media >= 0 && c.media < (int)snapshot.media.size()) clip.media = snapshot.media[(size_t)c.media].file;
            clip.start = c.start;
            clip.end = c.end;
            clip.in = c.in;
            clip.out = c.out;
            clip.speed = c.speed;
            clip.loop = c.loop;
            clip.gain = c.gain * layer.opacity; // The track's volume.
            clip.fadeIn = c.fadeIn;
            clip.fadeOut = c.fadeOut;
            clips.push_back(clip);
        }
    }
    soundedClips = clips;
    clipSound.setClips(std::move(clips));
}

// --- Tempo detection ----------------------------------------------------------------

void AppEngine::detectTempo()
{
    stopTempoDetection();
    if (!hasAudio()) return;
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(decodedSong != juce::File() ? decodedSong : audioFile));
    tempoFinder.start(std::move(reader), [this](const TempoDetection::Result& result) { applyTempoDetection(result); });
}

void AppEngine::applyTempoDetection(const TempoDetection::Result& result)
{
    if (!result.found) return;
    const double bpm = TempoFinder::rounded(result.bpm);
    beatOffset.store(result.firstBeat); // One change for both (setTempo tells).
    if (std::abs(juce::jlimit(20.0, 400.0, bpm) - tempo.load()) < 1.0e-6)
    {
        if (onSessionChanged) onSessionChanged();
    }
    else
        setTempo(bpm);
}

void AppEngine::waitForTempoDetection()
{
    tempoFinder.waitUntilDone();
}

juce::Optional<juce::AudioPlayHead::PositionInfo> AppEngine::PlayHead::getPosition() const
{
    PositionInfo info;
    const double seconds = engine.playheadSeconds.load();
    info.setTimeInSeconds(seconds);
    info.setIsPlaying(engine.playheadPlaying.load());
    if (const double bpm = engine.tempo.load(); bpm > 0.0)
    {
        // Beat 0 is bar 1's downbeat (the beat offset).
        const double ppq = (seconds - engine.beatOffset.load()) * bpm / 60.0;
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setTimeSignature(TimeSignature { 4, 4 });
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
    }
    return info;
}

// --- Playback through the plug-in --------------------------------------------------

void AppEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    deviceRunning.store(false); // Until it calls back.
    prepare(device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
}

void AppEngine::audioDeviceStopped()
{
    deviceRunning.store(false);
    release();
}

void AppEngine::prepareProcessorLocked(double sampleRate, int blockSize)
{
    processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
    processor.prepareToPlay(sampleRate, blockSize);
}

void AppEngine::prepare(double sampleRate, int blockSize)
{
    transport.prepareToPlay(blockSize, sampleRate);
    buffer.setSize(2, juce::jmax(blockSize, 4096));
    heldBlock.setSize(2, juce::jmax(blockSize, 4096));
    // An export in progress keeps the plug-in at the song's rate; it moves
    // back to the device's when the export finishes.
    const juce::ScopedLock lock(processor.getCallbackLock());
    deviceRate.store(sampleRate);
    deviceBlock = blockSize;
    if (!exporting.load()) prepareProcessorLocked(sampleRate, blockSize);
    prepared.store(true);
}

void AppEngine::release()
{
    prepared.store(false);
    transport.releaseResources();
    const juce::ScopedLock lock(processor.getCallbackLock());
    deviceRate.store(0.0);
    if (!exporting.load()) processor.releaseResources();
}

void AppEngine::restoreAfterExport()
{
    // Neither a new device setup nor another callback can see the
    // processor halfway between the export and the playback configuration.
    const juce::ScopedLock lock(processor.getCallbackLock());
    processor.setNonRealtime(false);
    const auto rate = deviceRate.load();
    if (rate > 0.0 && prepared.load()) prepareProcessorLocked(rate, deviceBlock);
    else processor.releaseResources();
    exporting.store(false);
}

void AppEngine::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs, int numOutputs,
                                                 int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    deviceRunning.store(true);
    renderBlock(outputs, numOutputs, numSamples);
}

void AppEngine::renderBlock(float* const* outputs, int numOutputs, int numSamples)
{
    const auto silence = [&]
    {
        for (int channel = 0; channel < numOutputs; ++channel)
            if (outputs[channel] != nullptr) juce::FloatVectorOperations::clear(outputs[channel], numSamples);
    };
    // During an export the worker drives the plug-in; the speakers stay quiet.
    if (!prepared.load() || exporting.load())
    {
        silence();
        return;
    }
    if (numSamples > buffer.getNumSamples())
    {
        buffer.setSize(2, numSamples, false, false, true); // Only if the device grows its blocks.
        heldBlock.setSize(2, numSamples, false, false, true);
    }

    juce::AudioBuffer<float> block(buffer.getArrayOfWritePointers(), 2, numSamples);
    // The silent clock: the plug-in hears silence at the play head, which
    // then moves on by the block (unless the window moved it meanwhile).
    if (clockRunning.load())
    {
        double from = playheadSeconds.load();
        const double end = getTimelineLength();
        const double to = juce::jmin(end, from + (double)numSamples / blockRate());
        playheadPlaying.store(true);
        block.clear();
        // (The audio tracks sound past the song's end too.)
        clipSound.mix(block, numSamples, from, blockRate(), deviceScratch);
        midi.clear();
        {
            const juce::ScopedLock lock(processor.getCallbackLock());
            if (exporting.load()) block.clear();
            else if (!processor.isSuspended()) processor.processBlock(block, midi);
        }
        playheadSeconds.compare_exchange_strong(from, to);
        if (to >= end) clockRunning.store(false);
        toSpeakers(block, outputs, numOutputs, numSamples);
        return;
    }
    const bool playing = transport.isPlaying();
    // While the song plays the play head is the transport's position (and
    // once more after the song ends, for where it ended). Stopped, it stays
    // exactly where it was put: the transport keeps positions in whole
    // samples, converted between the song's and the device's rates, and a
    // frame's start read back from it could fall a fraction of a sample
    // early, inside the frame before. Stepping a frame on from there went to
    // the same frame again, so the arrow keys stopped at such frames.
    if (const bool wasMoving = transportMoving.exchange(playing); playing || wasMoving)
        playheadSeconds.store(transport.getCurrentPosition());
    playheadPlaying.store(playing);
    const double blockFrom = transport.getCurrentPosition();
    transport.getNextAudioBlock(juce::AudioSourceChannelInfo(block));
    // The song's volume, and its end where it is cut off.
    if (playing)
    {
        block.applyGain(songGain.load());
        const double cut = songLength();
        if (blockFrom + (double)numSamples / blockRate() > cut)
        {
            const int keep = juce::jlimit(0, numSamples, (int)std::floor((cut - blockFrom) * blockRate()));
            if (keep < numSamples) block.clear(keep, numSamples - keep);
            if (cut < audioLength.load() - 1.0e-3)
            {
                // Cut off before its end: the song stops there (the clock plays on past it).
                transport.stop(false);
                transportMoving.store(false);
                playheadSeconds.store(cut);
                if (timelineLength.load() > cut + 0.01) clockRunning.store(true);
                else playheadPlaying.store(false);
            }
        }
    }
    // The audio tracks with the song (only while it plays).
    if (playing) clipSound.mix(block, numSamples, blockFrom, blockRate(), deviceScratch);
    // The song just ended inside a longer timeline: the clock plays on from there.
    if (playing && !transport.isPlaying() && timelineLength.load() > audioLength.load() + 0.01)
    {
        playheadSeconds.store(audioLength.load());
        transportMoving.store(false);
        clockRunning.store(true);
    }
    midi.clear();
    // Stopped: the plug-in hears the sound just before the playhead once
    // (its analysis shows that moment), then nothing, so it holds still; the
    // speakers stay quiet.
    if (!playing && !clockRunning.load())
    {
        std::shared_ptr<const juce::AudioBuffer<float>> window;
        double windowAt = -1.0;
        int serial = -1;
        {
            const juce::SpinLock::ScopedTryLockType lock(heldLock);
            if (lock.isLocked())
            {
                window = heldWindow;
                windowAt = heldAt;
                serial = heldSerial;
            }
        }
        // (A window for where the playhead was before is not heard: it is on its way.)
        const bool current = window != nullptr && std::abs(windowAt - playheadSeconds.load()) < 1.0e-6;
        if (current && serial != heldFed)
        {
            heldFed = serial;
            heldPosition = 0;
        }
        if (current && heldBlock.getNumSamples() >= numSamples)
        {
            // Up to a few blocks of it a callback, in order.
            const int length = window->getNumSamples();
            for (int budget = 4; budget > 0 && heldPosition < length; --budget)
            {
                const int run = juce::jmin(numSamples, length - heldPosition);
                juce::AudioBuffer<float> heard(heldBlock.getArrayOfWritePointers(), 2, run);
                for (int channel = 0; channel < 2; ++channel) heard.copyFrom(channel, 0, *window, channel, heldPosition, run);
                heldPosition += run;
                const juce::ScopedLock lock(processor.getCallbackLock());
                if (!exporting.load() && !processor.isSuspended()) processor.processBlock(heard, midi);
            }
        }
        block.clear();
        toSpeakers(block, outputs, numOutputs, numSamples);
        return;
    }
    heldFed = -1; // Playing: heard afresh once it stops.
    {
        const juce::ScopedLock lock(processor.getCallbackLock());
        if (exporting.load() || processor.isSuspended()) block.clear();
        else processor.processBlock(block, midi);
    }
    toSpeakers(block, outputs, numOutputs, numSamples);
}

void AppEngine::toSpeakers(const juce::AudioBuffer<float>& block, float* const* outputs, int numOutputs, int numSamples)
{
    // The monitor volume: on what goes to the speakers only, after the
    // plug-in has taken the song as it is (its analysis drives the lyrics'
    // audio response and the visualizers). It glides over the block, so a
    // slider move never clicks.
    const float gain = monitorGainFor(monitorVolume.load());
    for (int channel = 0; channel < numOutputs; ++channel)
        if (outputs[channel] != nullptr)
        {
            const float* source = block.getReadPointer(juce::jmin(channel, 1));
            if (gain == lastMonitorGain)
                juce::FloatVectorOperations::copyWithMultiply(outputs[channel], source, gain, numSamples);
            else
                for (int i = 0; i < numSamples; ++i)
                    outputs[channel][i] = source[i] * (lastMonitorGain + (gain - lastMonitorGain) * (float)(i + 1) / (float)numSamples);
        }
    lastMonitorGain = gain;
}

// --- Export: the whole song through the plug-in, offline --------------------------

bool AppEngine::startExport(const VideoExporter::ExportSettings& settings, const LookParams& look, juce::String& error)
{
    if (exporting.load() || processor.isExporting())
    {
        error = "An export is already running.";
        return false;
    }
    if (exportThread.joinable()) exportThread.join();
    // An edit may have arrived since the last editor timer tick. Publish
    // the current mix and check that exact plan before touching transport.
    const auto snapshot = processor.getSnapshot();
    setTimelineSound(*snapshot);
    bool anyTimed = false;
    for (const auto& layer : snapshot->layers) anyTimed = anyTimed || !layer.clips.empty();
    setTimelineLength(anyTimed || hasAudio() ? snapshot->duration : 0.0);
    const auto plan = clipSound.hold();
    if (plan->exportProblem.isNotEmpty())
    {
        error = plan->exportProblem;
        return false;
    }
    if (getTimelineLength() <= 0.0)
    {
        error = "Nothing to export yet: put clips on the timeline, or add a song.";
        return false;
    }
    std::unique_ptr<juce::AudioFormatReader> reader;
    if (hasAudio())
    {
        reader.reset(formats.createReaderFor(decodedSong != juce::File() ? decodedSong : audioFile));
        if (reader == nullptr)
        {
            error = "Could not read " + audioFile.getFileName() + ". Is it still there?";
            return false;
        }
    }

    stopTransport();
    {
        const juce::ScopedLock lock(processor.getCallbackLock());
        exporting.store(true);
        processor.setNonRealtime(true);
        prepareProcessorLocked(reader != nullptr ? reader->sampleRate : silentExportRate, exportBlockSize);
    }

    auto appSettings = settings;
    appSettings.fromApp = true;
    appSettings.expectedSeconds = getTimelineLength();
    if (!processor.armDawExport(appSettings, look))
    {
        restoreAfterExport();
        error = "Could not start the export. Check that the destination folder can be written to.";
        return false;
    }
    stopExport.store(false);
    // Its sound as the timeline has it now (the song's volume and end, the
    // audio tracks' clips): kept for it, as its pictures are (the snapshot),
    // so edits, undo and redo while it runs do not reach it.
    ExportSound sound;
    sound.songGain = songGain.load();
    sound.songLength = songLength();
    sound.timelineLength = timelineLength.load();
    sound.clips = plan;
    exportThread = std::thread([this, source = std::move(reader), sound]() mutable { runExport(std::move(source), sound); });
    return true;
}

void AppEngine::runExport(std::unique_ptr<juce::AudioFormatReader> reader, const ExportSound& sound)
{
    juce::AudioBuffer<float> block(2, exportBlockSize);
    juce::MidiBuffer noMidi;
    // The whole timeline: the song, then silence to the last clip's end (or
    // silence throughout, without a song).
    const double rate = reader != nullptr ? reader->sampleRate : silentExportRate;
    const juce::int64 songSamples = reader != nullptr ? reader->lengthInSamples : 0;
    // (The song as far as it was cut off: the video ends there too, unless clips run on.)
    const juce::int64 songCut = juce::jmin(songSamples, (juce::int64)std::floor(sound.songLength * rate));
    const auto total = juce::jmax(songCut, (juce::int64)std::ceil(sound.timelineLength * rate));
    for (juce::int64 position = 0; position < total && !stopExport.load(); position += exportBlockSize)
    {
        const int count = (int)juce::jmin((juce::int64)exportBlockSize, total - position);
        block.setSize(2, count, false, false, true);
        block.clear();
        // The song as the timeline has it: its volume, cut off where its end was dragged.
        if (position < songCut)
        {
            reader->read(&block, 0, (int)juce::jmin((juce::int64)count, songCut - position), position, true, true); // Mono songs fill both channels.
            block.applyGain(sound.songGain);
        }
        ClipAudio::Mixer::mix(sound.clips, block, count, (double)position / rate, rate, exportScratch); // The audio tracks.
        playheadSeconds.store((double)position / rate);
        playheadPlaying.store(true);
        {
            // The exporter's bounded queue paces this loop to the renderer.
            const juce::ScopedLock lock(processor.getCallbackLock());
            processor.processBlock(block, noMidi);
        }
        if (!processor.isExporting()) break; // Failed or cancelled.
    }
    processor.getExporter().finishInput();
    while (processor.isExporting())
        juce::Thread::sleep(15);

    playheadSeconds.store(transport.getCurrentPosition());
    playheadPlaying.store(false);
    restoreAfterExport();
}

void AppEngine::cancelExport()
{
    if (exporting.load())
    {
        stopExport.store(true);
        processor.requestExportCancel();
    }
    waitForExport();
}

void AppEngine::waitForExport()
{
    if (exportThread.joinable()) exportThread.join();
}

// --- Saved with the project --------------------------------------------------------

juce::ValueTree AppEngine::makeSessionState(const juce::File& song, double tempo, double position,
                                            const juce::File& projectFile, double beatOffset)
{
    juce::ValueTree state("Session");
    if (song != juce::File())
    {
        state.setProperty("audio", song.getFullPathName(), nullptr);
        if (projectFile != juce::File())
            state.setProperty("audioRelative", song.getRelativePathFrom(projectFile.getParentDirectory()), nullptr);
    }
    state.setProperty("tempo", tempo, nullptr);
    state.setProperty("beatOffset", beatOffset, nullptr);
    state.setProperty("position", position, nullptr);
    return state;
}

juce::ValueTree AppEngine::getSessionState(const juce::File& projectFile) const
{
    auto state = makeSessionState(hasAudio() ? audioFile : juce::File(), tempo.load(), playheadSeconds.load(),
                                  projectFile, beatOffset.load());
    offlineSong.restorePaths(state, projectFile);
    return state;
}

juce::File AppEngine::findSong(const juce::ValueTree& state, const juce::File& projectFile)
{
    return OfflineSong { state.getProperty("audio").toString(), state.getProperty("audioRelative").toString(), projectFile }.resolve();
}

juce::File AppEngine::setSessionState(const juce::ValueTree& state, const juce::File& projectFile)
{
    // (As setTempo keeps it: 0 for none, else 20 to 400.)
    const double savedTempo = state.getProperty("tempo", 0.0);
    tempo.store(savedTempo > 0.0 ? juce::jlimit(20.0, 400.0, savedTempo) : 0.0);
    // (Not a number, from a damaged project: none, as setBeatOffset would keep it.)
    const double savedOffset = state.getProperty("beatOffset", 0.0);
    beatOffset.store(std::isfinite(savedOffset) ? savedOffset : 0.0);
    if (state.getProperty("audio").toString().isEmpty() && state.getProperty("audioRelative").toString().isEmpty())
    {
        removeAudio();
        return {};
    }
    const auto song = findSong(state, projectFile);
    const auto keepOffline = [&]
    {
        removeAudio();
        offlineSong = { state.getProperty("audio").toString(), state.getProperty("audioRelative").toString(), projectFile };
    };
    if (SafeFiles::isNetworkPath(song.getFullPathName()) || !song.existsAsFile())
    {
        keepOffline();
        return song;
    }
    if (!loadAudioFile(song, false))
    {
        keepOffline();
        return {};
    }
    setPlayPosition((double)state.getProperty("position", 0.0));
    return {};
}
