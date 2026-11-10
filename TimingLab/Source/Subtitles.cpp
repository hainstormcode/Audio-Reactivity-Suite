#include "Subtitles.h"

namespace Subtitles
{
std::vector<Line> linesFromWords(const std::vector<Word>& words, const Options& options)
{
    std::vector<Line> lines;
    const int maximumCharacters = juce::jmax(8, options.maximumCharacters);
    const double maximumSeconds = juce::jmax(1.0, options.maximumSeconds);
    Line line;
    bool open = false, sentenceEnded = false;
    double lastEnd = 0.0;
    const auto close = [&]
    {
        if (open && line.text.isNotEmpty()) lines.push_back(line);
        line = {};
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
                     || line.text.length() + 1 + text.length() > maximumCharacters || end - line.start > maximumSeconds))
            close();
        if (!open)
        {
            open = true;
            line.start = start;
            line.text = text;
        }
        else
            line.text << " " << text;
        line.end = end;
        lastEnd = end;
        sentenceEnded = text.endsWithChar('.') || text.endsWithChar('?') || text.endsWithChar('!');
    }
    close();
    // Each line holds a moment after its last word, never into the next line.
    for (size_t i = 0; i < lines.size(); ++i)
    {
        double end = lines[i].end + juce::jmax(0.0, options.holdSeconds);
        if (i + 1 < lines.size()) end = juce::jmin(end, lines[i + 1].start);
        lines[i].end = juce::jmax(lines[i].start + 0.05, end);
    }
    return lines;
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

#if ! JUCE_MAC
bool available(juce::String& why)
{
    why = "Automatic subtitles need the Mac's speech recogniser: this version cannot listen on Windows yet.";
    return false;
}

juce::StringArray languages() { return {}; }

Result transcribe(const juce::File&, const Options&, const std::function<bool()>&)
{
    Result result;
    available(result.error);
    return result;
}
#endif
}
