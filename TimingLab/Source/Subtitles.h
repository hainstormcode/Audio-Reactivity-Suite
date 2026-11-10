#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

// Automatic subtitles: the words heard in a sound (the song, or a clip's own
// sound), with when each is said, made into timed lines for a lyric track.
//
// The listening is the computer's own speech recogniser, on the computer
// (nothing is sent anywhere): the Speech framework on the Mac
// (SubtitlesMac.mm), which asks the user's leave the first time. Windows has
// no recogniser the app may use on a file yet: `available` says so there.
// The line-making (linesFromWords) is the app's own and the same everywhere.
namespace Subtitles
{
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
    juce::String language;      // "en-US", "fr-FR"... (empty: the system's language).
    int maximumCharacters = 36; // A line breaks before it would be longer.
    double maximumSeconds = 6.0; // And before it would last longer.
    double gapSeconds = 0.7;    // A silence this long between two words starts a line.
    double holdSeconds = 0.35;  // A line stays this long after its last word (never into the next line).
};

// Timed words into lines: a new line at a long silence, after a sentence's
// end, and before a line would be too long or last too long. Words come in
// order; ones with no text are passed over, and times are kept in order.
std::vector<Line> linesFromWords(const std::vector<Word>& words, const Options& options);

// As SubRip text (.srt), for other apps.
juce::String toSubRip(const std::vector<Line>& lines);

struct Result
{
    std::vector<Word> words;
    juce::String error; // Why there are none (in words for the user), or empty.
};

// Whether this computer can listen (`why` when it cannot).
bool available(juce::String& why);
// The languages it can listen in on this computer, as locale codes ("en-US").
juce::StringArray languages();
// Listens to `audio` (a sound file the system reads: WAV, M4A, MP3...). A
// background thread: it waits for the recogniser (and, the first time, for
// the user's answer to the system's question). `keepGoing` false stops it.
Result transcribe(const juce::File& audio, const Options& options, const std::function<bool()>& keepGoing);
}
