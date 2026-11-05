#include "ClipWindow.h"
#include "AppHost.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"
#include "TimingLooks.h"
#include "SubjectEntrances.h"
#include <cmath>
#include <optional>

using namespace TimingIds;

namespace
{
constexpr int rowHeight = 36, sectionHeight = 26, labelWidth = 92, pad = 12;

void styleSlider(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setScrollWheelEnabled(false);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 23);
    slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
    slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
    slider.setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::canvas);
    slider.setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
}

void drawSection(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title)
{
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(area.getX(), area.getY() + 2, area.getWidth(), 1);
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::Type::overline());
    g.drawText(title, area.withTrimmedTop(6), juce::Justification::centredLeft, false);
}

void drawRowLabel(juce::Graphics& g, juce::Rectangle<int> row, const juce::String& text)
{
    g.setColour(LyricTheme::muted);
    g.setFont(LyricTheme::Type::label());
    g.drawText(text, row.withWidth(labelWidth), juce::Justification::centredLeft, true);
}

juce::String percent(double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; }

// An arrow for a direction of travel (0 right, 90 down).
juce::String arrowFor(double degrees)
{
    static const char* const arrows[] { "\xe2\x86\x92", "\xe2\x86\x98", "\xe2\x86\x93", "\xe2\x86\x99", "\xe2\x86\x90", "\xe2\x86\x96", "\xe2\x86\x91", "\xe2\x86\x97" };
    const int index = ((juce::roundToInt(degrees / 45.0) % 8) + 8) % 8;
    return juce::String::fromUTF8(arrows[index]);
}

// What each transition does, in a line.
juce::String transitionBlurb(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::swipe: return "The next clip pushes in with weight, the way you point it";
        case TransitionKind::channel: return "A TV channel change: static, a roll, a flash";
        case TransitionKind::tear: return "The picture tears like a worn tape, into the next";
        case TransitionKind::watercolor: return "Wet paint soaks the next clip in, with a ragged edge";
        case TransitionKind::paper: return "Paper cutouts land stop-motion as the next clip; lovely on subjects";
        case TransitionKind::chalk: return "A crime-scene chalk line traces the subject, then it fills in from the line: noir and true-crime intros";
        case TransitionKind::silkscreen: return "Pulled as a pop-art screen print, ink by ink into register, then the photo";
        case TransitionKind::rotoscope: return "A boiling pencil sketch, hatched with flat colour, then real: the 80s rotoscoped music video";
        case TransitionKind::smoke: return "Curling smoke rises and condenses into the subject from its feet up: a genie, a demon";
        case TransitionKind::pixelSort: return "Its columns drip down pixel-sorted and settle into the picture: glitch art";
        case TransitionKind::neon: return "Its outline buzzes on as a neon tube, then lights it from within: night, synthwave";
        case TransitionKind::stainedGlass: return "Leaded stained glass of it, lit pane by pane as dawn passes, then the photo: a sacred reveal";
        case TransitionKind::chrono: return "It arrives in sepia stroboscopic exposures, Muybridge-style, that collapse into it: dancers, athletes";
        case TransitionKind::popUp: return "A paper cut-out hinged at its feet springs up off the page: storybooks, fairy tales";
        case TransitionKind::hologram: return "Beamed up from an emitter at its feet in flickering cyan scanlines, then solid: sci-fi calls";
        case TransitionKind::rorschach: return "A mirrored ink blot spreads from its middle line, then resolves into it: psychological thrillers";
        case TransitionKind::terminal: return "Typed in as green ASCII characters row by row behind a cursor: hackers, computers";
        case TransitionKind::filmBurn: return "A hole burns open in the celluloid from deep inside it, the edge glowing: old film, memories";
        case TransitionKind::polaroid: return "It develops on an instant photo, murky to cold to warm colour, then the card goes: flashbacks";
        case TransitionKind::crossStitch: return "Embroidered in cross-stitches row by row up from its feet, then real: cosy, handmade";
        case TransitionKind::dissolve:
        default: return "The next clip fades in over the last";
    }
}

bool usesDirection(TransitionKind kind)
{
    return kind == TransitionKind::swipe || kind == TransitionKind::watercolor || kind == TransitionKind::paper
        || kind == TransitionKind::silkscreen || kind == TransitionKind::stainedGlass
        || kind == TransitionKind::chrono;
}

juce::String strengthName(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::channel: return "Static";
        case TransitionKind::tear: return "Tearing";
        case TransitionKind::watercolor: return "Bleed";
        case TransitionKind::paper: return "Scatter";
        case TransitionKind::chalk: return "Chalk";
        case TransitionKind::silkscreen: return "Dot size";
        case TransitionKind::rotoscope: return "Boil";
        case TransitionKind::smoke: return "Spread";
        case TransitionKind::pixelSort: return "Sorting";
        case TransitionKind::neon: return "Tube";
        case TransitionKind::stainedGlass: return "Panes";
        case TransitionKind::chrono: return "Distance";
        case TransitionKind::popUp: return "Spring";
        case TransitionKind::hologram: return "Glitch";
        case TransitionKind::rorschach: return "Spread";
        case TransitionKind::terminal: return "Characters";
        case TransitionKind::filmBurn: return "Burn";
        case TransitionKind::polaroid: return "Chemicals";
        case TransitionKind::crossStitch: return "Stitch size";
        default: return "Strength";
    }
}

// A small picture of a transition halfway (`progress` 0..1), from a violet
// clip to a blue one.
void paintIllustration(juce::Graphics& g, TransitionKind kind, juce::Rectangle<float> area, float progress)
{
    const auto a = juce::Colour(0xff8f6fe0), b = juce::Colour(0xff3f9ee8);
    const float p = juce::jlimit(0.0f, 1.0f, progress);
    juce::Graphics::ScopedSaveState save(g);
    juce::Path frame;
    frame.addRoundedRectangle(area, 4.0f);
    g.reduceClipRegion(frame);
    const auto drawClip = [&](juce::Rectangle<float> where, juce::Colour colour, float alpha)
    {
        g.setColour(colour.withAlpha(alpha));
        g.fillRect(where);
        // A little scene in it: a sun and a hill, so motion reads.
        g.setColour(juce::Colours::white.withAlpha(0.35f * alpha));
        g.fillEllipse(juce::Rectangle<float>(where.getHeight() * 0.28f, where.getHeight() * 0.28f)
                          .withCentre({ where.getX() + where.getWidth() * 0.7f, where.getY() + where.getHeight() * 0.32f }));
        juce::Path hill;
        hill.startNewSubPath(where.getX(), where.getBottom());
        hill.quadraticTo(where.getX() + where.getWidth() * 0.35f, where.getY() + where.getHeight() * 0.45f, where.getRight(), where.getBottom());
        hill.closeSubPath();
        g.setColour(juce::Colours::black.withAlpha(0.25f * alpha));
        g.fillPath(hill);
    };
    if (SubjectEntrances::handles(kind))
    {
        // A figure entering over a dark scene, drawn by the transition itself.
        drawClip(area, juce::Colour(0xff26203a), 1.0f);
        const int w = juce::jmax(8, juce::roundToInt(area.getWidth())), h = juce::jmax(8, juce::roundToInt(area.getHeight()));
        juce::Image figure(juce::Image::ARGB, w, h, true);
        {
            juce::Graphics fg(figure);
            const float fh = (float)h, fx = (float)w * 0.5f;
            juce::ColourGradient body(juce::Colour(0xfff2c14e), fx, fh * 0.15f, juce::Colour(0xffe0457b), fx, fh, false);
            body.addColour(0.55, juce::Colour(0xff3fb8c9));
            fg.setGradientFill(body);
            fg.fillEllipse(fx - fh * 0.11f, fh * 0.12f, fh * 0.22f, fh * 0.22f);
            juce::Path torso;
            torso.addRoundedRectangle(fx - fh * 0.2f, fh * 0.36f, fh * 0.4f, fh * 0.7f, fh * 0.12f);
            fg.fillPath(torso);
        }
        g.drawImageAt(SubjectEntrances::render(kind, figure, p, 1.0f, 0.0f, (double)p * 2.0, 1), juce::roundToInt(area.getX()),
                      juce::roundToInt(area.getY()));
        return;
    }
    switch (kind)
    {
        case TransitionKind::dissolve:
            drawClip(area, a, 1.0f);
            drawClip(area, b, p);
            break;
        case TransitionKind::swipe:
        {
            const float eased = p * p * (3.0f - 2.0f * p);
            drawClip(area.translated(area.getWidth() * eased, 0.0f), a, 1.0f);
            drawClip(area.translated(area.getWidth() * (eased - 1.0f), 0.0f), b, 1.0f);
            break;
        }
        case TransitionKind::channel:
        {
            drawClip(area, p < 0.5f ? a : b, 1.0f);
            const float noise = std::sin(p * juce::MathConstants<float>::pi);
            juce::Random random((juce::int64)(p * 40.0f));
            for (float y = area.getY(); y < area.getBottom(); y += 2.0f)
            {
                g.setColour(juce::Colours::white.withAlpha(noise * 0.5f * random.nextFloat()));
                g.fillRect(area.getX(), y, area.getWidth(), 1.0f);
            }
            g.setColour(juce::Colours::white.withAlpha(juce::jmax(0.0f, 1.0f - std::abs(p - 0.5f) * 8.0f) * 0.8f));
            g.fillRect(area);
            break;
        }
        case TransitionKind::tear:
        {
            const float strength = std::sin(p * juce::MathConstants<float>::pi);
            const int bands = 7;
            for (int i = 0; i < bands; ++i)
            {
                const float y = area.getY() + area.getHeight() * (float)i / (float)bands;
                const float shift = std::sin((float)i * 2.3f + p * 9.0f) * area.getWidth() * 0.12f * strength;
                const auto band = juce::Rectangle<float>(area.getX(), y, area.getWidth(), area.getHeight() / (float)bands + 1.0f);
                juce::Graphics::ScopedSaveState bandSave(g);
                g.reduceClipRegion(band.toNearestInt());
                drawClip(area.translated(shift, 0.0f), (float)i / (float)bands < p ? b : a, 1.0f);
            }
            break;
        }
        case TransitionKind::watercolor:
        {
            drawClip(area, a, 1.0f);
            juce::Path wet;
            const float front = area.getX() + area.getWidth() * (p * 1.3f - 0.15f);
            wet.startNewSubPath(area.getX() - 2.0f, area.getY());
            for (float y = area.getY(); y <= area.getBottom() + 2.0f; y += 3.0f)
                wet.lineTo(front + std::sin(y * 0.35f + p * 5.0f) * 5.0f + std::sin(y * 0.9f) * 2.0f, y);
            wet.lineTo(area.getX() - 2.0f, area.getBottom() + 2.0f);
            wet.closeSubPath();
            {
                juce::Graphics::ScopedSaveState wetSave(g);
                g.reduceClipRegion(wet);
                drawClip(area, b, 1.0f);
            }
            g.setColour(juce::Colour(0xff1d3d6e).withAlpha(0.5f));
            g.strokePath(wet, juce::PathStrokeType(1.6f));
            break;
        }
        case TransitionKind::paper:
        {
            drawClip(area, a, 1.0f);
            const int columns = 4, rows = 3;
            const float w = area.getWidth() / (float)columns, h = area.getHeight() / (float)rows;
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < columns; ++i)
                {
                    const float delay = (float)(i + j) / (float)(columns + rows);
                    const float local = juce::jlimit(0.0f, 1.0f, (p - delay * 0.6f) / 0.4f);
                    if (local <= 0.0f) continue;
                    // Stop-motion: in steps.
                    const float stepped = std::floor(local * 5.0f) / 5.0f;
                    const auto piece = juce::Rectangle<float>(area.getX() + w * (float)i, area.getY() + h * (float)j, w, h);
                    const float lift = (1.0f - stepped) * 10.0f;
                    const auto placed = piece.translated(lift * 0.6f, -lift).reduced(0.5f);
                    g.setColour(juce::Colours::black.withAlpha(0.3f * stepped));
                    g.fillRect(placed.translated(1.5f, 1.5f));
                    g.setColour(juce::Colours::white.withAlpha(0.9f));
                    g.fillRect(placed.expanded(1.0f));
                    juce::Graphics::ScopedSaveState pieceSave(g);
                    g.reduceClipRegion(placed.toNearestInt());
                    drawClip(area.translated(placed.getX() - piece.getX(), placed.getY() - piece.getY()), b, 1.0f);
                }
            break;
        }
    }
}
}

// --- A video clip's placement and playback -----------------------------------------------------------------------

class ClipWindow::ClipSettings final : public juce::Component
{
public:
    explicit ClipSettings(TimingContext& c) : context(c)
    {
        setTitle("Placement and playback");
        const struct { const char* title; FitChoice fit; } fits[] { { "Fill", FitChoice::fill }, { "Fit", FitChoice::fit }, { "Stretch", FitChoice::stretch } };
        for (const auto& choice : fits)
        {
            auto button = std::make_unique<juce::TextButton>(choice.title);
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            button->setClickingTogglesState(false);
            const auto name = TimingNames::fit(choice.fit == FitChoice::fill ? ClipFit::fill : choice.fit == FitChoice::fit ? ClipFit::fit : ClipFit::stretch);
            button->onClick = [this, name] { apply(TimingIds::fit, name, "Clip fit"); };
            addAndMakeVisible(*button);
            fitButtons.push_back(std::move(button));
        }
        fitButtons[0]->setTooltip("Fill the frame (cropping what is over)");
        fitButtons[1]->setTooltip("All of the picture in the frame (bars where the shapes differ)");
        fitButtons[2]->setTooltip("Stretched to the frame's shape");

        const struct { const char* title; const char* tip; } rowInfo[] {
            { "Scale", "How large the picture is, after its fit" },
            { "Position X", "Moves the picture across the frame (a share of the frame's width)" },
            { "Position Y", "Moves the picture up or down the frame (a share of the frame's height)" },
            { "Rotation", "Turns the picture" },
            { "Opacity", "How see-through the picture is (100%: solid)" },
            { "Speed", "How fast the clip plays (its length follows)" },
            { "In point", "Where in its file the clip starts" },
            { "Out point", "Where in its file the clip ends (all the way: the file's end)" } };
        for (const auto& info : rowInfo)
        {
            Row row;
            row.title = info.title;
            row.slider = std::make_unique<NonScrollSlider>();
            styleSlider(*row.slider);
            row.slider->setTitle(info.title);
            row.slider->setTooltip(info.tip);
            row.slider->onDragStart = [this] { context.project.beginGesture("Clip settings"); dragging = true; };
            row.slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
            addAndMakeVisible(*row.slider);
            rows.push_back(std::move(row));
        }
        auto& scale = *rows[scaleRow].slider;
        scale.setRange(0.05, 4.0, 0.001);
        scale.setSkewFactorFromMidPoint(1.0);
        scale.setDoubleClickReturnValue(true, 1.0);
        scale.textFromValueFunction = [](double value) { return percent(value); };
        scale.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        scale.onValueChange = [this] { applyPlacement("scale", (float)rows[scaleRow].slider->getValue(), "Clip scale"); };
        for (const int index : { (int)xRow, (int)yRow })
        {
            auto& slider = *rows[(size_t)index].slider;
            slider.setRange(-1.0, 1.0, 0.001);
            slider.setDoubleClickReturnValue(true, 0.0);
            slider.textFromValueFunction = [](double value) { return percent(value); };
            slider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
            slider.onValueChange = [this, index]
            {
                applyPlacement(index == xRow ? "x" : "y", (float)rows[(size_t)index].slider->getValue(), "Clip position");
            };
        }
        auto& angle = *rows[angleRow].slider;
        angle.setRange(-180.0, 180.0, 0.1);
        angle.setDoubleClickReturnValue(true, 0.0);
        angle.textFromValueFunction = [](double value) { return juce::String(value, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + juce::String::fromUTF8("\xc2\xb0"); };
        angle.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        angle.onValueChange = [this] { applyPlacement("angle", (float)rows[angleRow].slider->getValue(), "Clip rotation"); };
        auto& alpha = *rows[alphaRow].slider;
        alpha.setRange(0.0, 1.0, 0.001);
        alpha.setDoubleClickReturnValue(true, 1.0);
        alpha.textFromValueFunction = [](double value) { return percent(value); };
        alpha.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        alpha.onValueChange = [this] { applyPlacement("alpha", (float)rows[alphaRow].slider->getValue(), "Clip opacity"); };
        // Keyframes on the placement.
        for (const int index : { (int)scaleRow, (int)xRow, (int)yRow, (int)angleRow, (int)alphaRow })
        {
            auto& row = rows[(size_t)index];
            row.key = std::make_unique<KeyDiamond>();
            const juce::String param = placementParam(index);
            row.key->onClick = [this, param]
            {
                context.processor.toggleKeyframe(param);
                refresh();
            };
            addAndMakeVisible(*row.key);
        }
        auto& speed = *rows[speedRow].slider;
        speed.setRange(0.1, 8.0, 0.01);
        speed.setSkewFactorFromMidPoint(1.0);
        speed.setDoubleClickReturnValue(true, 1.0);
        speed.textFromValueFunction = [](double value) { return juce::String(value, 2) + "x"; };
        speed.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        speed.onValueChange = [this] { apply(TimingIds::speed, rows[speedRow].slider->getValue(), "Clip speed"); };
        for (const int index : { (int)inRow, (int)outRow })
        {
            auto& slider = *rows[(size_t)index].slider;
            slider.setRange(0.0, 1.0, 0.0);
            slider.textFromValueFunction = [this, index](double value)
            {
                if (index == outRow && value >= rows[(size_t)index].slider->getMaximum() - 1.0e-3) return juce::String("End");
                return TimingUI::clock(value);
            };
            slider.valueFromTextFunction = [](const juce::String& text)
            {
                // "1:23.4", or seconds.
                if (text.containsChar(':'))
                    return text.upToFirstOccurrenceOf(":", false, false).getDoubleValue() * 60.0
                         + text.fromFirstOccurrenceOf(":", false, false).getDoubleValue();
                return text.getDoubleValue();
            };
            slider.onValueChange = [this, index] { applyRange(index); };
        }

        for (auto& row : rows) row.slider->updateText();
        for (auto* button : { &holdButton, &loopButton })
        {
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            addAndMakeVisible(button);
        }
        holdButton.setTooltip("When its file runs out, it holds the last frame until the next clip");
        loopButton.setTooltip("When its file runs out, it plays again from its in point until the next clip");
        holdButton.onClick = [this] { apply(TimingIds::loop, false, "Hold the last frame"); };
        loopButton.onClick = [this] { apply(TimingIds::loop, true, "Loop the clip"); };
        LyricTheme::setStyle(resetButton, LyricTheme::ButtonStyle::quiet);
        resetButton.setTooltip("Fill the frame, at full size, centred, upright, solid, at normal speed");
        resetButton.onClick = [this]
        {
            context.project.beginTransaction("Reset placement and playback");
            for (const auto& clipId : targets())
            {
                context.project.setClipProperty(clipId, TimingIds::fit, "fill");
                context.project.setClipProperty(clipId, TimingIds::scale, 1.0f);
                context.project.setClipProperty(clipId, TimingIds::x, 0.0f);
                context.project.setClipProperty(clipId, TimingIds::y, 0.0f);
                context.project.setClipProperty(clipId, TimingIds::angle, 0.0f);
                context.project.setClipProperty(clipId, TimingIds::alpha, 1.0f);
                context.project.setClipProperty(clipId, TimingIds::speed, 1.0);
            }
        };
        addAndMakeVisible(resetButton);
    }

    // The video clips the settings edit: those selected.
    juce::StringArray targets() const
    {
        juce::StringArray ids;
        for (const auto& clipId : context.getChosenClips())
        {
            const auto clip = context.sourceOf(context.project.findClip(clipId));
            if (clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::video) ids.addIfNotAlreadyThere(clip[id].toString());
        }
        return ids;
    }

    bool showsSubject() const
    {
        const auto primary = context.project.findClip(context.getPrimaryClip());
        return false; // (Each clip, a cut-out too, has settings of its own.)
    }

    void refresh()
    {
        if (dragging) return;
        const auto ids = targets();
        const auto clip = context.project.findClip(ids[0]);
        if (!clip.isValid()) return;
        const double duration = juce::jmax(0.05, TimingProject::mediaInfo(context.mediaOf(clip)).duration);
        const auto fitName = clip[TimingIds::fit].toString();
        for (size_t i = 0; i < fitButtons.size(); ++i)
            fitButtons[i]->setToggleState((i == 0 && (fitName == "fill" || fitName.isEmpty())) || (i == 1 && fitName == "fit")
                                              || (i == 2 && fitName == "stretch"), juce::dontSendNotification);
        // (Keyframed: their values at the playhead.)
        const double at = context.processor.getEditPlayhead();
        for (const int index : { (int)scaleRow, (int)xRow, (int)yRow, (int)angleRow, (int)alphaRow })
        {
            const auto param = placementParam(index);
            rows[(size_t)index].slider->setValue(context.project.keyedPlacement(clip, param, at), juce::dontSendNotification);
            rows[(size_t)index].key->setState(context.processor.keyframeState(param));
        }
        rows[speedRow].slider->setValue((double)clip.getProperty(TimingIds::speed, 1.0), juce::dontSendNotification);
        auto& in = *rows[inRow].slider;
        auto& out = *rows[outRow].slider;
        in.setRange(0.0, duration, 0.001);
        out.setRange(0.0, duration, 0.001);
        const double inValue = juce::jlimit(0.0, duration, (double)clip.getProperty(TimingIds::in, 0.0));
        const double outValue = (double)clip.getProperty(TimingIds::out, -1.0);
        in.setValue(inValue, juce::dontSendNotification);
        out.setValue(outValue < 0.0 ? duration : juce::jmin(duration, outValue), juce::dontSendNotification);
        in.updateText();
        out.updateText();
        const bool loops = (bool)clip[TimingIds::loop];
        holdButton.setToggleState(!loops, juce::dontSendNotification);
        loopButton.setToggleState(loops, juce::dontSendNotification);
        repaint();
    }

    int getIdealHeight() const { return sectionHeight * 2 + rowHeight * 11 + (showsSubject() ? 22 : 0) + 6; }

    void paint(juce::Graphics& g) override
    {
        int y = 0;
        const int width = getWidth() - pad * 2;
        drawSection(g, { pad, y, width, sectionHeight }, "PLACEMENT");
        y += sectionHeight;
        for (const auto* title : { "Fit", "Scale", "Position X", "Position Y", "Rotation", "Opacity" })
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, title);
            y += rowHeight;
        }
        drawSection(g, { pad, y, width, sectionHeight }, "PLAYBACK");
        y += sectionHeight;
        for (const auto* title : { "Speed", "At its end", "In point", "Out point" })
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, title);
            y += rowHeight;
        }
        if (showsSubject())
        {
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText("A subject follows its video clip: these are that clip's.", pad, y + rowHeight, width, 20,
                             juce::Justification::centredLeft, 1);
        }
    }

    void resized() override
    {
        int y = sectionHeight;
        const int controlX = pad + labelWidth, controlWidth = getWidth() - pad - controlX;
        auto fitRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
        const int fitWidth = fitRow.getWidth() / 3;
        for (auto& button : fitButtons) button->setBounds(fitRow.removeFromLeft(fitWidth).reduced(2, 0));
        y += rowHeight;
        for (const int index : { (int)scaleRow, (int)xRow, (int)yRow, (int)angleRow, (int)alphaRow })
        {
            rows[(size_t)index].key->setBounds(controlX - 4, y + 8, 18, 20);
            rows[(size_t)index].slider->setBounds(controlX + 16, y + 3, controlWidth - 16, rowHeight - 6);
            y += rowHeight;
        }
        y += sectionHeight;
        rows[speedRow].slider->setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        auto endRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
        holdButton.setBounds(endRow.removeFromLeft(endRow.getWidth() * 3 / 5).reduced(2, 0));
        loopButton.setBounds(endRow.reduced(2, 0));
        y += rowHeight;
        for (const int index : { (int)inRow, (int)outRow })
        {
            rows[(size_t)index].slider->setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
        }
        resetButton.setBounds(controlX, y + 4, juce::jmin(controlWidth, 180), rowHeight - 8);
    }

private:
    enum class FitChoice { fill, fit, stretch };
    enum RowIndex { scaleRow, xRow, yRow, angleRow, alphaRow, speedRow, inRow, outRow };
    struct Row
    {
        juce::String title;
        std::unique_ptr<NonScrollSlider> slider;
        std::unique_ptr<KeyDiamond> key; // Placement: keyframes.
    };
    static juce::String placementParam(int index)
    {
        return index == scaleRow ? "scale" : index == xRow ? "x" : index == yRow ? "y" : index == angleRow ? "angle" : "alpha";
    }
    TimingContext& context;
    std::vector<std::unique_ptr<juce::TextButton>> fitButtons;
    std::vector<Row> rows;
    juce::TextButton holdButton { "Hold last frame" }, loopButton { "Loop" }, resetButton { "Reset placement" };
    bool dragging = false;

    // A placement setting: keyframed, a key at the playhead.
    void applyPlacement(const juce::String& param, float value, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets()) context.processor.setPlacement(clipId, param, value);
        for (const int index : { (int)scaleRow, (int)xRow, (int)yRow, (int)angleRow, (int)alphaRow })
            rows[(size_t)index].key->setState(context.processor.keyframeState(placementParam(index)));
    }

    void apply(const juce::Identifier& property, const juce::var& value, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets()) context.project.setClipProperty(clipId, property, value);
    }

    void applyRange(int index)
    {
        auto& in = *rows[inRow].slider;
        auto& out = *rows[outRow].slider;
        if (!dragging) context.project.beginTransaction(index == inRow ? "Clip in point" : "Clip out point");
        for (const auto& clipId : targets())
        {
            const auto clip = context.project.findClip(clipId);
            const double duration = TimingProject::mediaInfo(context.mediaOf(clip)).duration;
            if (index == inRow)
            {
                const double currentOut = (double)clip.getProperty(TimingIds::out, -1.0);
                const double limit = (currentOut >= 0.0 ? currentOut : duration) - 0.05;
                context.project.setClipProperty(clipId, TimingIds::in, juce::jlimit(0.0, juce::jmax(0.0, limit), in.getValue()));
            }
            else
            {
                const double value = out.getValue();
                const double currentIn = (double)clip.getProperty(TimingIds::in, 0.0);
                const bool toEnd = value >= out.getMaximum() - 1.0e-3;
                context.project.setClipProperty(clipId, TimingIds::out, toEnd ? -1.0 : juce::jmax(currentIn + 0.05, value));
            }
        }
    }
};

// --- Clip Effects ---------------------------------------------------------------------------------------------

class ClipWindow::EffectsPage final : public juce::Component
{
public:
    EffectsPage(ClipWindow& window, TimingContext& c) : owner(window), context(c), content(*this), settings(c)
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
        addAndMakeVisible(viewport);

        search.setTextToShowWhenEmpty("Search effects (glow, blur, colour...)", LyricTheme::muted);
        search.setTitle("Search the clip's effects");
        search.setTooltip("Type an effect's name to find it on any page (Command-F)");
        search.onTextChange = [this] { design.setSearchText(search.getText()); };
        search.onEscapeKey = [this] { search.clear(); design.setSearchText({}); };
        content.addAndMakeVisible(search);
        content.addAndMakeVisible(settings);

        LyricTheme::setStyle(looksButton, LyricTheme::ButtonStyle::secondary, "looks");
        LyricTheme::setStyle(saveLookButton, LyricTheme::ButtonStyle::quiet);
        looksButton.setTooltip("Apply a look from the library to the selected clips");
        saveLookButton.setTooltip("Keep this clip's look in your library, to use again (also in Lyric Video Maker)");
        looksButton.onClick = [this] { if (context.openLooks) context.openLooks(false); };
        saveLookButton.onClick = [this] { if (context.openLooks) context.openLooks(true); };
        content.addAndMakeVisible(looksButton);
        content.addAndMakeVisible(saveLookButton);

        design.attachToParameters(context.processor.getAPVTS());
        design.keyframeState = [this](const juce::String& controlId) { return context.processor.keyframeState(controlId); };
        design.onKeyframeClicked = [this](const juce::String& controlId)
        {
            context.processor.toggleKeyframe(controlId);
            design.refreshKeyframes();
        };
        design.onSearchCleared = [this] { search.clear(); };
        design.onLayoutChanged = [this]
        {
            layOut();
            viewport.setViewPosition(0, design.getPageId() == DesignPanel::stackPageId ? design.getScrollTarget()
                                                                                       : juce::jmax(0, design.getY() - 8));
        };
        design.onHeightChanged = [this]
        {
            const auto position = viewport.getViewPosition();
            layOut();
            viewport.setViewPosition(position);
        };
        content.addAndMakeVisible(design);
        selectionChanged();
    }

    ~EffectsPage() override
    {
        design.detachFromParameters();
    }

    void selectionChanged()
    {
        const auto primary = context.project.findClip(context.getPrimaryClip());
        anySelected = primary.isValid();
        const auto kind = anySelected ? TimingProject::kindOf(primary.getParent()) : LayerKind::text;
        soundOnly = anySelected && kind == LayerKind::audio;
        if (!filterSet || kind != shownKind)
        {
            filterSet = true;
            shownKind = kind;
            const bool words = kind == LayerKind::text;
            design.setFilter([words](LookPage page)
                             {
                                 if (page == LookPage::quick || !TimingLooks::isClipPage(page)) return false;
                                 if (words) return true;
                                 for (const auto& control : lookControls)
                                     if (control.page == page && !control.hidden && TimingLooks::appliesToVideo(control)) return true;
                                 return false;
                             },
                             [words](const LookControl& control)
                             {
                                 return TimingLooks::isClipControl(control) && (words || TimingLooks::appliesToVideo(control));
                             });
        }
        design.refreshKeyframes();
        settings.refresh();
        layOut();
        content.repaint();
    }

    void projectChanged()
    {
        settings.refresh();
        design.refreshKeyframes();
        content.repaint();
    }

    void playheadMoved()
    {
        settings.refresh();
        design.refreshKeyframes();
    }

    void focusSearch()
    {
        if (!anySelected) return;
        search.setWantsKeyboardFocus(true);
        search.grabKeyboardFocus();
    }

    DesignPanel design;

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        layOut();
    }

private:
    // The page's content: a header saying what is being edited, then the controls.
    class Content final : public juce::Component
    {
    public:
        explicit Content(EffectsPage& page) : owner(page) {}
        void paint(juce::Graphics& g) override { owner.paintHeader(g); }

    private:
        EffectsPage& owner;
    };

    ClipWindow& owner;
    TimingContext& context;
    juce::Viewport viewport;
    Content content;
    ClickToFocusEditor search;
    ClipSettings settings;
    juce::TextButton looksButton { "Looks..." }, saveLookButton { "Save look..." };
    LayerKind shownKind = LayerKind::text;
    bool anySelected = false, filterSet = false;
    bool soundOnly = false; // An audio clip: no picture to style.
    static constexpr int headerHeight = 58;

    bool showsSettings() const
    {
        const auto primary = context.project.findClip(context.getPrimaryClip());
        return primary.isValid() && TimingProject::kindOf(primary.getParent()) != LayerKind::text && !settings.targets().isEmpty();
    }

    void layOut()
    {
        const int width = juce::jmax(120, viewport.getMaximumVisibleWidth());
        int y = headerHeight;
        for (auto* component : std::initializer_list<juce::Component*> { &search, &settings, &looksButton, &saveLookButton, &design })
            component->setVisible(anySelected && !soundOnly);
        if (!anySelected)
        {
            content.setSize(width, juce::jmax(viewport.getMaximumVisibleHeight(), 200));
            return;
        }
        auto looksRow = juce::Rectangle<int>(pad, y + 4, width - pad * 2, 30);
        looksButton.setBounds(looksRow.removeFromLeft(looksRow.getWidth() / 2 - 3));
        looksRow.removeFromLeft(6);
        saveLookButton.setBounds(looksRow);
        y += 40;
        settings.setVisible(showsSettings());
        if (settings.isVisible())
        {
            settings.setBounds(0, y, width, settings.getIdealHeight());
            y += settings.getHeight();
        }
        y += 4;
        search.setBounds(pad, y + 2, width - pad * 2, 28);
        y += 36;
        design.setBounds(0, y, width, design.getContentHeight());
        y += design.getHeight();
        content.setSize(width, y + 12);
    }

    void paintHeader(juce::Graphics& g)
    {
        auto area = juce::Rectangle<int>(pad, 8, content.getWidth() - pad * 2, headerHeight - 12);
        const auto& selected = context.getChosenClips();
        const auto primary = context.project.findClip(context.getPrimaryClip());
        if (!primary.isValid())
        {
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::Type::panelTitle());
            g.drawText("No clip selected", area.removeFromTop(20), juce::Justification::centredLeft, false);
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText("Select a clip on the timeline or in a script: its effects show here. Every clip, and every lyric "
                             "line, has a look of its own.",
                             juce::Rectangle<int>(pad, 32, content.getWidth() - pad * 2, 60), juce::Justification::topLeft, 4);
            return;
        }
        const auto kind = TimingProject::kindOf(primary.getParent());
        TimingUI::drawKindMark(g, kind, area.removeFromLeft(22).toFloat().withSizeKeepingCentre(18.0f, 18.0f), TimingUI::kindColour(kind));
        area.removeFromLeft(8);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(13.0f, true));
        g.drawText(selected.size() > 1 ? juce::String(selected.size()) + " clips" : context.clipName(primary),
                   area.removeFromTop(area.getHeight() / 2), juce::Justification::bottomLeft, true);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption());
        juce::String detail;
        if (selected.size() > 1) detail = "Edits go to all of them; the values shown are " + context.clipName(primary).quoted() + "'s";
        else
        {
            const auto layerName = primary.getParent()[name].toString();
            detail = (kind == LayerKind::text ? "Lyric line on " : TimingProject::isCutout(primary) ? "Cut-out on "
                      : kind == LayerKind::audio ? "Audio clip on " : "Video clip on ") + layerName;
            const double start = primary[TimingIds::start];
            detail << (std::isfinite(start) && start >= 0.0 ? "  /  starts " + TimingUI::clock(start) : juce::String("  /  untimed"));
            if (kind == LayerKind::audio)
                detail << "  /  volume " << juce::roundToInt((float)primary.getProperty(TimingIds::gain, 1.0f) * 100.0f)
                       << "% (right-click it to change)";
        }
        g.drawText(detail, area, juce::Justification::topLeft, true);
    }
};

// --- Transitions -----------------------------------------------------------------------------------------------

class ClipWindow::TransitionTile final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    TransitionTile(TimingContext& c, TransitionKind which) : context(c), kind(which)
    {
        setTitle(TimingNames::transitionTitle(kind));
        setTooltip(TimingNames::transitionTitle(kind) + ": " + transitionBlurb(kind)
                   + ". Drag it onto the timeline, onto a cut between two clips, or a clip's first or last moment. "
                     "With a transition selected, a click changes it to this one.");
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const bool current = isCurrent();
        g.setColour(hover ? LyricTheme::elevated : LyricTheme::raised);
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(current ? LyricTheme::accent : hover ? LyricTheme::borderStrong : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, current ? 1.6f : 1.0f);
        auto content = bounds.reduced(7.0f);
        const float pictureHeight = juce::jmin(content.getHeight() - 34.0f, content.getWidth() * 9.0f / 16.0f);
        paintIllustration(g, kind, content.removeFromTop(pictureHeight), hover ? phase() : restingProgress());
        content.removeFromTop(5.0f);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(12.0f, true));
        g.drawText(TimingNames::transitionTitle(kind), content.removeFromTop(15.0f), juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption().withHeight(10.0f));
        g.drawFittedText(transitionBlurb(kind), content.toNearestInt(), juce::Justification::topLeft, 2, 0.9f);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        hover = true;
        startedMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(30);
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hover = false;
        stopTimer();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragStarted || e.getDistanceFromDragStart() < 5) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragStarted = true;
            juce::Image image(juce::Image::ARGB, 96, 54, true);
            {
                juce::Graphics g(image);
                paintIllustration(g, kind, image.getBounds().toFloat(), 0.5f);
                g.setColour(LyricTheme::accent);
                g.drawRoundedRectangle(image.getBounds().toFloat().reduced(0.75f), 4.0f, 1.5f);
            }
            image.multiplyAllAlphas(0.9f);
            container->startDragging(TimingUI::transitionDrag(kind), this, juce::ScaledImage(image), false);
        }
    }

    void mouseDown(const juce::MouseEvent&) override { dragStarted = false; }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (dragStarted || e.mouseWasDraggedSinceMouseDown()) return;
        const auto selected = context.getSelectedTransition();
        if (selected.isEmpty())
        {
            context.notice("Drag " + TimingNames::transitionTitle(kind)
                           + " onto the timeline: onto the cut between two clips that touch, or onto a clip's first or last moment");
            return;
        }
        context.project.beginTransaction("Change a transition");
        context.project.setTransitionProperty(selected, TimingIds::kind, TimingNames::transitionKind(kind));
    }

private:
    TimingContext& context;
    const TransitionKind kind;
    bool hover = false, dragStarted = false;
    double startedMs = 0.0;

    bool isCurrent() const
    {
        const auto transition = context.project.findTransition(context.getSelectedTransition());
        return transition.isValid() && TimingNames::transitionKind(transition[TimingIds::kind].toString()) == kind;
    }

    // At rest: a moment that tells it apart (the channel change's flash is
    // at its middle, so a little before).
    float restingProgress() const
    {
        switch (kind)
        {
            case TransitionKind::channel: return 0.32f;
            case TransitionKind::tear: return 0.45f;
            case TransitionKind::paper: return 0.62f;
            default: return TimingNames::isEntrance(kind) ? 0.6f : 0.5f;
        }
    }

    // While hovered it plays: 0 to 1 over 1.6 seconds, a pause at each end.
    float phase() const
    {
        const double t = std::fmod((juce::Time::getMillisecondCounterHiRes() - startedMs) / 1600.0, 1.25);
        return (float)juce::jlimit(0.0, 1.0, (t - 0.1) / 1.0);
    }

    void timerCallback() override { repaint(); }
};

class ClipWindow::TransitionsPage final : public juce::Component
{
public:
    explicit TransitionsPage(TimingContext& c) : context(c)
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        addAndMakeVisible(viewport);
        for (const auto kind : TimingNames::allTransitions)
        {
            auto tile = std::make_unique<TransitionTile>(context, kind);
            content.addAndMakeVisible(*tile);
            tiles.push_back(std::move(tile));
        }

        int item = 1;
        for (const auto kind : TimingNames::allTransitions) kindBox.addItem(TimingNames::transitionTitle(kind), item++);
        kindBox.setTitle("Transition kind");
        kindBox.onChange = [this]
        {
            if (kindBox.getSelectedId() <= 0 || shown.isEmpty()) return;
            const auto kind = TimingNames::allTransitions[(size_t)juce::jlimit(0, TimingNames::transitionCount - 1, kindBox.getSelectedId() - 1)];
            context.project.beginTransaction("Change a transition");
            context.project.setTransitionProperty(shown, TimingIds::kind, TimingNames::transitionKind(kind));
        };
        content.addChildComponent(kindBox);

        for (auto* slider : { &lengthSlider, &strengthSlider, &directionSlider })
        {
            styleSlider(*slider);
            slider->onDragStart = [this] { context.project.beginGesture("Transition settings"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
            content.addChildComponent(slider);
        }
        lengthSlider.setRange(0.1, 4.0, 0.01);
        lengthSlider.setSkewFactorFromMidPoint(0.8);
        lengthSlider.setDoubleClickReturnValue(true, 0.6);
        lengthSlider.textFromValueFunction = [](double value) { return juce::String(value, 2) + " s"; };
        lengthSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        lengthSlider.setTooltip("How long it takes (never longer than the clips it joins allow)");
        lengthSlider.onValueChange = [this] { set(TimingIds::duration, lengthSlider.getValue()); };
        strengthSlider.setRange(0.0, 2.0, 0.01);
        strengthSlider.setDoubleClickReturnValue(true, 1.0);
        strengthSlider.textFromValueFunction = [](double value) { return percent(value); };
        strengthSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        strengthSlider.onValueChange = [this] { set(TimingIds::amount, (float)strengthSlider.getValue()); };
        directionSlider.setRange(-180.0, 180.0, 1.0);
        directionSlider.setDoubleClickReturnValue(true, 0.0);
        directionSlider.textFromValueFunction = [](double value)
        {
            return arrowFor(value) + " " + juce::String(juce::roundToInt(value)) + juce::String::fromUTF8("\xc2\xb0");
        };
        directionSlider.valueFromTextFunction = [](const juce::String& text) { return text.retainCharacters("-0123456789.").getDoubleValue(); };
        directionSlider.setTooltip("Which way it travels: 0 is to the right, 90 down, 180 to the left, -90 up");
        directionSlider.onValueChange = [this] { set(TimingIds::direction, (float)directionSlider.getValue()); };
        for (auto* slider : { &lengthSlider, &strengthSlider, &directionSlider }) slider->updateText();

        LyricTheme::setStyle(playButton, LyricTheme::ButtonStyle::secondary, "play");
        LyricTheme::setStyle(removeButton, LyricTheme::ButtonStyle::quiet, "close");
        playButton.setTooltip("Plays from just before it");
        playButton.onClick = [this]
        {
            if (const auto view = shownView())
            {
                context.seek(juce::jmax(0.0, view->begin - 0.6));
                if (auto* app = context.host(); app != nullptr && app->canPlay() && !app->isPlaying()) app->setPlaying(true);
            }
        };
        removeButton.onClick = [this]
        {
            if (shown.isEmpty()) return;
            context.project.beginTransaction("Remove a transition");
            context.project.removeTransition(shown);
            context.pruneSelection();
        };
        content.addChildComponent(playButton);
        content.addChildComponent(removeButton);
        refresh();
    }

    void refresh()
    {
        const auto transition = context.project.findTransition(context.getSelectedTransition());
        shown = transition.isValid() ? transition[id].toString() : juce::String();
        const bool any = shown.isNotEmpty();
        for (auto* component : std::initializer_list<juce::Component*> { &kindBox, &lengthSlider, &strengthSlider, &playButton, &removeButton })
            component->setVisible(any);
        if (any && !dragging)
        {
            const auto kind = TimingNames::transitionKind(transition[TimingIds::kind].toString());
            int index = 0;
            for (size_t i = 0; i < std::size(TimingNames::allTransitions); ++i)
                if (TimingNames::allTransitions[i] == kind) index = (int)i;
            kindBox.setSelectedId(index + 1, juce::dontSendNotification);
            lengthSlider.setValue((double)transition.getProperty(TimingIds::duration, 0.6), juce::dontSendNotification);
            strengthSlider.setValue((double)transition.getProperty(TimingIds::amount, 1.0f), juce::dontSendNotification);
            directionSlider.setValue((double)transition.getProperty(TimingIds::direction, 0.0f), juce::dontSendNotification);
            directionSlider.setVisible(usesDirection(kind));
            strengthTitle = strengthName(kind);
        }
        else if (!any) directionSlider.setVisible(false);
        for (auto& tile : tiles) tile->repaint();
        layOut();
        content.repaint();
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        layOut();
    }

private:
    class Content final : public juce::Component
    {
    public:
        std::function<void(juce::Graphics&)> painter;
        void paint(juce::Graphics& g) override { if (painter) painter(g); }
    };

    TimingContext& context;
    juce::Viewport viewport;
    Content content;
    std::vector<std::unique_ptr<TransitionTile>> tiles;
    juce::ComboBox kindBox;
    NonScrollSlider lengthSlider, strengthSlider, directionSlider;
    juce::TextButton playButton { "Play it" }, removeButton { "Remove" };
    juce::String shown, strengthTitle { "Strength" };
    bool dragging = false;
    int settingsTop = 0, tilesTop = 0, hintTop = 0, entrancesTop = -1;

    // The shown transition as it plays (none when its clips no longer meet).
    std::optional<TransitionView> shownView() const
    {
        const auto snapshot = context.processor.getSnapshot();
        for (const auto& view : snapshot->transitions)
            if (view.id == shown) return view;
        return std::nullopt;
    }

    void set(const juce::Identifier& property, const juce::var& value)
    {
        if (shown.isEmpty()) return;
        if (!dragging) context.project.beginTransaction("Transition settings");
        context.project.setTransitionProperty(shown, property, value);
    }

    void layOut()
    {
        const int width = juce::jmax(120, viewport.getMaximumVisibleWidth());
        int y = 8;
        // A transition selected: its settings first.
        settingsTop = y;
        if (shown.isNotEmpty())
        {
            y += sectionHeight + 24;
            const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
            kindBox.setBounds(controlX, y + 4, controlWidth, rowHeight - 8);
            y += rowHeight;
            lengthSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
            strengthSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
            if (directionSlider.isVisible())
            {
                directionSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
                y += rowHeight;
            }
            auto buttons = juce::Rectangle<int>(pad, y + 6, width - pad * 2, 30);
            playButton.setBounds(buttons.removeFromLeft(110));
            removeButton.setBounds(buttons.removeFromRight(110));
            y += 50;
        }
        // Then the transitions, to drag onto the timeline.
        tilesTop = y;
        y += 58;
        const int columns = width >= 300 ? 2 : 1;
        const int tileWidth = (width - pad * 2 - (columns - 1) * 8) / columns;
        const int tileHeight = juce::roundToInt((float)(tileWidth - 14) * 9.0f / 16.0f) + 50;
        // The general ones, then those made for subjects entering, under a heading of their own.
        int placed = 0;
        entrancesTop = -1;
        for (size_t i = 0; i < tiles.size(); ++i)
        {
            if (TimingNames::isEntrance(TimingNames::allTransitions[i]) && entrancesTop < 0)
            {
                y += (placed + columns - 1) / columns * (tileHeight + 8) + 8;
                entrancesTop = y;
                y += sectionHeight + 34;
                placed = 0;
            }
            const int column = placed % columns, row = placed / columns;
            tiles[i]->setBounds(pad + column * (tileWidth + 8), y + row * (tileHeight + 8), tileWidth, tileHeight);
            ++placed;
        }
        y += (placed + columns - 1) / columns * (tileHeight + 8) + 8;
        if (shown.isEmpty()) y += 50; // The hint about selecting one.
        hintTop = y - 50;
        content.setSize(width, y);
        content.painter = [this, width](juce::Graphics& g) { paintContent(g, width); };
    }

    void paintContent(juce::Graphics& g, int width)
    {
        if (shown.isNotEmpty())
        {
            const int y = settingsTop;
            drawSection(g, { pad, y, width - pad * 2, sectionHeight }, "SELECTED TRANSITION");
            const auto transition = context.project.findTransition(shown);
            const auto nameOf = [this](const juce::String& clipId)
            {
                return clipId.isEmpty() ? juce::String("nothing") : context.clipName(context.project.findClip(clipId)).quoted();
            };
            juce::String between = "From " + nameOf(transition[TimingIds::from].toString()) + " to " + nameOf(transition[TimingIds::to].toString());
            if (const auto view = shownView())
            {
                const double wanted = (double)transition.getProperty(TimingIds::duration, 0.6);
                const double actual = view->finish - view->begin;
                if (actual < wanted - 0.005) between << " (" << TimingUI::length(actual) << ": as long as the clips allow)";
            }
            else between << " (unused: the clips no longer meet)";
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText(between, pad, y + sectionHeight, width - pad * 2, 22, juce::Justification::centredLeft, 1, 0.85f);
            int rowY = y + sectionHeight + 24;
            for (const auto& title : juce::StringArray { "Kind", "Length", strengthTitle })
            {
                drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, title);
                rowY += rowHeight;
            }
            if (directionSlider.isVisible()) drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, "Direction");
        }
        drawSection(g, { pad, tilesTop, width - pad * 2, sectionHeight }, "TRANSITIONS");
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        g.drawFittedText("Drag one onto the timeline: onto the cut between two clips that touch (or two lyric lines), or onto a "
                         "clip's first or last moment to bring it in from nothing or take it out.",
                         pad, tilesTop + sectionHeight, width - pad * 2, 30, juce::Justification::topLeft, 2);
        if (entrancesTop >= 0)
        {
            drawSection(g, { pad, entrancesTop, width - pad * 2, sectionHeight }, "FOR SUBJECTS ENTERING");
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText("Made for a cut-out: drag one onto its first moment to bring it in, or onto its last to take it out (it plays in reverse).",
                             pad, entrancesTop + sectionHeight, width - pad * 2, 30, juce::Justification::topLeft, 2);
        }
        if (shown.isEmpty())
        {
            g.setColour(LyricTheme::subtle);
            g.drawFittedText("Click a transition on the timeline to set its length, strength and direction.",
                             pad, hintTop + 8, width - pad * 2, 32, juce::Justification::topLeft, 2);
        }
    }
};

// --- The window --------------------------------------------------------------------------------------------------

ClipWindow::ClipWindow(TimingContext& c) : context(c)
{
    setTitle("Clip window");
    effects = std::make_unique<EffectsPage>(*this, context);
    transitions = std::make_unique<TransitionsPage>(context);
    addAndMakeVisible(*effects);
    addChildComponent(*transitions);
    tabs.onChange = [this](int tab) { showTab(tab); };
    addAndMakeVisible(tabs);
    effects->design.onPickColour = [this](const ColourSpec& spec) { if (onPickColour) onPickColour(spec); };
    effects->design.onNotice = [this](const juce::String& text) { context.notice(text); };
    effects->design.onCustomFontSelected = [this](const juce::File& file) { context.processor.setCustomFontPath(file.getFullPathName()); };
    context.project.addChangeListener(this);
    context.addChangeListener(this);
}

ClipWindow::~ClipWindow()
{
    context.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

DesignPanel& ClipWindow::getDesignPanel() { return effects->design; }

void ClipWindow::focusSearch()
{
    showTab(effectsTab);
    effects->focusSearch();
}

void ClipWindow::showTab(int tab)
{
    tabs.setCurrent(tab);
    effects->setVisible(tab == effectsTab);
    transitions->setVisible(tab == transitionsTab);
}

void ClipWindow::setPlayhead(double seconds)
{
    if (seconds == context.processor.getEditPlayhead()) return;
    context.processor.setEditPlayhead(seconds);
    effects->playheadMoved();
}

void ClipWindow::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context)
    {
        effects->selectionChanged();
        transitions->refresh();
    }
    else
    {
        effects->projectChanged();
        transitions->refresh();
    }
    const int count = context.getChosenClips().size();
    tabs.setDetail(effectsTab, count > 1 ? juce::String(count) : juce::String());
}

void ClipWindow::setTabsShown(bool shown)
{
    tabsShown = shown;
    tabs.setVisible(shown);
    resized();
    repaint();
}

void ClipWindow::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    if (!tabsShown) return;
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(0, headerHeight - 1, getWidth(), 1);
}

void ClipWindow::resized()
{
    auto bounds = getLocalBounds();
    if (tabsShown) tabs.setBounds(bounds.removeFromTop(headerHeight));
    effects->setBounds(bounds);
    transitions->setBounds(bounds);
}
