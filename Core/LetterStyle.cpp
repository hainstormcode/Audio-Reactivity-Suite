#include "LetterStyle.h"
#include "LyricText.h"
#include "MaterialMath.h"
#include <cmath>

using MaterialMath::hash;
using MaterialMath::smooth;

namespace LetterStyle
{
namespace
{
constexpr float pi = juce::MathConstants<float>::pi;

bool isVowel(juce::juce_wchar c)
{
    return juce::String("aeiouyAEIOUY").containsChar(c);
}

// Beat position for reshuffling; 120 BPM on song time without host tempo.
double beatOf(const LyricRenderContext& c)
{
    return c.beatValid ? c.beat : c.timelineTime * 2.0;
}

juce::juce_wchar randomCharacter(float pick, float symbolPick, float symbols, bool upper)
{
    static const juce::String letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const juce::String marks = "0123456789#$%&@*+=?!<>/";
    if (symbolPick < symbols)
        return marks[juce::jlimit(0, marks.length() - 1, (int)(pick * (float)marks.length()))];
    const auto c = letters[juce::jlimit(0, letters.length() - 1, (int)(pick * (float)letters.length()))];
    return upper ? c : juce::CharacterFunctions::toLowerCase(c);
}

// Melisma: when word `index` of `count` is reached, in seconds into the cue.
// No speech recognition: the last word (the held one) is reached 55% of the
// way through the line and earlier words arrive evenly before it. Without a
// known cue length, about a third of a second a word.
float wordArrival(const LyricRenderContext& c, int index, int count)
{
    const float span = c.duration > 0.0 ? (float)c.duration : 0.35f * (float)count + 1.5f;
    const float held = 0.55f * span;
    if (count <= 1) return held;
    return held * (float)juce::jlimit(0, count - 1, index) / (float)(count - 1);
}

// Melisma: how wide the held letters are at this moment (1 = unstretched),
// for a word reached `arrival` seconds into the cue.
float heldStretch(const CreativeEffects& e, const LyricRenderContext& c, float arrival)
{
    if (e.melAmount <= 0.0f || !c.timed) return 1.0f;
    const float elapsed = (float)c.elapsed;
    const float start = arrival + e.melOnset;
    const float held = elapsed - start;
    if (held <= 0.0f) return 1.0f;
    const float span = c.duration > 0.0 ? juce::jmax(0.25f, (float)c.duration - start) : 2.0f;
    float amount = (e.melStretch - 1.0f) * e.melAmount * smooth(0.0f, 1.0f, held / span);
    if (c.duration > 0.0 && e.melRelease > 0.0f)
    {
        // Snap back over the last moments of the line, with a little overshoot.
        const float window = 0.08f + 0.3f * e.melRelease;
        const float r = juce::jlimit(0.0f, 1.0f, (elapsed - ((float)c.duration - window)) / window);
        amount = amount * (1.0f - smooth(0.0f, 1.0f, r)) - std::sin(r * pi) * 0.18f * e.melRelease;
    }
    return juce::jmax(0.6f, 1.0f + amount);
}

struct Letter { juce::juce_wchar character; float left, width; bool space; int word; };

// One entry per character of the line. Glyphs are used when they match the
// characters one to one; ligatures ("fl", "fi") draw two characters as one
// glyph, so such lines are measured character by character instead (drawing
// the ligature's first character alone lost the second: "floor" -> "foor").
std::vector<Letter> lettersOf(juce::GlyphArrangement& arrangement, const juce::Font& font, const juce::String& line)
{
    std::vector<Letter> letters;
    int word = 0;
    const auto add = [&](juce::juce_wchar character, float left, float width)
    {
        const bool space = juce::CharacterFunctions::isWhitespace(character);
        if (space && !letters.empty() && !letters.back().space) ++word;
        letters.push_back({ character, left, width, space, word });
    };
    bool oneToOne = arrangement.getNumGlyphs() == line.length();
    for (int i = 0; oneToOne && i < arrangement.getNumGlyphs(); ++i)
        oneToOne = arrangement.getGlyph(i).getCharacter() == line[i];
    if (oneToOne)
    {
        for (int i = 0; i < arrangement.getNumGlyphs(); ++i)
        {
            const auto& glyph = arrangement.getGlyph(i);
            add(glyph.getCharacter(), glyph.getLeft(), glyph.getRight() - glyph.getLeft());
        }
        return letters;
    }
    float left = 0.0f;
    for (int i = 0; i < line.length(); ++i)
    {
        const float right = juce::GlyphArrangement::getStringWidth(font, line.substring(0, i + 1));
        add(line[i], left, juce::jmax(0.0f, right - left));
        left = right;
    }
    return letters;
}

// --- Melisma: which letters hold the note, and how wide they are.
std::vector<float> stretchOf(const std::vector<Letter>& letters, float fontHeight,
                             const Frame& frame, bool lastWord)
{
    const auto& e = frame.params.effects;
    const auto& c = frame.context;
    const int count = (int)letters.size();
    std::vector<float> stretch((size_t)count, 1.0f);
    if (letters.empty()) return stretch;
    const int lastWordIndex = letters.back().space ? letters.back().word - 1 : letters.back().word;
    const int cueWords = frame.cueWords > 0 ? frame.cueWords : frame.wordOffset + lastWordIndex + 1;
    if (e.melAmount > 0.0f && c.timed)
    {
        const int target = (int)std::lround(e.melTarget);
        const bool everyWord = e.melWord >= 0.5f;
        // Words marked Hold in the script are the held words, wherever they are.
        bool marked = false;
        for (int w = 0; w <= lastWordIndex && !marked; ++w)
            marked = wordMark(c.marks, frame.wordOffset + w) == 'h';
        for (int w = 0; w <= lastWordIndex; ++w)
        {
            if (marked) { if (wordMark(c.marks, frame.wordOffset + w) != 'h') continue; }
            else if (!everyWord && (!lastWord || w != lastWordIndex)) continue;
            // The held word only stretches once the singer gets to it.
            const float held = heldStretch(e, c, wordArrival(c, frame.wordOffset + w, cueWords));
            if (held == 1.0f) continue;
            std::vector<int> members, vowels;
            for (int i = 0; i < count; ++i)
                if (!letters[(size_t)i].space && letters[(size_t)i].word == w)
                {
                    members.push_back(i);
                    if (isVowel(letters[(size_t)i].character)) vowels.push_back(i);
                }
            if (members.empty()) continue;
            std::vector<int> chosen;
            if (target == 0) chosen = { vowels.empty() ? members.back() : vowels.back() };
            else if (target == 1) chosen = vowels.empty() ? std::vector<int> { members.back() } : vowels;
            else if (target == 2) chosen = members;
            else chosen = { members.back() };
            // Spread the stretch so a whole word does not get absurdly wide.
            const float share = target == 2 ? 1.6f / (float)chosen.size()
                              : target == 1 ? 1.0f / std::sqrt((float)chosen.size()) : 1.0f;
            // Measured against a typical letter width, so a thin 'i' holds as
            // visibly as a wide 'o'.
            for (int i : chosen)
            {
                const float width = juce::jmax(0.001f, letters[(size_t)i].width);
                const float added = (held - 1.0f) * share * juce::jmax(width, fontHeight * 0.5f);
                stretch[(size_t)i] = juce::jmax(0.6f, (width + added) / width);
            }
        }
    }
    return stretch;
}
}

int wordsIn(const juce::String& text)
{
    auto words = juce::StringArray::fromTokens(text, " \t\r\n", "");
    words.removeEmptyStrings();
    return words.size();
}

bool active(const LookParams& params, const LyricRenderContext& context)
{
    const auto& e = params.effects;
    return e.melAmount > 0.0f || e.decAmount > 0.0f || e.ranChaos > 0.0f || e.livAmount > 0.0f
        || context.marks.isNotEmpty() || context.previousMarks.isNotEmpty();
}

bool reshapes(const LookParams& params, const LyricRenderContext& context)
{
    const auto& e = params.effects;
    return e.melAmount > 0.0f || e.decAmount > 0.0f || e.ranChaos > 0.0f
        || context.marks.isNotEmpty() || context.previousMarks.isNotEmpty();
}

float heldExtraWidth(const juce::String& line, const juce::Font& font, const Frame& frame, bool lastWord)
{
    const bool holding = frame.params.effects.melAmount > 0.0f && frame.context.timed;
    if (!holding && frame.context.marks.isEmpty()) return 0.0f;
    juce::GlyphArrangement arrangement;
    arrangement.addLineOfText(font, line, 0.0f, 0.0f);
    const auto letters = lettersOf(arrangement, font, line);
    const auto stretch = stretchOf(letters, font.getHeight(), frame, lastWord);
    float extra = 0.0f;
    for (size_t i = 0; i < letters.size(); ++i)
    {
        const float emphasis = wordMark(frame.context.marks, frame.wordOffset + letters[i].word) == 'e'
                             ? frame.params.effects.emphSize : 1.0f;
        extra += letters[i].width * (stretch[i] * emphasis - 1.0f);
    }
    return extra;
}

void drawLine(juce::Graphics& g, const juce::String& line, const juce::Font& font,
              juce::Rectangle<float> box, const juce::AffineTransform& toImage,
              juce::Colour colour, const Frame& frame, int seed, bool lastWord,
              std::vector<LetterShape>* shapes, juce::Graphics* matte)
{
    const auto& p = frame.params;
    const auto& e = p.effects;
    const auto& c = frame.context;
    juce::GlyphArrangement arrangement;
    arrangement.addLineOfText(font, line, 0.0f, 0.0f);
    const auto letters = lettersOf(arrangement, font, line);
    const int count = (int)letters.size();
    if (count == 0) return;

    const float fontHeight = font.getHeight();
    const float ascent = font.getAscent();
    const float baseline = box.getY() + (box.getHeight() - fontHeight) * 0.5f + ascent;
    const float elapsed = (float)c.elapsed;
    const int cue = c.cueIndex;
    const auto stretch = stretchOf(letters, fontHeight, frame, lastWord);
    // Script word marks: emphasised words grow, hidden ones keep their space.
    std::vector<float> emphasis((size_t)count, 1.0f);
    std::vector<bool> hidden((size_t)count, false);
    for (int i = 0; i < count; ++i)
    {
        const auto flag = wordMark(c.marks, frame.wordOffset + letters[(size_t)i].word);
        if (flag == 'e' && !letters[(size_t)i].space) emphasis[(size_t)i] = e.emphSize;
        hidden[(size_t)i] = flag == 'x';
    }

    // Letter cells after stretching, re-centred like drawText.
    std::vector<float> cellLeft((size_t)count);
    float extra = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        cellLeft[(size_t)i] = letters[(size_t)i].left + extra;
        extra += letters[(size_t)i].width * (stretch[(size_t)i] * emphasis[(size_t)i] - 1.0f);
    }
    const float lineLeft = letters.front().left;
    const float lineRight = letters.back().left + letters.back().width + extra;
    const float shift = box.getCentreX() - (lineLeft + lineRight) * 0.5f;

    // --- Ransom & Chaos: reshuffle key and font pool.
    const int shuffleMode = (int)std::lround(e.ranShuffle);
    const double beat = beatOf(c);
    const int shuffle = shuffleMode == 1 ? (int)std::floor(beat / 4.0)
                      : shuffleMode == 2 ? (int)std::floor(beat)
                      : shuffleMode == 3 ? (int)std::floor(beat * 2.0) : 0;
    static constexpr int fontOrder[] { 4, 5, 1, 2, 3, 0 };
    const int builtIns = 1 + juce::roundToInt(e.ranFonts * 5.0f);
    const int pool = builtIns + (p.customFont != nullptr ? 1 : 0);

    // --- Decode order.
    const int order = (int)std::lround(e.decOrder);

    for (int i = 0; i < count; ++i)
    {
        const auto& letter = letters[(size_t)i];
        if (letter.space) continue;
        const int letterSeed = seed * 131 + i;
        juce::juce_wchar character = letter.character;
        juce::Font letterFont = font;
        float scale = 1.0f, scaleY = 1.0f, lift = 0.0f, angle = 0.0f;
        bool scrap = false, knockout = false;
        float scrapShade = 0.0f;

        if (e.ranChaos > 0.0f && hash(letterSeed, cue * 7 + shuffle * 131 + 1) < e.ranChaos)
        {
            const int key = cue * 7 + shuffle * 131;
            const int pick = juce::jlimit(0, pool - 1, (int)(hash(letterSeed, key + 2) * (float)pool));
            auto fontParams = p;
            fontParams.fontChoice = pick < builtIns ? fontOrder[pick] : 6;
            scale = 1.0f + (hash(letterSeed, key + 3) - 0.5f) * 1.1f * e.ranSize;
            lift = (hash(letterSeed, key + 4) - 0.5f) * 0.35f * fontHeight * e.ranBaseline;
            angle = (hash(letterSeed, key + 5) - 0.5f) * 0.55f * e.ranTilt;
            letterFont = LyricText::createFont(fontParams, fontHeight);
            if (hash(letterSeed, key + 6) < e.ranCase)
                character = juce::CharacterFunctions::isUpperCase(character)
                    ? juce::CharacterFunctions::toLowerCase(character)
                    : juce::CharacterFunctions::toUpperCase(character);
            scrap = hash(letterSeed, key + 7) < e.ranScraps;
            knockout = scrap && hash(letterSeed, key + 8) < e.ranKnockout;
            scrapShade = 0.16f + hash(letterSeed, key + 9) * 0.22f;
        }

        bool decoding = false;
        bool decodes = false;
        float flipPhase = 0.0f;
        juce::juce_wchar nextCharacter = character;
        if (e.decAmount > 0.0f && c.timed && hash(letterSeed, cue * 13 + 21) < e.decAmount)
        {
            decodes = true;
            const float position = count > 1 ? (float)i / (float)(count - 1) : 0.0f;
            const float rank = order == 1 ? 1.0f - position
                             : order == 2 ? std::abs(position - 0.5f) * 2.0f
                             : order == 3 ? hash(letterSeed, cue * 13 + 22) : position;
            const float settle = e.decTime * ((1.0f - e.decStagger) + e.decStagger * rank);
            if (elapsed < settle)
            {
                decoding = true;
                const float flips = elapsed * e.decRate;
                const int flip = (int)std::floor(flips);
                flipPhase = flips - (float)flip;
                const bool upper = juce::CharacterFunctions::isUpperCase(letter.character);
                const auto randomAt = [&](int f)
                {
                    return randomCharacter(hash(letterSeed * 31 + f, cue + 23), hash(letterSeed * 17 + f, cue + 24),
                                           e.decSymbols, upper);
                };
                character = randomAt(flip);
                nextCharacter = randomAt(flip + 1);
            }
        }

        // Melisma vibrato on held letters.
        const float held = stretch[(size_t)i];
        if (held > 1.001f && e.melVibrato > 0.0f)
        {
            const float wobble = std::sin(2.0f * pi * 5.5f * elapsed + (float)i * 1.7f);
            lift += wobble * e.melVibrato * fontHeight * 0.035f * (0.6f + frame.treble);
            scaleY *= 1.0f + 0.05f * e.melVibrato * std::sin(2.0f * pi * 6.1f * elapsed + (float)i);
        }

        const float emphasised = emphasis[(size_t)i];
        scale *= emphasised;
        const float cellWidth = letter.width * held * emphasised;
        const float centreX = cellLeft[(size_t)i] + shift + cellWidth * 0.5f;
        if (hidden[(size_t)i]) continue;
        const auto placement = [&](float widthScale)
        {
            return juce::AffineTransform::scale(widthScale * scale, scaleY * scale)
                       .rotated(angle).translated(centreX, baseline + lift).followedBy(toImage);
        };
        // With a matte layer, paper (scraps, split-flap tiles) is drawn there,
        // away from the lyric light's glow; knockout letters are cut from it.
        juce::Graphics& paperG = matte != nullptr ? *matte : g;
        juce::Graphics& letterG = knockout && matte != nullptr ? *matte : g;
        const auto drawCharacter = [&](juce::juce_wchar ch, juce::Colour ink, float widthScale, float offsetY)
        {
            const juce::Graphics::ScopedSaveState save(letterG);
            letterG.addTransform(placement(widthScale));
            letterG.setFont(letterFont);
            letterG.setColour(ink);
            letterG.drawSingleLineText(juce::String::charToString(ch), 0, juce::roundToInt(offsetY),
                                 juce::Justification::horizontallyCentred);
        };
        const juce::Rectangle<float> cell(-letter.width * 0.58f, -ascent * 1.02f, letter.width * 1.16f, fontHeight * 1.04f);

        // Ransom scrap behind the letter.
        if (scrap)
        {
            const juce::Graphics::ScopedSaveState save(paperG);
            paperG.addTransform(placement(held));
            juce::Path paper;
            const auto jitter = [&](int k) { return (hash(letterSeed, 300 + k) - 0.5f) * 0.14f * fontHeight; };
            paper.startNewSubPath(cell.getX() + jitter(0), cell.getY() + jitter(1));
            paper.lineTo(cell.getRight() + jitter(2), cell.getY() + jitter(3));
            paper.lineTo(cell.getRight() + jitter(4), cell.getBottom() + jitter(5));
            paper.lineTo(cell.getX() + jitter(6), cell.getBottom() + jitter(7));
            paper.closeSubPath();
            paperG.setColour(knockout ? colour.withMultipliedAlpha(0.95f) : colour.withMultipliedAlpha(scrapShade));
            paperG.fillPath(paper);
        }

        // Decode split-flap tile, folding while it flips.
        if (decodes && e.decFlap > 0.0f)
        {
            const juce::Graphics::ScopedSaveState save(paperG);
            paperG.addTransform(placement(held));
            paperG.setColour(colour.withMultipliedAlpha(0.2f * e.decFlap));
            paperG.fillRoundedRectangle(cell, fontHeight * 0.06f);
            paperG.setColour(juce::Colours::black.withAlpha(0.8f * e.decFlap));
            paperG.fillRect(cell.getX(), cell.getCentreY() - fontHeight * 0.012f, cell.getWidth(), fontHeight * 0.024f);
            if (decoding) scaleY *= 1.0f - e.decFlap * 0.85f * std::sin(pi * flipPhase);
        }

        // Melisma: a held letter widens a little, then repeats across its
        // cell like a written-out held note ("niiiight"). Vibrato ripples
        // through the copies.
        const float widen = juce::jmin(held, 1.4f);
        const int copies = held > 1.05f ? juce::jmax(1, juce::roundToInt(held / widen)) : 1;
        const auto drawHeld = [&](juce::Colour ink)
        {
            const float span = letter.width * held;
            if (copies <= 1) { drawCharacter(character, ink, held, 0.0f); return; }
            const float step = span / (float)copies;
            for (int k = 0; k < copies; ++k)
            {
                const float x = -span * 0.5f + step * ((float)k + 0.5f);
                const float ripple = std::sin(2.0f * pi * 5.5f * elapsed - (float)k * 0.9f) * e.melVibrato * fontHeight * 0.03f;
                const juce::Graphics::ScopedSaveState save(letterG);
                letterG.addTransform(juce::AffineTransform::scale(widen * scale, scaleY * scale)
                                   .translated(x * scale, ripple).rotated(angle)
                                   .translated(centreX, baseline + lift).followedBy(toImage));
                letterG.setFont(letterFont);
                letterG.setColour(ink);
                letterG.drawSingleLineText(juce::String::charToString(character), 0, 0, juce::Justification::horizontallyCentred);
            }
        };

        const auto ink = knockout ? juce::Colours::black
                       : emphasised > 1.0f ? colour.withMultipliedAlpha(1.0f + e.emphBright) : colour;
        if (decoding && e.decReel > 0.0f)
        {
            // Reel: the strip rolls up through the letter cell.
            const juce::Graphics::ScopedSaveState save(letterG);
            letterG.addTransform(placement(held));
            letterG.reduceClipRegion(cell.toNearestInt());
            const int roll = juce::roundToInt(flipPhase * fontHeight * e.decReel);
            letterG.setFont(letterFont);
            letterG.setColour(ink);
            letterG.drawSingleLineText(juce::String::charToString(character), 0, roll, juce::Justification::horizontallyCentred);
            letterG.drawSingleLineText(juce::String::charToString(nextCharacter), 0, roll - juce::roundToInt(fontHeight),
                                 juce::Justification::horizontallyCentred);
        }
        else
            drawHeld(ink);

        if (shapes != nullptr)
        {
            juce::GlyphArrangement single;
            single.addLineOfText(letterFont, juce::String::charToString(character), 0.0f, 0.0f);
            juce::Path outline;
            single.createPath(outline);
            const float half = single.getNumGlyphs() > 0 ? single.getGlyph(0).getRight() * 0.5f : 0.0f;
            outline.applyTransform(juce::AffineTransform::translation(-half, 0.0f).followedBy(placement(held)));
            // Vines scale with the letter as drawn (posed and paper words are
            // often smaller than the line's font).
            const float imageScale = std::sqrt(std::abs(toImage.mat00 * toImage.mat11 - toImage.mat01 * toImage.mat10));
            shapes->push_back({ outline, outline.getBounds(), letterSeed + cue * 977, fontHeight * scale * imageScale });
        }
    }
}

void drawGrowth(juce::Graphics& g, const std::vector<LetterShape>& shapes, float fontHeight,
                float alpha, const Frame& frame)
{
    const auto& e = frame.params.effects;
    const auto& c = frame.context;
    if (e.livAmount <= 0.0f || shapes.empty()) return;
    const float elapsed = (float)c.elapsed;
    float growth = c.timed ? smooth(0.0f, 1.0f, elapsed / e.livTime) : 1.0f;
    float droop = 0.0f;
    if (c.timed && c.duration > 0.0 && e.livWilt > 0.0f)
    {
        const float window = 0.2f + 1.0f * e.livWilt;
        const float w = juce::jlimit(0.0f, 1.0f, (elapsed - ((float)c.duration - window)) / window);
        growth *= 1.0f - w * e.livWilt * 0.85f;
        droop = w * e.livWilt;
    }
    // How far the growing has got in time (flowers open at its end, and
    // close as the tendrils wilt), whatever the Growth amount.
    const float grownInTime = growth;
    growth *= e.livAmount;
    if (growth <= 0.0f) return;

    const auto vineColour = juce::Colours::white.interpolatedWith(
        juce::Colour::fromHSV(e.livHue / 360.0f, 0.75f, 1.0f, 1.0f), e.livColour).withAlpha(alpha);
    const auto leafColour = juce::Colours::white.interpolatedWith(
        juce::Colour::fromHSV(std::fmod(e.livHue + 15.0f, 360.0f) / 360.0f, 0.65f, 0.9f, 1.0f), e.livColour).withAlpha(alpha);
    float letterHeight = fontHeight; // Per shape, below.
    float segment = 0.0f, thickness = 0.0f;
    constexpr int segments = 12;

    // Bass tremble: each tendril shivers sideways, more towards its tip. A
    // fast, deterministic oscillation (seeking renders the same frame).
    const float tremble = e.livTremble * juce::jlimit(0.0f, 1.0f, frame.bass * 1.4f);

    // A tiny flower seen from the side, in its own colour, facing the way
    // its tendril grows: a green calyx, then a fan of petals opening into a
    // rough semicircle, the orange centre peeking between the front ones.
    // It opens (grows and fans out) as `open` goes 0 -> 1.
    const auto drawFlower = [&](juce::Point<float> base, float heading, int seed, float open)
    {
        // (Blending out of Living Letters, the flower also shrinks as its
        // petals fall: see `fade` below.)
        const float r = letterHeight * 0.034f * e.livFlowerSize * (0.75f + 0.5f * hash(seed, 310)) * open
                      * (0.4f + 0.6f * juce::jlimit(0.0f, 1.0f, e.livFade));
        if (r < 0.3f) return;
        // Any colour but the vines' green: blue, purple, pink, red, orange, yellow.
        const float hue = std::fmod(0.55f + 0.6f * hash(seed, 320), 1.0f), saturation = 0.45f + 0.35f * hash(seed, 330);
        const auto back = juce::Colour::fromHSV(hue, juce::jmin(1.0f, saturation + 0.1f), 0.82f, 1.0f).withMultipliedAlpha(alpha);
        const auto front = juce::Colour::fromHSV(hue, saturation, 1.0f, 1.0f).withMultipliedAlpha(alpha);
        // Local frame: the stem comes in from below, the flower opens upwards (-y).
        const auto toTip = juce::AffineTransform::rotation(heading + pi * 0.5f).translated(base);
        const float spread = 0.55f + 0.45f * open; // Petals fan out as it opens.
        // Blending out of Living Letters, the petals fall off one by one (in
        // a random order per flower), tumbling down and fading; the centre
        // and calyx go last.
        const float fade = juce::jlimit(0.0f, 1.0f, e.livFade);
        std::array<float, 9> detach {};
        if (fade < 1.0f)
        {
            std::array<int, 9> order {};
            for (int k = 0; k < 9; ++k) order[(size_t)k] = k;
            std::sort(order.begin(), order.end(), [&](int x, int y) { return hash(seed, 400 + x) < hash(seed, 400 + y); });
            for (int rank = 0; rank < 9; ++rank) detach[(size_t)order[(size_t)rank]] = 0.95f - 0.7f * (float)rank / 8.0f;
        }
        const auto petal = [&](int index, float degrees, float distance, float width, float length, juce::Colour colour)
        {
            const float fall = fade >= 1.0f ? 0.0f : juce::jlimit(0.0f, 1.0f, (detach[(size_t)index] - fade) / 0.18f);
            if (fall >= 1.0f) return;
            const float a = juce::degreesToRadians(degrees) * spread;
            juce::Path shape;
            shape.addEllipse(-width * r * 0.5f, -length * r * 0.5f, width * r, length * r);
            const juce::Point<float> centre(std::sin(a) * distance * r, -0.2f * r - std::cos(a) * distance * r);
            const float spin = (hash(seed, 420 + index) - 0.5f) * 5.0f * fall;
            const auto drop = juce::AffineTransform::translation((hash(seed, 440 + index) - 0.5f) * r * 3.0f * fall,
                                                                 fall * fall * r * 10.0f);
            g.setColour(colour.withMultipliedAlpha(1.0f - fall));
            g.fillPath(shape, juce::AffineTransform::rotation(a + spin).translated(centre).followedBy(toTip).followedBy(drop));
        };
        const float core = fade >= 1.0f ? 1.0f : smooth(0.05f, 0.22f, fade);
        if (core <= 0.0f) return;
        const auto coreScale = juce::AffineTransform::scale(core).followedBy(toTip);
        juce::Path calyx;
        calyx.addEllipse(-0.28f * r, -0.3f * r, 0.56f * r, 0.36f * r);
        g.setColour(leafColour.withMultipliedAlpha(core));
        g.fillPath(calyx, coreScale);
        int index = 0;
        for (const float degrees : { -64.0f, -32.0f, 0.0f, 32.0f, 64.0f })
            petal(index++, degrees, 0.5f, 0.58f, 1.0f, back);
        juce::Path centre;
        centre.addEllipse(-0.2f * r, -0.95f * r, 0.4f * r, 0.22f * r);
        g.setColour(juce::Colour::fromHSV(0.1f, 0.85f, 1.0f, 1.0f).withMultipliedAlpha(alpha * core));
        g.fillPath(centre, coreScale);
        for (const float degrees : { -48.0f, -16.0f, 16.0f, 48.0f })
            petal(index++, degrees, 0.34f, 0.5f, 0.82f, front);
    };

    // One tendril: a curling polyline revealed by growth, with leaves, forks
    // and, once fully grown, sometimes a tiny flower at its tip.
    std::function<void(juce::Point<float>, float, int, float, int)> grow;
    grow = [&](juce::Point<float> point, float heading, int seed, float visible, int depth)
    {
        juce::Point<float> tip = point;
        juce::Point<float> shiver;
        for (int k = 0; k < segments && visible > 0.0f; ++k)
        {
            const float part = juce::jmin(1.0f, visible);
            heading += e.livCurl * 0.55f * std::sin((float)k * 0.9f + hash(seed, 1) * 6.28f)
                     + (hash(seed, 10 + k) - 0.5f) * 0.3f;
            // Wilting pulls the heading toward the ground.
            heading += droop * 0.35f * (std::cos(heading) > 0.0f ? 1.0f : -1.0f);
            const juce::Point<float> next = tip + juce::Point<float>(std::cos(heading), std::sin(heading)) * segment * part;
            const float width = thickness * (1.0f - (float)k / (float)segments) * (depth == 0 ? 1.0f : 0.7f) + 0.6f;
            // The drawn line trembles; the growth path itself stays put.
            const juce::Point<float> offset = tremble <= 0.0f ? juce::Point<float>()
                : juce::Point<float>(-std::sin(heading), std::cos(heading))
                      * (std::sin(2.0f * pi * 17.0f * elapsed + hash(seed, 2) * 6.28f - (float)k * 0.7f)
                         * tremble * letterHeight * 0.012f * (float)(k + 1) / (float)segments);
            g.setColour(vineColour);
            g.drawLine({ tip + shiver, next + offset }, width);
            shiver = offset;
            if ((k % 2 == 1) && hash(seed, 40 + k) < e.livLeaves)
            {
                // A leaf grows with its stretch of the tendril (and shrinks
                // with it when the tendril draws back): it never pops.
                const float side = hash(seed, 60 + k) < 0.5f ? -1.0f : 1.0f;
                const float size = letterHeight * 0.035f * (0.6f + hash(seed, 80 + k)) * part;
                juce::Path leaf;
                leaf.addEllipse(-size, -size * 0.4f, size * 2.0f, size * 0.8f);
                leaf.applyTransform(juce::AffineTransform::rotation(heading + side * 0.9f)
                                        .translated(next + juce::Point<float>(std::cos(heading + side * 1.57f),
                                                                              std::sin(heading + side * 1.57f)) * size));
                g.setColour(leafColour);
                g.fillPath(leaf);
            }
            if (depth == 0 && part >= 1.0f && hash(seed, 100 + k) < e.livBranch * 0.3f)
                grow(next, heading + (hash(seed, 120 + k) < 0.5f ? -0.9f : 0.9f), seed * 7 + k,
                     (visible - 1.0f) * 0.5f, 1);
            tip = next;
            visible -= 1.0f;
        }
        // Flowers only on main tendrils that have finished growing: they open
        // over the last stretch of growth (and close again as it wilts).
        if (depth == 0 && e.livFlowers > 0.0f && hash(seed, 300) < e.livFlowers)
            drawFlower(tip + shiver, heading, seed, smooth(0.88f, 1.0f, grownInTime));
    };

    for (const auto& shape : shapes)
    {
        letterHeight = shape.size > 0.0f ? shape.size : fontHeight;
        segment = letterHeight * (0.035f + 0.08f * e.livReach);
        thickness = letterHeight * 0.022f;
        const float wanted = e.livTendrils * 3.0f;
        const float length = shape.outline.getLength();
        if (length <= 0.0f) continue;
        for (int t = 0; t < 3; ++t)
        {
            // Progressive: raising Tendrils adds sprouts one at a time.
            if ((float)t + hash(shape.seed, 200 + t) >= wanted) continue;
            const auto point = shape.outline.getPointAlongPath(hash(shape.seed, 210 + t) * length);
            auto away = point - shape.bounds.getCentre();
            const float heading = std::atan2(away.y, away.x) + (hash(shape.seed, 220 + t) - 0.5f) * 1.2f;
            grow(point, heading, shape.seed * 3 + t, growth * (float)segments, 0);
        }
    }
}
}
