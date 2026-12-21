#include "Subtitles.h"
#include "SongDecoder.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <limits>
#if TIMINGLAB_HAS_WHISPER
 #include <whisper.h>
 #include <ggml-backend.h>
#endif

namespace Subtitles
{
std::vector<Line> linesFromWords(const std::vector<Word>& heardWords, const Options& options)
{
    // Over music Whisper often gives a run of words one moment (each starting
    // and ending at the same time). Lines made from them all began at once and
    // overlapped, so they went on a track each (8 tracks of flickering
    // 0.05 s chunks on "think fast"). Such a run is spread evenly over the
    // time up to the next word (at most 0.4 s a word).
    std::vector<Word> words;
    for (const auto& word : heardWords)
        if (word.text.trim().isNotEmpty() && std::isfinite(word.start) && std::isfinite(word.end)) words.push_back(word);
    for (size_t first = 0; first < words.size();)
    {
        size_t last = first;
        while (last + 1 < words.size() && words[last + 1].start < words[first].start + 0.02) ++last;
        const size_t count = last - first + 1;
        if (count > 1)
        {
            const double from = words[first].start;
            const double next = last + 1 < words.size() ? words[last + 1].start : from + 0.3 * (double)count;
            double span = juce::jmin(next - from, 0.4 * (double)count);
            if (span < 0.05 * (double)count) span = 0.15 * (double)count; // (No room: a little past the next word, which moves up below.)
            for (size_t k = 0; k < count; ++k)
            {
                auto& word = words[first + k];
                word.start = from + span * (double)k / (double)count;
                word.end = juce::jmax(word.start + 0.05, k + 1 == count ? juce::jmin(word.end, from + span) : from + span * (double)(k + 1) / (double)count);
            }
        }
        first = last + 1;
    }
    // Every word a moment after the one before (catching up its own time again where there is room).
    for (size_t i = 1; i < words.size(); ++i)
        if (words[i].start < words[i - 1].start + 0.12)
        {
            words[i].start = words[i - 1].start + 0.12;
            words[i].end = juce::jmax(words[i].end, words[i].start + 0.05);
        }
    std::vector<Line> lines;
    const int maximumWords = juce::jmax(1, options.maximumWords);
    int wordsInLine = 0;
    const double maximumSeconds = juce::jmax(1.0, options.maximumSeconds);
    Line line;
    bool open = false, sentenceEnded = false;
    double lastEnd = 0.0;
    const auto close = [&]
    {
        if (open && line.text.isNotEmpty()) lines.push_back(line);
        line = {};
        wordsInLine = 0;
        open = false;
        sentenceEnded = false;
    };
    for (const auto& heard : words)
    {
        const auto text = heard.text.trim();
        if (text.isEmpty() || !std::isfinite(heard.start) || !std::isfinite(heard.end)) continue;
        // (Times in order: a word never starts before the one before it.)
        const double start = juce::jmax(0.0, heard.start, open ? line.start : 0.0);
        const double end = juce::jmax(start + 0.05, heard.end);
        if (open && (start - lastEnd >= options.gapSeconds || sentenceEnded
                     || wordsInLine >= maximumWords || end - line.start > maximumSeconds))
            close();
        if (!open)
        {
            open = true;
            line.start = start;
            line.text = text;
        }
        else
            line.text << " " << text;
        ++wordsInLine;
        line.end = juce::jmax(line.end, end);
        lastEnd = end;
        sentenceEnded = text.endsWithChar('.') || text.endsWithChar('?') || text.endsWithChar('!');
    }
    close();
    // Each line holds a moment after its last word, never into the next line
    // (which starts no sooner than this one ends: one track, never overlapping).
    for (size_t i = 0; i < lines.size(); ++i)
    {
        double end = lines[i].end + juce::jmax(0.0, options.holdSeconds);
        if (i + 1 < lines.size()) end = juce::jmin(end, lines[i + 1].start);
        lines[i].end = juce::jmax(lines[i].start + 0.05, end);
        if (i + 1 < lines.size() && lines[i + 1].start < lines[i].end)
        {
            lines[i + 1].start = lines[i].end;
            lines[i + 1].end = juce::jmax(lines[i + 1].end, lines[i + 1].start + 0.05);
        }
    }
    return lines;
}

std::vector<Word> wordsInClip(const std::vector<Word>& words, const ClipPlacement& clip)
{
    const double speed = clip.speed > 1.0e-3 ? clip.speed : 1.0;
    std::vector<Word> shown;
    for (auto word : words)
    {
        word.start = clip.start + (word.start - clip.in) / speed;
        word.end = clip.start + (word.end - clip.in) / speed;
        if (word.end > clip.start && word.start < clip.end)
        {
            word.start = juce::jmax(word.start, clip.start);
            word.end = juce::jmin(word.end, clip.end);
            shown.push_back(word);
        }
    }
    return shown;
}

std::vector<std::vector<Line>> intoTracks(std::vector<Line> lines)
{
    std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.start < b.start; });
    std::vector<std::vector<Line>> tracks;
    for (auto& line : lines)
    {
        auto room = std::find_if(tracks.begin(), tracks.end(),
                                 [&line](const std::vector<Line>& track) { return track.back().end <= line.start + 1.0e-9; });
        if (room == tracks.end()) tracks.push_back({ std::move(line) });
        else room->push_back(std::move(line));
    }
    return tracks;
}

juce::String toSubRip(const std::vector<Line>& lines)
{
    const auto stamp = [](double seconds)
    {
        const auto ms = (juce::int64)std::llround(juce::jmax(0.0, seconds) * 1000.0);
        return juce::String::formatted("%02d:%02d:%02d,%03d", (int)(ms / 3600000), (int)(ms / 60000 % 60), (int)(ms / 1000 % 60), (int)(ms % 1000));
    };
    juce::String text;
    int number = 1;
    for (const auto& line : lines)
        text << number++ << "\n" << stamp(line.start) << " --> " << stamp(line.end) << "\n" << line.text << "\n\n";
    return text;
}

juce::Array<juce::File> modelLocations()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    // The app's Resources on the Mac (Contents/MacOS/..), else beside the program.
    return { folder.getSiblingFile("Resources").getChildFile("Whisper").getChildFile("ggml-base.bin"),
             folder.getChildFile("Whisper").getChildFile("ggml-base.bin") };
}

namespace
{
juce::File modelFile()
{
    for (const auto& file : modelLocations())
        if (file.existsAsFile()) return file;
    return {};
}

// The language's code from "French (fr)", "fr" or "fr-FR".
juce::String languageCode(const juce::String& language)
{
    auto code = language.containsChar('(') ? language.fromLastOccurrenceOf("(", false, false).upToFirstOccurrenceOf(")", false, false)
                                           : language;
    return code.upToFirstOccurrenceOf("-", false, false).upToFirstOccurrenceOf("_", false, false).trim().toLowerCase();
}

}

// The sound as Whisper hears it: mono, 16 kHz, floats. Read by JUCE's
// readers (and the system's for M4A on the Mac); Windows' M4A through
// Media Foundation (SongDecoder) first.
bool readSound(const juce::File& file, std::vector<float>& mono, juce::String& error, const std::function<bool()>& keepGoing)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    mono.clear();
    juce::File decoded;
    const struct Cleanup
    {
        juce::File& file;
        ~Cleanup() { if (file != juce::File()) file.deleteFile(); }
    } cleanup { decoded }; // Close the reader before removing its file on Windows.
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr && SongDecoder::canDecode(file))
    {
        decoded = SongDecoder::newTemporaryFile();
        if (const auto result = SongDecoder::decodeToWav(file, decoded); result.failed())
        {
            error = result.getErrorMessage();
            return false;
        }
        reader.reset(formats.createReaderFor(decoded));
    }
    if (reader == nullptr || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
    {
        error = "Its sound could not be read.";
        return false;
    }
    constexpr double rate = 16000.0;
    const double ratio = reader->sampleRate / rate;
    const int channels = (int)juce::jlimit(1u, 2u, reader->numChannels);
    constexpr int block = 1 << 16;
    juce::AudioBuffer<float> buffer(channels, block);
    std::vector<float> source;
    const double samples = std::floor((double)reader->lengthInSamples / ratio);
    // whisper_full accepts a signed int sample count.
    if (!std::isfinite(samples) || samples < 1 || samples > std::numeric_limits<int>::max())
    {
        error = "The audio length is outside the range supported for subtitles.";
        return false;
    }
    source.reserve(block + 64);
    mono.reserve((size_t)samples);
    juce::LagrangeInterpolator interpolator;
    // (A gentle low-pass first: nothing above 8 kHz folds back down.)
    float low1 = 0.0f, low2 = 0.0f;
    const float k = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 7000.0f / (float)reader->sampleRate);
    for (juce::int64 at = 0; at < reader->lengthInSamples; at += block)
    {
        if (keepGoing && !keepGoing())
        {
            mono.clear();
            return false;
        }
        const int n = (int)juce::jmin<juce::int64>(block, reader->lengthInSamples - at);
        if (!reader->read(&buffer, 0, n, at, true, channels > 1))
        {
            mono.clear();
            error = "Its sound could not be read.";
            return false;
        }
        for (int i = 0; i < n; ++i)
        {
            float v = buffer.getSample(0, i);
            if (channels > 1) v = 0.5f * (v + buffer.getSample(1, i));
            low1 += (v - low1) * k;
            low2 += (low1 - low2) * k;
            source.push_back(std::isfinite(low2) ? low2 : 0.0f);
        }
        // Round the cumulative output position, never each block. Carry
        // the unconsumed samples and interpolation phase across boundaries.
        const int previous = (int)mono.size();
        const int end = (int)((double)(at + n) / ratio);
        if (end <= previous) continue;
        mono.resize((size_t)end);
        const int consumed = interpolator.process(ratio, source.data(), mono.data() + previous,
                                                  end - previous, (int)source.size(), 0);
        source.erase(source.begin(), source.begin() + consumed);
    }
    return !mono.empty();
}

bool available(juce::String& why)
{
   #if TIMINGLAB_HAS_WHISPER
    if (modelFile() == juce::File())
    {
        why = "Subtitles need Whisper's model (Whisper/ggml-base.bin beside the app), which this installation does not have.";
        return false;
    }
    return true;
   #else
    why = "This build of the app was made without automatic subtitles.";
    return false;
   #endif
}

juce::StringArray languages()
{
    juce::StringArray found;
   #if TIMINGLAB_HAS_WHISPER
    for (int id = 0; id <= whisper_lang_max_id(); ++id)
        found.add(juce::String(whisper_lang_str_full(id)).substring(0, 1).toUpperCase() + juce::String(whisper_lang_str_full(id)).substring(1)
                  + " (" + whisper_lang_str(id) + ")");
    found.sort(true);
   #endif
    return found;
}

Result transcribe(const juce::File& audio, const Options& options, const std::function<bool()>& keepGoing)
{
    Result result;
    if (!available(result.error)) return result;
   #if TIMINGLAB_HAS_WHISPER
    std::vector<float> sound;
    if (!readSound(audio, sound, result.error, keepGoing))
    {
        if (result.error.isEmpty()) result.error = keepGoing && !keepGoing() ? "Stopped." : "Its sound could not be read.";
        return result;
    }
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr); // (Quiet.)
    auto contextParams = whisper_context_default_params();
    // A headless Mac can advertise a Metal backend without a usable
    // device. Whisper assumes a successful allocation while loading weights.
    // Check the same first GPU it selects before asking it to load the model.
    contextParams.use_gpu = false;
    for (size_t i = 0; i < ggml_backend_dev_count(); ++i)
    {
        auto device = ggml_backend_dev_get(i);
        const auto type = ggml_backend_dev_type(device);
        if (type != GGML_BACKEND_DEVICE_TYPE_GPU && type != GGML_BACKEND_DEVICE_TYPE_IGPU) continue;
        if (auto buffers = ggml_backend_dev_buffer_type(device))
            if (auto probe = ggml_backend_buft_alloc_buffer(buffers, 4096))
            {
                ggml_backend_buffer_free(probe);
                contextParams.use_gpu = true;
            }
        break;
    }
    contextParams.flash_attn = true;
    std::unique_ptr<whisper_context, void (*)(whisper_context*)> context(
        whisper_init_from_file_with_params(modelFile().getFullPathName().toRawUTF8(), contextParams), whisper_free);
    if (context == nullptr)
    {
        result.error = "Whisper's model could not be loaded.";
        return result;
    }
    auto params = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    params.beam_search.beam_size = 5;
    params.n_threads = juce::jlimit(1, 8, juce::SystemStats::getNumCpus() - 1);
    params.print_progress = params.print_realtime = params.print_timestamps = params.print_special = false;
    params.token_timestamps = true;   // When each word is said.
    params.split_on_word = true;
    params.suppress_blank = true;
    params.suppress_nst = true;       // Not "[Music]" and the like.
    params.translate = false;
    const auto code = languageCode(options.language);
    params.language = code.isNotEmpty() && whisper_lang_id(code.toRawUTF8()) >= 0 ? code.toRawUTF8() : "auto";
    params.detect_language = false;
    struct Stop { const std::function<bool()>* keepGoing; } stop { &keepGoing };
    params.abort_callback = [](void* data) { const auto* s = static_cast<Stop*>(data); return *s->keepGoing && !(*s->keepGoing)(); };
    params.abort_callback_user_data = &stop;
    if (whisper_full(context.get(), params, sound.data(), (int)sound.size()) != 0)
    {
        result.error = keepGoing && !keepGoing() ? "Stopped." : "Whisper could not listen to it.";
        return result;
    }
    // Words from its tokens: a token beginning with a space begins a word.
    const auto end = whisper_token_eot(context.get());
    for (int segment = 0; segment < whisper_full_n_segments(context.get()); ++segment)
    {
        Word word;
        bool open = false;
        for (int token = 0; token < whisper_full_n_tokens(context.get(), segment); ++token)
        {
            const auto data = whisper_full_get_token_data(context.get(), segment, token);
            if (data.id >= end) continue; // (Its special tokens.)
            const auto text = juce::String::fromUTF8(whisper_full_get_token_text(context.get(), segment, token));
            if (text.isEmpty()) continue;
            const double t0 = (double)data.t0 * 0.01, t1 = (double)data.t1 * 0.01;
            if (!open || text.startsWithChar(' '))
            {
                if (open && word.text.trim().isNotEmpty()) result.words.push_back(word);
                word = {};
                word.text = text.trimStart();
                word.start = t0;
                word.end = juce::jmax(t0, t1);
                open = true;
            }
            else
            {
                word.text << text;
                word.end = juce::jmax(word.end, t1);
            }
        }
        if (open && word.text.trim().isNotEmpty()) result.words.push_back(word);
    }
    std::stable_sort(result.words.begin(), result.words.end(), [](const Word& a, const Word& b) { return a.start < b.start; });
    if (result.words.empty()) result.error = "No words were heard.";
   #endif
    return result;
}
}
