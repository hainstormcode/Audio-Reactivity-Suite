#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

// Automatic subtitles: the words heard in a sound (the song, or a clip's own
// sound), with when each is said, made into timed lines for a lyric track.
//
// The listening is whisper.cpp with OpenAI's Whisper "base" model (both MIT),
// built into the app and run on the computer (nothing is sent anywhere), the
// same on the Mac and Windows. The model ships beside the app; without it
// (a build that could not fetch it) `available` says so. The line-making
// (linesFromWords) is the app's own.
namespace Subtitles
{
// Prepare 16 kHz mono samples without retaining the whole input-rate track.
bool readSound(const juce::File& file, std::vector<float>& mono, juce::String& error, const std::function<bool()>& keepGoing);

struct Word
{
    juce::String text;
    double start = 0.0, end = 0.0; // Seconds into the sound.
};

struct Line
{
    juce::String text;
    double start = 0.0, end = 0.0;
};

struct Options
{
    juce::String language;      // "en", "fr"... or "French (fr)" (empty: told by the sound).
    int maximumWords = 7;       // A line breaks before it would have more words.
    double maximumSeconds = 6.0; // And before it would last longer.
    double gapSeconds = 0.7;    // A silence this long between two words starts a line.
    double holdSeconds = 0.35;  // A line stays this long after its last word (never into the next line).
};

// Timed words into lines: a new line at a long silence, after a sentence's
// end, and before a line would have too many words or last too long. Words come in
// order; ones with no text are passed over, and times are kept in order.
std::vector<Line> linesFromWords(const std::vector<Word>& words, const Options& options);

// Where a clip plays part of a sound on the timeline: from `start` to `end`,
// beginning `in` seconds into the sound, at `speed`.
struct ClipPlacement
{
    double start = 0.0, end = 0.0, in = 0.0, speed = 1.0;
};
// The sound's words that the clip plays, at their times on the timeline
// (trimmed to the clip's bounds), in order.
std::vector<Word> wordsInClip(const std::vector<Word>& words, const ClipPlacement& clip);
// Lines into tracks so that none overlaps another on its track: each line
// goes on the first track with room, in order of start. One track when no
// lines overlap (as from one clip, or clips side by side).
std::vector<std::vector<Line>> intoTracks(std::vector<Line> lines);

// As SubRip text (.srt), for other apps.
juce::String toSubRip(const std::vector<Line>& lines);

struct Result
{
    std::vector<Word> words;
    juce::String error; // Why there are none (in words for the user), or empty.
};

// Whether this computer can listen (`why` when it cannot).
bool available(juce::String& why);
// The languages it can listen in, as "English (en)".
juce::StringArray languages();
// Where the model is looked for (the first that exists is used).
juce::Array<juce::File> modelLocations();
// Listens to `audio` (a sound file JUCE or the system reads: WAV, AIFF, MP3,
// FLAC, M4A...). A background thread. `keepGoing` false stops it.
Result transcribe(const juce::File& audio, const Options& options, const std::function<bool()>& keepGoing);
}
