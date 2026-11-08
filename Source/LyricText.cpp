#include "LyricText.h"
#include "FontLibrary.h"
#include "MaterialGlyphField.h"

// Fonts and every way the lyric is laid out as light on the frame: plain
// centred lines, letter effects, and words posed on the Cut-Paper stage.
namespace LyricText
{
namespace
{
juce::String getFontName(int fontChoice)
{
    const juce::String fonts[] = {
        juce::Font::getDefaultSansSerifFontName(),
        "Courier",
        "American Typewriter",
        "Monaco",
        "Impact",
        "Georgia"
    };
    int idx = std::clamp(fontChoice, 0, 5);
    return fonts[idx];
}

juce::Font getCustomFont(const CustomFontState& state, float fontSize)
{
    if (state.typeface != nullptr)
        return juce::Font(juce::FontOptions(state.typeface).withHeight(fontSize));
    return juce::Font(juce::FontOptions(fontSize));
}
}

std::shared_ptr<const CustomFontState> loadCustomFont(const juce::File& file)
{
    auto state = std::make_shared<CustomFontState>();
    state->file = file;
    state->key = file.getFullPathName() + ":"
               + juce::String(file.getLastModificationTime().toMilliseconds());
    // A project names its font by path: whatever is at that path is only
    // read if it has the size of a font file (the largest collections, CJK
    // families in one file, are under 200 MB), and only used if all of it
    // was read.
    constexpr juce::int64 maximumFontBytes = 256 * 1024 * 1024;
    juce::FileInputStream stream(file);
    const auto size = stream.openedOk() ? stream.getTotalLength() : 0;
    if (size > 0 && size <= maximumFontBytes)
    {
        juce::HeapBlock<char> data;
        data.malloc((size_t)size);
        if (data.get() != nullptr && stream.read(data.get(), (int)size) == (int)size)
            state->typeface = juce::Typeface::createSystemTypefaceFor(data.get(), (size_t)size);
    }
    return state;
}

juce::Font createFont(const LookParams& params, float fontSize)
{
    const auto& custom = params.fontChoice == FontLibrary::customChoice ? params.customFont : nullptr;
    const auto bundled = FontLibrary::bundledTypeface(params.fontChoice);
    auto font = custom != nullptr ? getCustomFont(*custom, fontSize)
              : bundled != nullptr ? juce::Font(juce::FontOptions(bundled).withHeight(fontSize))
              : juce::Font(juce::FontOptions(getFontName(params.fontChoice), fontSize, juce::Font::plain));
    font.setHorizontalScale(1.0f + params.tracking * 0.005f);
    return font;
}

juce::Image renderToImage(const juce::String& text, int width, int height,
                                             const LookParams& params)
{
    juce::Image img(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(juce::Colours::black);
    drawPlain(g, text, width, height, params);
    return img;
}

void drawPlain(juce::Graphics& g, const juce::String& text, int width, int height,
                                  const LookParams& params)
{
    if (text.isNotEmpty())
    {
        float fontSize = params.textSize * ((float)height / 700.0f);
        const auto font = createFont(params, fontSize);
        g.setFont(font);
        float tb = juce::jmax(0.1f, params.textBrightness);
        g.setColour(juce::Colours::white.withAlpha(tb));

        // Handle line spacing for multiline text
        auto lines = juce::StringArray::fromLines(text);
        if (lines.size() > 1)
        {
            float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
            float startY = (float)height * 0.5f - totalHeight * 0.5f;
            float lineH = fontSize * params.lineSpacing;
            for (int i = 0; i < lines.size(); ++i)
            {
                float y = startY + (float)i * lineH;
                g.drawText(lines[i], 0, (int)y, width, (int)lineH,
                           juce::Justification::centred, false);
            }
        }
        else
        {
            g.drawText(text, juce::Rectangle<int>(0, 0, width, height), juce::Justification::centred, false);
        }
    }
}

// Posed layout (automatic with Cut-Paper). Draws the lyric layer with each word moved from
// its place in the centred CRT line (amount 0) to its Cut-Paper stage pose
// (amount 1): position, angle and size interpolate, so snapshots can blend
// words smoothly between the two layouts. Outgoing words fade in with amount.
void drawPosed(juce::Graphics& g, int width, int height, const juce::String& text,
                            const LookParams& params, const PosedLayout& layout, float alpha,
                            const LetterStyle::Frame& frame, std::vector<LetterStyle::LetterShape>* shapes,
                            juce::Graphics* matte, const LetterStyle::Frame* leaving,
                            std::vector<LetterStyle::LetterShape>* leavingShapes)
{
    const bool letters = LetterStyle::active(params, frame.context);
    int lastPiece = -1, lastLeavingPiece = -1;
    for (const auto& word : layout.words)
        (word.outgoing ? lastLeavingPiece : lastPiece) = juce::jmax(word.outgoing ? lastLeavingPiece : lastPiece, word.piece);
    const float amount = juce::jlimit(0.0f, 1.0f, params.effects.layoutPose);
    const float unit = (float)height / 700.0f;
    const float fontSize = params.textSize * unit;
    const auto lineFont = createFont(params, fontSize);

    // Advance-centre of every token in the centred layout, matching how the
    // regular text layer places lines (see renderTextToImage).
    struct Point { float x = 0, y = 0; };
    std::vector<Point> tokens;
    auto lines = juce::StringArray::fromLines(text);
    const bool spaced = lines.size() > 1;
    if (!spaced) lines = juce::StringArray(text);
    const float lineH = fontSize * params.lineSpacing;
    const float startY = (float)height * 0.5f - lineH * (float)lines.size() * 0.5f;
    for (int li = 0; li < lines.size(); ++li)
    {
        const auto& line = lines[li];
        const float centreY = spaced ? (float)(int)(startY + (float)li * lineH) + (float)(int)lineH * 0.5f
                                     : (float)height * 0.5f;
        const float startX = ((float)width - juce::GlyphArrangement::getStringWidth(lineFont, line)) * 0.5f;
        for (int i = 0; i < line.length();)
        {
            if (juce::CharacterFunctions::isWhitespace(line[i])) { ++i; continue; }
            int end = i;
            while (end < line.length() && !juce::CharacterFunctions::isWhitespace(line[end])) ++end;
            const float x0 = startX + juce::GlyphArrangement::getStringWidth(lineFont, line.substring(0, i));
            const float w = juce::GlyphArrangement::getStringWidth(lineFont, line.substring(i, end));
            tokens.push_back({ x0 + w * 0.5f, centreY });
            i = end;
        }
    }
    const int tokenCount = (int)tokens.size();
    const int groupSize = juce::jmax(1, (tokenCount + 31) / 32);
    const auto restOf = [&](int piece)
    {
        const int first = juce::jmin(tokenCount - 1, piece * groupSize);
        const int last = juce::jmin(tokenCount - 1, first + groupSize - 1);
        if (first < 0) return Point { (float)width * 0.5f, (float)height * 0.5f };
        if (tokens[(size_t)first].y != tokens[(size_t)last].y) return tokens[(size_t)first];
        return Point { (tokens[(size_t)first].x + tokens[(size_t)last].x) * 0.5f, tokens[(size_t)first].y };
    };

    for (const auto& word : layout.words)
    {
        const auto& glyph = *word.glyph;
        const float glyphWidth = (float)glyph.width;
        // Stage position of the glyph box centre (the pose places the ink centre).
        const float offsetX = glyphWidth * 0.5f - (glyph.left + glyph.right) * 0.5f * glyphWidth;
        const float offsetY = 350.0f - (glyph.top + glyph.bottom) * 0.5f * 700.0f;
        const float stageX = word.x + (offsetX * word.cosine - offsetY * word.sine) * word.scale;
        const float stageY = word.y + (offsetX * word.sine + offsetY * word.cosine) * word.scale;
        juce::Point<float> posed { (float)width * 0.5f + stageX * unit, (float)height * 0.5f + stageY * unit };
        const float posedScale = word.scale * unit;

        juce::Point<float> centre = posed;
        float scale = posedScale, angle = word.angle, wordAlpha = word.alpha;
        if (word.outgoing)
            wordAlpha *= amount;
        else
        {
            const auto rest = restOf(word.piece);
            const float restScale = params.textSize / juce::jmax(1.0f, glyph.textSize) * unit;
            centre = { rest.x + (posed.x - rest.x) * amount, rest.y + (posed.y - rest.y) * amount };
            scale = restScale + (posedScale - restScale) * amount;
            angle = word.angle * amount;
            wordAlpha = 1.0f + (word.alpha - 1.0f) * amount;
        }
        if (wordAlpha <= 0.0f) continue;
        const auto toImage = juce::AffineTransform::translation(-glyphWidth * 0.5f, -350.0f)
                                 .scaled(scale).rotated(angle).translated(centre);
        if (letters)
        {
            // Leaving words keep their own cue's letters (a resolved Decode
            // stays resolved, Ransom keeps its fonts) and carry their vines.
            auto wordFrame = word.outgoing && leaving != nullptr ? *leaving : frame;
            wordFrame.wordOffset = word.piece;
            wordFrame.cueWords = (word.outgoing ? lastLeavingPiece : lastPiece) + 1;
            LetterStyle::drawLine(g, word.text, createFont(params, glyph.textSize),
                                  { 0.0f, 0.0f, glyphWidth, 700.0f }, toImage,
                                  juce::Colours::white.withAlpha(alpha * wordAlpha),
                                  wordFrame,
                                  word.outgoing && leaving == nullptr ? word.piece + 1000 : word.piece,
                                  !word.outgoing && word.piece == lastPiece,
                                  word.outgoing ? leavingShapes : shapes, matte);
            continue;
        }
        const juce::Graphics::ScopedSaveState save(g);
        g.addTransform(toImage);
        g.setFont(createFont(params, glyph.textSize));
        g.setColour(juce::Colours::white.withAlpha(alpha * wordAlpha));
        g.drawText(word.text, juce::Rectangle<float>(0.0f, 0.0f, glyphWidth, 700.0f),
                   juce::Justification::centred, false);
    }
}

// The centred lyric lines (as renderTextToImage places them), drawn letter by
// letter with the letter effects of LetterStyle.
void drawStyled(juce::Graphics& g, int width, int height, const juce::String& text,
                             const LookParams& params, float alpha, const LetterStyle::Frame& frame,
                             std::vector<LetterStyle::LetterShape>* shapes, juce::Graphics* matte)
{
    if (text.isEmpty()) return;
    const float fontSize = params.textSize * ((float)height / 700.0f);
    const auto font = createFont(params, fontSize);
    const auto colour = juce::Colours::white.withAlpha(alpha);
    auto lines = juce::StringArray::fromLines(text);
    if (lines.size() > 1)
    {
        const float lineH = fontSize * params.lineSpacing;
        const float startY = (float)height * 0.5f - lineH * (float)lines.size() * 0.5f;
        auto lineFrame = frame;
        lineFrame.cueWords = LetterStyle::wordsIn(text);
        for (int i = 0; i < lines.size(); ++i)
        {
            LetterStyle::drawLine(g, lines[i], font,
                                  { 0.0f, (float)(int)(startY + (float)i * lineH), (float)width, (float)(int)lineH },
                                  {}, colour, lineFrame, i, i == lines.size() - 1, shapes, matte);
            lineFrame.wordOffset += LetterStyle::wordsIn(lines[i]);
        }
    }
    else
        LetterStyle::drawLine(g, text, font, { 0.0f, 0.0f, (float)width, (float)height }, {}, colour, frame, 0, true,
                              shapes, matte);
}

// Renders one look (no blend bank) to a new opaque image.
// Typography > Auto wrap: long lines break onto rows that fit 80% of the
// visible frame width, and the type shrinks if the rows still do not fit, as
// on the Cut-Paper stage. A line that stays on one row (a short line, a single
// word) is left untouched, at the size that was chosen: only wrapped lines are
// fitted.
juce::String wrapToFrame(const juce::String& text, LookParams& params, int width, int height)
{
    if (params.effects.autoWrap < 0.5f || text.trim().isEmpty()) return text;
    const float zoom = juce::jmax(1.0f, params.cameraZoom);
    const float available = (float)width * 0.8f / zoom;
    const float fontSize = params.textSize * ((float)height / 700.0f);
    const auto font = createFont(params, fontSize);
    const auto widthOf = [&font](const juce::String& s) { return juce::GlyphArrangement::getStringWidth(font, s); };
    juce::StringArray rows;
    float widest = 0.0f;
    for (const auto& line : juce::StringArray::fromLines(text))
    {
        auto words = juce::StringArray::fromTokens(line, " \t", "");
        words.removeEmptyStrings();
        juce::String row;
        for (const auto& word : words)
        {
            const auto candidate = row.isEmpty() ? word : row + " " + word;
            if (row.isNotEmpty() && widthOf(candidate) > available)
            {
                rows.add(row);
                widest = juce::jmax(widest, widthOf(row));
                row = word;
            }
            else
                row = candidate;
        }
        rows.add(row);
        widest = juce::jmax(widest, widthOf(row));
    }
    if (rows.size() < 2) return text;
    const float lineHeight = fontSize * juce::jmax(0.5f, params.lineSpacing);
    const float fit = juce::jmin(1.0f, available / juce::jmax(1.0f, widest),
                                 (float)height * 0.63f / zoom / juce::jmax(1.0f, lineHeight * (float)rows.size()));
    params.textSize *= fit;
    return rows.joinIntoString("\n");
}
}
