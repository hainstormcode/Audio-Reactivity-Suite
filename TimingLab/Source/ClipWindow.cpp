#include "ClipWindow.h"
#include "AppHost.h"
#include "ColourPicker.h"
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
        case TransitionKind::channel: return "A TV channel change: static, a roll, a flash";
        case TransitionKind::tear: return "The picture tears like a worn tape, into the next";
        case TransitionKind::watercolor: return "Wet paint soaks the next clip in, with a ragged edge";
        case TransitionKind::chalk: return "A crime-scene chalk line traces the subject, then it fills in from the line: noir and true-crime intros";
        case TransitionKind::silkscreen: return "Pulled as a pop-art screen print, ink by ink into register, then the photo";
        case TransitionKind::rotoscope: return "A boiling pencil sketch, hatched with flat colour, then real: the 80s rotoscoped music video";
        case TransitionKind::smoke: return "Curling smoke rises and condenses into the subject from its feet up: a genie, a demon";
        case TransitionKind::pixelSort: return "Its columns drip down pixel-sorted and settle into the picture: glitch art";
        case TransitionKind::neon: return "Its outline buzzes on as a neon tube, then lights it from within: night, synthwave";
        case TransitionKind::stainedGlass: return "Leaded stained glass of it, lit pane by pane as dawn passes, then the photo: a sacred reveal";
        case TransitionKind::chrono: return "It arrives in sepia stroboscopic exposures, Muybridge-style, that collapse into it: dancers, athletes";
        case TransitionKind::hologram: return "Beamed up from an emitter at its feet in flickering cyan scanlines, then solid: sci-fi calls";
        case TransitionKind::rorschach: return "A mirrored ink blot spreads from its middle line, then resolves into it: psychological thrillers";
        case TransitionKind::terminal: return "Typed in as green ASCII characters row by row behind a cursor: hackers, computers";
        case TransitionKind::filmBurn: return "A hole burns open in the celluloid from deep inside it, the edge glowing: old film, memories";
        case TransitionKind::polaroid: return "It develops on an instant photo, murky to cold to warm colour, then the card goes: flashbacks";
        case TransitionKind::crossStitch: return "Embroidered in cross-stitches row by row up from its feet, then real: cosy, handmade";
        case TransitionKind::ransom: return "Scraps torn from magazines slap onto it, taped down, then flatten into it: zines, punk, kidnap thrillers";
        case TransitionKind::blueprint: return "Drafted on blueprint paper, guide lines, dimensions and hatching, then the blue drains: heists, engineering";
        case TransitionKind::ferrofluid: return "Iron filings swarm along field lines, spike into crowns and melt into glossy fluid: sci-fi, bass drops";
        case TransitionKind::shatter: return "Mirror shards spin in from all sides and lock together, cracks glowing, then heal: action, mind games";
        case TransitionKind::vhs: return "Warped, eaten tape: bleeding colour, tracking bars and static until the picture locks: found footage, the 90s";
        case TransitionKind::marbling: return "Ink drops of its colours bloom on water and are combed into marbling, then settle into it: art house, dreams";
        case TransitionKind::lightning: return "Arcs crawl over it, strikes flash it white and burn branching figures in it: power-ups, drops, heroes";
        case TransitionKind::frost: return "Ice crystals branch in from its edges until it is frosted glass, then it thaws, beads running: winter, cold";
        case TransitionKind::chrome: return "A pool of mercury rises up it, rippling and reflecting, then turns into its colour: robots, cold glamour";
        case TransitionKind::thermal: return "Seen through a heat camera, heat spreading from its core under sensor noise, then real: surveillance, hunters";
        case TransitionKind::dissolve:
        default: return "The next clip fades in over the last";
    }
}

bool usesDirection(TransitionKind kind)
{
    return kind == TransitionKind::watercolor
        || kind == TransitionKind::silkscreen || kind == TransitionKind::stainedGlass
        || kind == TransitionKind::chrono
        || kind == TransitionKind::blueprint || kind == TransitionKind::marbling;
}

juce::String strengthName(TransitionKind kind)
{
    switch (kind)
    {
        case TransitionKind::channel: return "Static";
        case TransitionKind::tear: return "Tearing";
        case TransitionKind::watercolor: return "Bleed";
        case TransitionKind::chalk: return "Chalk";
        case TransitionKind::silkscreen: return "Dot size";
        case TransitionKind::rotoscope: return "Boil";
        case TransitionKind::smoke: return "Spread";
        case TransitionKind::pixelSort: return "Sorting";
        case TransitionKind::neon: return "Tube";
        case TransitionKind::stainedGlass: return "Panes";
        case TransitionKind::chrono: return "Distance";
        case TransitionKind::hologram: return "Glitch";
        case TransitionKind::rorschach: return "Spread";
        case TransitionKind::terminal: return "Characters";
        case TransitionKind::filmBurn: return "Burn";
        case TransitionKind::polaroid: return "Chemicals";
        case TransitionKind::crossStitch: return "Stitch size";
        case TransitionKind::ransom: return "Scrap size";
        case TransitionKind::blueprint: return "Detail";
        case TransitionKind::ferrofluid: return "Spikes";
        case TransitionKind::shatter: return "Shards";
        case TransitionKind::vhs: return "Damage";
        case TransitionKind::marbling: return "Combing";
        case TransitionKind::lightning: return "Arcs";
        case TransitionKind::frost: return "Crystals";
        case TransitionKind::chrome: return "Ripples";
        case TransitionKind::thermal: return "Noise";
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
    }
}
}

// --- A video clip's key ------------------------------------------------------------------------------------------

// Clip Effects > Key: a colour of the selected video clips made see-through
// (a green or blue screen), ChromaKey.h. Its colour is picked off the
// preview (the eyedropper), or chosen.
class ClipWindow::KeySettings final : public juce::Component
{
public:
    explicit KeySettings(TimingContext& c) : context(c)
    {
        setTitle("Key");
        LyricTheme::setStyle(onButton, LyricTheme::ButtonStyle::toggle);
        onButton.setClickingTogglesState(false);
        onButton.setTooltip("Make a colour of the clip see-through (a green or blue screen): what is under it shows there");
        onButton.onClick = [this]
        {
            auto key = current();
            key.on = !key.on;
            apply(key, key.on ? "Key out a colour" : "Stop keying");
        };
        addAndMakeVisible(onButton);
        swatch.colourNow = [this] { return current().colour; };
        swatch.setTooltip("The colour made see-through: click for green, blue or any colour");
        swatch.onClick = [this] { showColourMenu(); };
        swatch.onMenu = [this] { showColourMenu(); };
        addAndMakeVisible(swatch);
        LyricTheme::setStyle(pickButton, LyricTheme::ButtonStyle::secondary);
        pickButton.setTooltip("Then click the colour on the preview (the screen behind the subject); Escape: not");
        pickButton.onClick = [this] { if (context.pickKeyColour) context.pickKeyColour(); };
        addAndMakeVisible(pickButton);
        const struct { const char* title; const char* tip; } rowInfo[] {
            { "Tolerance", "How far from the key colour a colour still goes: raise it until the screen is gone, lower it if the subject thins" },
            { "Softness", "How soft the edge is: colours a little past the tolerance fade, rather than cut off" },
            { "Spill", "Takes the key colour's tint out of what stays (the green on hair and edges a green screen throws)" } };
        for (const auto& info : rowInfo)
        {
            auto slider = std::make_unique<NonScrollSlider>();
            styleSlider(*slider);
            slider->setTitle(info.title);
            slider->setTooltip(info.tip);
            slider->setRange(0.0, 1.0, 0.001);
            slider->textFromValueFunction = [](double value) { return percent(value); };
            slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
            slider->onDragStart = [this] { context.project.beginGesture("Key"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
            slider->onValueChange = [this] { applySliders(); };
            addAndMakeVisible(*slider);
            rows.push_back(std::move(slider));
        }
        const ChromaKeySettings plain;
        rows[toleranceRow]->setDoubleClickReturnValue(true, plain.tolerance);
        rows[softnessRow]->setDoubleClickReturnValue(true, plain.softness);
        rows[spillRow]->setDoubleClickReturnValue(true, plain.spill);
    }

    // The video clips it keys: those selected (cut-outs too).
    juce::StringArray targets() const
    {
        juce::StringArray ids;
        for (const auto& clipId : context.getChosenClips())
        {
            const auto clip = context.project.findClip(clipId);
            if (clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::video) ids.addIfNotAlreadyThere(clipId);
        }
        return ids;
    }

    void refresh()
    {
        if (dragging) return;
        const auto key = current();
        onButton.setButtonText(key.on ? "Keying on" : "Key out a colour");
        onButton.setToggleState(key.on, juce::dontSendNotification);
        rows[toleranceRow]->setValue(key.tolerance, juce::dontSendNotification);
        rows[softnessRow]->setValue(key.softness, juce::dontSendNotification);
        rows[spillRow]->setValue(key.spill, juce::dontSendNotification);
        for (auto& row : rows) row->setEnabled(key.on);
        swatch.repaint();
        resized();
        repaint();
    }

    int getIdealHeight() const { return sectionHeight + rowHeight * 5 + 6; }

    void paint(juce::Graphics& g) override
    {
        int y = 0;
        const int width = getWidth() - pad * 2;
        drawSection(g, { pad, y, width, sectionHeight }, "KEY");
        y += sectionHeight;
        for (const auto* title : { "Key", "Colour", "Tolerance", "Softness", "Spill" })
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, title);
            y += rowHeight;
        }
    }

    void resized() override
    {
        int y = sectionHeight;
        const int controlX = pad + labelWidth, controlWidth = getWidth() - pad - controlX;
        onButton.setBounds(controlX + 2, y + 4, controlWidth - 4, rowHeight - 8);
        y += rowHeight;
        auto colourRow = juce::Rectangle<int>(controlX, y + 2, controlWidth, rowHeight - 4);
        pickButton.setBounds(colourRow.removeFromRight(juce::jmin(64, colourRow.getWidth() / 3)).reduced(2, 2));
        swatch.setBounds(colourRow.reduced(2, 0));
        y += rowHeight;
        for (auto& row : rows)
        {
            row->setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
        }
    }

private:
    enum RowIndex { toleranceRow, softnessRow, spillRow };
    TimingContext& context;
    juce::TextButton onButton { "Key out a colour" }, pickButton { "Pick" };
    ColourSwatchButton swatch;
    std::vector<std::unique_ptr<NonScrollSlider>> rows;
    bool dragging = false;

    ChromaKeySettings current() const
    {
        return TimingProject::clipKey(context.project.findClip(targets()[0]));
    }

    // `key` on every clip it keys (each keeps what `change` does not touch).
    void applyEach(const std::function<void(ChromaKeySettings&)>& change, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets())
        {
            auto key = TimingProject::clipKey(context.project.findClip(clipId));
            change(key);
            context.project.setClipKey(clipId, key);
        }
    }
    void apply(const ChromaKeySettings& wanted, const juce::String& step)
    {
        applyEach([&wanted](ChromaKeySettings& key) { key.on = wanted.on; }, step);
    }
    void applySliders()
    {
        const float tolerance = (float)rows[toleranceRow]->getValue(), softness = (float)rows[softnessRow]->getValue(),
                    spill = (float)rows[spillRow]->getValue();
        applyEach([=](ChromaKeySettings& key)
        {
            key.tolerance = tolerance;
            key.softness = softness;
            key.spill = spill;
        }, "Key");
    }
    void setColour(juce::Colour colour, const juce::String& step)
    {
        applyEach([colour](ChromaKeySettings& key)
        {
            key.colour = colour;
            key.on = true; // (A colour chosen: keyed with it.)
        }, step);
    }

    void showColourMenu()
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Green screen");
        menu.addItem(2, "Blue screen");
        menu.addItem(3, "Pick from the preview...");
        menu.addItem(4, "Choose a colour...");
        juce::Component::SafePointer<KeySettings> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&swatch), [safe](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 1) safe->setColour(juce::Colour(0xff00b140), "Key: green screen");
            else if (choice == 2) safe->setColour(juce::Colour(0xff0047bb), "Key: blue screen");
            else if (choice == 3) { if (safe->context.pickKeyColour) safe->context.pickKeyColour(); }
            else safe->chooseColour();
        });
    }

    // Any colour: JUCE's colour selector in a call-out, live while it is open (one Undo).
    class Chooser final : public juce::ColourSelector
    {
    public:
        explicit Chooser(KeySettings& owner)
            : juce::ColourSelector(juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders
                                   | juce::ColourSelector::showColourAtTop),
              settings(&owner), project(owner.context.project), clips(owner.targets())
        {
            setCurrentColour(owner.current().colour, juce::dontSendNotification);
            setSize(280, 320);
            project.beginGesture("Key colour");
        }
        ~Chooser() override { project.endGesture(); }
        void changed()
        {
            const auto colour = getCurrentColour().withAlpha((juce::uint8)255);
            for (const auto& clipId : clips)
            {
                auto key = TimingProject::clipKey(project.findClip(clipId));
                key.colour = colour;
                key.on = true;
                project.setClipKey(clipId, key);
            }
            if (settings != nullptr) settings->refresh();
        }

    private:
        juce::Component::SafePointer<KeySettings> settings;
        ::TimingProject& project;
        const juce::StringArray clips; // (The clips selected as it opened.)
    };
    struct ChooserListener final : juce::ChangeListener
    {
        void changeListenerCallback(juce::ChangeBroadcaster* source) override
        {
            if (auto* chooser = dynamic_cast<Chooser*>(source)) chooser->changed();
        }
    } chooserListener;

    void chooseColour()
    {
        auto chooser = std::make_unique<Chooser>(*this);
        chooser->addChangeListener(&chooserListener);
        juce::CallOutBox::launchAsynchronously(std::move(chooser), swatch.getScreenBounds(), nullptr);
    }
};

// --- A video clip's playback ---------------------------------------------------------------------------------------

class ClipWindow::ClipSettings final : public juce::Component
{
public:
    explicit ClipSettings(TimingContext& c) : context(c)
    {
        setTitle("Playback");
        const struct { const char* title; const char* tip; } rowInfo[] {
            { "Speed", "How fast the clip plays (its length follows)" },
            { "In point", "Where in its file the clip starts" },
            { "Out point", "Where in its file the clip ends (all the way: the file's end)" } };
        for (const auto& info : rowInfo)
        {
            auto slider = std::make_unique<NonScrollSlider>();
            styleSlider(*slider);
            slider->setTitle(info.title);
            slider->setTooltip(info.tip);
            slider->onDragStart = [this] { context.project.beginGesture("Clip settings"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
            addAndMakeVisible(*slider);
            rows.push_back(std::move(slider));
        }
        auto& speed = *rows[speedRow];
        speed.setRange(0.1, 8.0, 0.01);
        speed.setSkewFactorFromMidPoint(1.0);
        speed.setDoubleClickReturnValue(true, 1.0);
        speed.textFromValueFunction = [](double value) { return juce::String(value, 2) + "x"; };
        speed.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        speed.onValueChange = [this] { applySpeed(rows[speedRow]->getValue()); };
        for (const int index : { (int)inRow, (int)outRow })
        {
            auto& slider = *rows[(size_t)index];
            slider.setRange(0.0, 1.0, 0.0);
            slider.textFromValueFunction = [this, index](double value)
            {
                if (index == outRow && value >= rows[(size_t)index]->getMaximum() - 1.0e-3) return juce::String("End");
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
        for (auto& row : rows) row->updateText();
        for (auto* button : { &holdButton, &loopButton })
        {
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            addAndMakeVisible(button);
        }
        holdButton.setTooltip("When its file runs out, it holds the last frame until the next clip");
        loopButton.setTooltip("When its file runs out, it plays again from its in point until the next clip");
        holdButton.onClick = [this] { apply(TimingIds::loop, false, "Hold the last frame"); };
        loopButton.onClick = [this] { apply(TimingIds::loop, true, "Loop the clip"); };
    }

    // The video clips the settings edit: those selected.
    juce::StringArray targets() const
    {
        juce::StringArray ids;
        for (const auto& clipId : context.getChosenClips())
        {
            const auto clip = context.project.findClip(clipId);
            if (clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::video) ids.addIfNotAlreadyThere(clipId);
        }
        return ids;
    }

    void refresh()
    {
        if (dragging) return;
        const auto ids = targets();
        const auto clip = context.project.findClip(ids[0]);
        if (!clip.isValid()) return;
        const double duration = juce::jmax(0.05, TimingProject::mediaInfo(context.mediaOf(clip)).duration);
        rows[speedRow]->setValue((double)clip.getProperty(TimingIds::speed, 1.0), juce::dontSendNotification);
        auto& in = *rows[inRow];
        auto& out = *rows[outRow];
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

    int getIdealHeight() const { return sectionHeight + rowHeight * 4 + 6; }

    void paint(juce::Graphics& g) override
    {
        int y = 0;
        const int width = getWidth() - pad * 2;
        drawSection(g, { pad, y, width, sectionHeight }, "PLAYBACK");
        y += sectionHeight;
        for (const auto* title : { "Speed", "At its end", "In point", "Out point" })
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, title);
            y += rowHeight;
        }
    }

    void resized() override
    {
        int y = sectionHeight;
        const int controlX = pad + labelWidth, controlWidth = getWidth() - pad - controlX;
        rows[speedRow]->setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        auto endRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
        holdButton.setBounds(endRow.removeFromLeft(endRow.getWidth() * 3 / 5).reduced(2, 0));
        loopButton.setBounds(endRow.reduced(2, 0));
        y += rowHeight;
        for (const int index : { (int)inRow, (int)outRow })
        {
            rows[(size_t)index]->setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
        }
    }

private:
    enum RowIndex { speedRow, inRow, outRow };
    TimingContext& context;
    std::vector<std::unique_ptr<NonScrollSlider>> rows;
    juce::TextButton holdButton { "Hold last frame" }, loopButton { "Loop" };
    bool dragging = false;

    void apply(const juce::Identifier& property, const juce::var& value, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets()) context.project.setClipProperty(clipId, property, value);
    }

    // A video clip's linked sound (Use its audio) follows Speed and the in
    // and out points as it follows a stretch or a trim on the timeline: at
    // the same pace, from the same moment of its file, and still ending
    // with the video where it did.
    struct Sound
    {
        juce::String clipId;
        double in = 0.0, out = -1.0, speed = 1.0, duration = 0.0;
        bool endsWithVideo = false;
    };
    std::vector<Sound> linkedSounds(const juce::String& clipId) const
    {
        std::vector<Sound> sounds;
        const double videoEnd = shownEnd(clipId);
        for (const auto& other : context.project.linkedClips(clipId))
        {
            const auto clip = context.project.findClip(other);
            if (!clip.isValid() || TimingProject::kindOf(clip.getParent()) != LayerKind::audio) continue;
            Sound sound;
            sound.clipId = other;
            sound.in = juce::jmax(0.0, (double)clip.getProperty(TimingIds::in, 0.0));
            sound.out = (double)clip.getProperty(TimingIds::out, -1.0);
            sound.speed = juce::jmax(0.01, (double)clip.getProperty(TimingIds::speed, 1.0));
            sound.duration = TimingProject::mediaInfo(context.mediaOf(clip)).duration;
            sound.endsWithVideo = videoEnd >= 0.0 && std::abs(shownEnd(other) - videoEnd) < 1.0e-3;
            sounds.push_back(sound);
        }
        return sounds;
    }
    // Where a clip ends on the timeline (-1: not on it).
    double shownEnd(const juce::String& clipId) const
    {
        if (const auto snapshot = context.processor.getSnapshot())
            for (const auto& layer : snapshot->layers)
                if (const int index = layer.clipIndex(clipId); index >= 0) return layer.clips[(size_t)index].end;
        return -1.0;
    }
    // After the video's change: a sound that ended with it ends with it still.
    void endWithVideo(const juce::String& clipId, const std::vector<Sound>& sounds)
    {
        if (std::none_of(sounds.begin(), sounds.end(), [](const Sound& s) { return s.endsWithVideo; })) return;
        const double videoEnd = shownEnd(clipId);
        for (const auto& sound : sounds)
        {
            const double start = (double)context.project.findClip(sound.clipId).getProperty(TimingIds::start, -1.0);
            if (sound.endsWithVideo && start >= 0.0 && videoEnd > start) context.project.setClipTiming(sound.clipId, start, videoEnd);
        }
    }

    void applySpeed(double value)
    {
        if (!dragging) context.project.beginTransaction("Clip speed");
        for (const auto& clipId : targets())
        {
            const auto sounds = linkedSounds(clipId);
            const double before = juce::jmax(0.01, (double)context.project.findClip(clipId).getProperty(TimingIds::speed, 1.0));
            context.project.setClipProperty(clipId, TimingIds::speed, value);
            // Its sound's speed changed by the same share (as a stretch's).
            for (const auto& sound : sounds)
                context.project.setClipProperty(sound.clipId, TimingIds::speed, juce::jlimit(0.05, 16.0, sound.speed * value / before));
            endWithVideo(clipId, sounds);
        }
    }

    void applyRange(int index)
    {
        auto& in = *rows[inRow];
        auto& out = *rows[outRow];
        if (!dragging) context.project.beginTransaction(index == inRow ? "Clip in point" : "Clip out point");
        for (const auto& clipId : targets())
        {
            const auto clip = context.project.findClip(clipId);
            const double duration = TimingProject::mediaInfo(context.mediaOf(clip)).duration;
            const double speed = juce::jmax(0.01, (double)clip.getProperty(TimingIds::speed, 1.0));
            const auto sounds = linkedSounds(clipId);
            if (index == inRow)
            {
                const double currentIn = juce::jmax(0.0, (double)clip.getProperty(TimingIds::in, 0.0));
                const double currentOut = (double)clip.getProperty(TimingIds::out, -1.0);
                const double limit = (currentOut >= 0.0 ? currentOut : duration) - 0.05;
                const double wanted = juce::jlimit(0.0, juce::jmax(0.0, limit), in.getValue());
                // On the timeline's clock: its sound's in point moves by as
                // much (at its own speed), no further than its file allows,
                // and the video's no further than its sound can follow.
                double delta = (wanted - currentIn) / speed;
                for (const auto& sound : sounds)
                {
                    const double soundLimit = sound.out >= 0.0 ? sound.out - 0.05 : sound.duration > 0.0 ? sound.duration - 0.05 : 1.0e9;
                    const double lowest = -sound.in / sound.speed;
                    delta = juce::jlimit(lowest, juce::jmax(lowest, (soundLimit - sound.in) / sound.speed), delta);
                }
                context.project.setClipProperty(clipId, TimingIds::in, sounds.empty() ? wanted : juce::jmax(0.0, currentIn + delta * speed));
                for (const auto& sound : sounds)
                    context.project.setClipProperty(sound.clipId, TimingIds::in, juce::jmax(0.0, sound.in + delta * sound.speed));
            }
            else
            {
                const double value = out.getValue();
                const double currentIn = (double)clip.getProperty(TimingIds::in, 0.0);
                const bool toEnd = value >= out.getMaximum() - 1.0e-3;
                double newOut = toEnd ? -1.0 : juce::jmax(currentIn + 0.05, value);
                if (!sounds.empty() && duration > 0.0)
                {
                    // Its sound's out point moves by as much on the timeline's
                    // clock (to its file's end at most), and the video's no
                    // earlier than its sound's in point allows.
                    const double currentOut = (double)clip.getProperty(TimingIds::out, -1.0);
                    const double from = currentOut >= 0.0 ? juce::jmin(currentOut, duration) : duration;
                    double delta = ((newOut >= 0.0 ? newOut : duration) - from) / speed;
                    for (const auto& sound : sounds)
                    {
                        const double soundFrom = sound.out >= 0.0 ? sound.out : sound.duration;
                        if (soundFrom > 0.0) delta = juce::jmax(delta, (sound.in + 0.05 - soundFrom) / sound.speed);
                    }
                    const double moved = from + delta * speed;
                    newOut = moved >= duration - 1.0e-3 ? -1.0 : juce::jmax(currentIn + 0.05, moved);
                    for (const auto& sound : sounds)
                    {
                        const double soundFrom = sound.out >= 0.0 ? sound.out : sound.duration;
                        if (soundFrom <= 0.0) continue; // (Its file's length not known yet: left as it is.)
                        const double soundOut = soundFrom + delta * sound.speed;
                        context.project.setClipProperty(sound.clipId, TimingIds::out,
                                                        sound.duration > 0.0 && soundOut >= sound.duration - 1.0e-3 ? -1.0
                                                                                                                     : juce::jmax(sound.in + 0.05, soundOut));
                    }
                }
                context.project.setClipProperty(clipId, TimingIds::out, newOut);
            }
            endWithVideo(clipId, sounds);
        }
    }
};

// --- Position -------------------------------------------------------------------------------------------------

// Where the selected clips' pictures sit (any picture: a video clip, a
// cut-out, a lyric chunk): fit, position, size, stretch, rotation, opacity,
// flips and crop, each keyframed by its diamond. The preview's move tool
// edits the same settings by dragging.
class ClipWindow::PositionPage final : public juce::Component
{
public:
    explicit PositionPage(TimingContext& c) : context(c)
    {
        setTitle("Position");
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
        addAndMakeVisible(viewport);

        const struct { const char* title; FitChoice fit; const char* tip; } fits[] {
            { "Fill", FitChoice::fill, "Fill the frame (cropping what is over)" },
            { "Fit", FitChoice::fit, "All of the picture in the frame (bars where the shapes differ)" },
            { "Stretch", FitChoice::stretch, "Stretched to the frame's shape" } };
        for (const auto& choice : fits)
        {
            auto button = std::make_unique<juce::TextButton>(choice.title);
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            button->setClickingTogglesState(false);
            button->setTooltip(choice.tip);
            const auto name = TimingNames::fit(choice.fit == FitChoice::fill ? ClipFit::fill : choice.fit == FitChoice::fit ? ClipFit::fit : ClipFit::stretch);
            button->onClick = [this, name] { applyProperty(TimingIds::fit, name, "Clip fit"); };
            content.addAndMakeVisible(*button);
            fitButtons.push_back(std::move(button));
        }

        const auto percentText = [](double value) { return percent(value); };
        const auto percentValue = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        const auto degreesText = [](double value)
        {
            return juce::String(value, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + juce::String::fromUTF8("\xc2\xb0");
        };
        const struct
        {
            const char* param;
            const char* title;
            const char* tip;
            double low, high, step, reset;
            bool skewed, degrees;
        } rowInfo[] {
            { "x", "Position X", "Across the frame, from its centre (a share of the frame's width)", -1.0, 1.0, 0.001, 0.0, false, false },
            { "y", "Position Y", "Up or down the frame, from its centre (a share of the frame's height)", -1.0, 1.0, 0.001, 0.0, false, false },
            { "scale", "Scale", "How large the picture is, after its fit (both ways)", 0.05, 4.0, 0.001, 1.0, true, false },
            { "stretchX", "Width", "Stretches the picture across, over its scale", 0.05, 4.0, 0.001, 1.0, true, false },
            { "stretchY", "Height", "Stretches the picture up and down, over its scale", 0.05, 4.0, 0.001, 1.0, true, false },
            { "angle", "Rotation", "Turns the picture about its centre (clockwise)", -180.0, 180.0, 0.1, 0.0, false, true },
            { "alpha", "Opacity", "How see-through the picture is (100%: solid)", 0.0, 1.0, 0.001, 1.0, false, false },
            { "cropLeft", "Left", "Cuts off the picture's left side", 0.0, 0.95, 0.001, 0.0, false, false },
            { "cropRight", "Right", "Cuts off the picture's right side", 0.0, 0.95, 0.001, 0.0, false, false },
            { "cropTop", "Top", "Cuts off the picture's top", 0.0, 0.95, 0.001, 0.0, false, false },
            { "cropBottom", "Bottom", "Cuts off the picture's bottom", 0.0, 0.95, 0.001, 0.0, false, false } };
        for (const auto& info : rowInfo)
        {
            Row row;
            row.param = info.param;
            row.title = info.title;
            row.slider = std::make_unique<NonScrollSlider>();
            auto& slider = *row.slider;
            styleSlider(slider);
            slider.setTitle(info.title);
            slider.setTooltip(info.tip);
            slider.setRange(info.low, info.high, info.step);
            if (info.skewed) slider.setSkewFactorFromMidPoint(1.0);
            slider.setDoubleClickReturnValue(true, info.reset);
            if (info.degrees)
            {
                slider.textFromValueFunction = degreesText;
                slider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
            }
            else
            {
                slider.textFromValueFunction = percentText;
                slider.valueFromTextFunction = percentValue;
            }
            slider.onDragStart = [this] { context.project.beginGesture("Clip position"); dragging = true; };
            slider.onDragEnd = [this] { dragging = false; context.project.endGesture(); refresh(); };
            const juce::String param = info.param, title = info.title;
            slider.onValueChange = [this, param, title, &slider] { applyPlacement(param, (float)slider.getValue(), "Clip " + title.toLowerCase()); };
            content.addAndMakeVisible(slider);
            row.key = std::make_unique<KeyDiamond>();
            row.key->onClick = [this, param]
            {
                context.processor.toggleKeyframe(param);
                refresh();
            };
            content.addAndMakeVisible(*row.key);
            slider.updateText();
            rows.push_back(std::move(row));
        }

        for (auto* button : { &flipXButton, &flipYButton })
        {
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            button->setClickingTogglesState(false);
            content.addAndMakeVisible(button);
        }
        flipXButton.setTooltip("Mirrors the picture left to right");
        flipYButton.setTooltip("Mirrors the picture top to bottom");
        flipXButton.onClick = [this] { applyProperty(TimingIds::flipX, !flipXButton.getToggleState(), "Flip horizontally"); };
        flipYButton.onClick = [this] { applyProperty(TimingIds::flipY, !flipYButton.getToggleState(), "Flip vertically"); };

        for (auto* button : { &centreButton, &resetButton })
        {
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::quiet);
            content.addAndMakeVisible(button);
        }
        centreButton.setTooltip("Back to the middle of the frame");
        centreButton.onClick = [this]
        {
            context.project.beginTransaction("Centre the clip");
            for (const auto& clipId : targets())
            {
                context.processor.setPlacement(clipId, "x", 0.0f);
                context.processor.setPlacement(clipId, "y", 0.0f);
            }
            refresh();
        };
        resetButton.setTooltip("Filling the frame, at full size, centred, upright, solid, unflipped and uncropped (its keyframes go too)");
        resetButton.onClick = [this]
        {
            context.project.beginTransaction("Reset position");
            for (const auto& clipId : targets())
            {
                for (const auto& setting : Placement::settings())
                {
                    if (TimingProject::isKeyed(context.project.findClip(clipId), setting.id))
                        context.project.stopKeying(clipId, setting.id, setting.neutral);
                    context.project.setClipProperty(clipId, juce::Identifier(setting.id), setting.neutral);
                }
                context.project.setClipProperty(clipId, TimingIds::flipX, false);
                context.project.setClipProperty(clipId, TimingIds::flipY, false);
                if (TimingProject::kindOf(context.project.findClip(clipId).getParent()) == LayerKind::video)
                    context.project.setClipProperty(clipId, TimingIds::fit, "fill");
            }
            refresh();
        };
    }

    // The clips it edits: the selected ones with a picture, not on a locked track.
    juce::StringArray targets() const
    {
        juce::StringArray ids;
        for (const auto& clipId : context.getChosenClips())
        {
            const auto clip = context.project.findClip(clipId);
            if (clip.isValid() && TimingProject::kindOf(clip.getParent()) != LayerKind::audio && !(bool)clip.getParent()[TimingIds::locked])
                ids.addIfNotAlreadyThere(clipId);
        }
        return ids;
    }

    // Some chosen, all on locked tracks.
    bool onlyLocked() const
    {
        for (const auto& clipId : context.getChosenClips())
            if (const auto clip = context.project.findClip(clipId);
                clip.isValid() && TimingProject::kindOf(clip.getParent()) != LayerKind::audio && (bool)clip.getParent()[TimingIds::locked])
                return targets().isEmpty();
        return false;
    }

    void refresh()
    {
        const auto ids = targets();
        const auto clip = context.project.findClip(ids[0]);
        hasClip = clip.isValid();
        isVideo = hasClip && TimingProject::kindOf(clip.getParent()) == LayerKind::video;
        for (auto& button : fitButtons) button->setVisible(hasClip && isVideo);
        for (auto& row : rows)
        {
            row.slider->setVisible(hasClip);
            row.key->setVisible(hasClip);
        }
        for (auto* button : { &flipXButton, &flipYButton, &centreButton, &resetButton }) button->setVisible(hasClip);
        if (hasClip && !dragging)
        {
            const auto fitName = clip[TimingIds::fit].toString();
            for (size_t i = 0; i < fitButtons.size(); ++i)
                fitButtons[i]->setToggleState((i == 0 && (fitName == "fill" || fitName.isEmpty())) || (i == 1 && fitName == "fit")
                                                  || (i == 2 && fitName == "stretch"), juce::dontSendNotification);
            // (Keyframed: their values at the playhead.)
            const double at = context.processor.getEditPlayhead();
            for (auto& row : rows)
            {
                row.slider->setValue(context.project.keyedPlacement(clip, row.param, at), juce::dontSendNotification);
                row.key->setState(context.processor.keyframeState(row.param));
            }
            flipXButton.setToggleState((bool)clip[TimingIds::flipX], juce::dontSendNotification);
            flipYButton.setToggleState((bool)clip[TimingIds::flipY], juce::dontSendNotification);
        }
        layOut();
        content.repaint();
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        layOut();
    }

private:
    enum class FitChoice { fill, fit, stretch };
    struct Row
    {
        juce::String param, title;
        std::unique_ptr<NonScrollSlider> slider;
        std::unique_ptr<KeyDiamond> key;
    };
    class Content final : public juce::Component
    {
    public:
        explicit Content(PositionPage& page) : owner(page) {}
        void paint(juce::Graphics& g) override { owner.paintContent(g); }

    private:
        PositionPage& owner;
    };
    TimingContext& context;
    juce::Viewport viewport;
    Content content { *this };
    std::vector<std::unique_ptr<juce::TextButton>> fitButtons;
    std::vector<Row> rows;
    juce::TextButton flipXButton { "Horizontal" }, flipYButton { "Vertical" }, centreButton { "Centre" }, resetButton { "Reset position" };
    bool dragging = false, hasClip = false, isVideo = false;
    static constexpr int headerHeight = 58;
    static constexpr int cropFirst = 7; // Rows from here are the crop's.

    void applyPlacement(const juce::String& param, float value, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets()) context.processor.setPlacement(clipId, param, value);
        for (auto& row : rows) row.key->setState(context.processor.keyframeState(row.param));
    }

    void applyProperty(const juce::Identifier& property, const juce::var& value, const juce::String& step)
    {
        context.project.beginTransaction(step);
        for (const auto& clipId : targets()) context.project.setClipProperty(clipId, property, value);
        refresh();
    }

    // Where each row goes, from the top: the fit (video), the placement rows,
    // the flips, the crop's heading and rows, the buttons.
    void layOut()
    {
        const int width = juce::jmax(160, viewport.getMaximumVisibleWidth());
        const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
        int y = headerHeight;
        if (hasClip)
        {
            y += sectionHeight;
            if (isVideo)
            {
                auto fitRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
                const int fitWidth = fitRow.getWidth() / 3;
                for (auto& button : fitButtons) button->setBounds(fitRow.removeFromLeft(fitWidth).reduced(2, 0));
                y += rowHeight;
            }
            for (int i = 0; i < (int)rows.size(); ++i)
            {
                if (i == cropFirst)
                {
                    // The flips, then the crop.
                    auto flipRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
                    flipXButton.setBounds(flipRow.removeFromLeft(flipRow.getWidth() / 2).reduced(2, 0));
                    flipYButton.setBounds(flipRow.reduced(2, 0));
                    y += rowHeight + sectionHeight;
                }
                rows[(size_t)i].key->setBounds(controlX - 4, y + 8, 18, 20);
                rows[(size_t)i].slider->setBounds(controlX + 16, y + 3, controlWidth - 16, rowHeight - 6);
                y += rowHeight;
            }
            y += 6;
            auto buttons = juce::Rectangle<int>(pad, y, width - pad * 2, 30);
            centreButton.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2 - 3));
            buttons.removeFromLeft(6);
            resetButton.setBounds(buttons);
            y += 40;
        }
        content.setSize(width, juce::jmax(y + 40, viewport.getMaximumVisibleHeight()));
    }

    void paintContent(juce::Graphics& g)
    {
        const int width = content.getWidth() - pad * 2;
        // What it edits.
        const auto ids = targets();
        g.setFont(LyricTheme::Type::panelTitle());
        g.setColour(LyricTheme::text);
        const auto clip = context.project.findClip(ids[0]);
        juce::String what = "Select a clip";
        if (clip.isValid())
        {
            const auto kind = TimingProject::kindOf(clip.getParent());
            what = ids.size() > 1 ? juce::String(ids.size()) + " clips"
                 : kind == LayerKind::text ? "\"" + clip[TimingIds::text].toString().trim() + "\""
                 : TimingProject::isCutout(clip) ? juce::String("A cut-out")
                 : TimingProject::mediaFile(context.mediaOf(clip)).getFileNameWithoutExtension();
        }
        const bool locked = onlyLocked();
        if (locked) what = "On a locked track";
        g.drawFittedText(what, pad, 10, width, 22, juce::Justification::centredLeft, 1);
        g.setFont(LyricTheme::Type::caption());
        g.setColour(LyricTheme::subtle);
        g.drawFittedText(locked ? "Its track is locked: unlock it (the lock by its name on the timeline) to move it"
                         : clip.isValid() ? "Or drag it on the preview with the move tool (bottom left of the preview)"
                                          : "Click a clip on the timeline, or on the preview with the move tool",
                         pad, 32, width, 18, juce::Justification::centredLeft, 1);
        if (!hasClip) return;
        int y = headerHeight;
        drawSection(g, { pad, y, width, sectionHeight }, "PLACEMENT");
        y += sectionHeight;
        if (isVideo)
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, "Fit");
            y += rowHeight;
        }
        for (int i = 0; i < (int)rows.size(); ++i)
        {
            if (i == cropFirst)
            {
                drawRowLabel(g, { pad, y, width, rowHeight }, "Flip");
                y += rowHeight;
                drawSection(g, { pad, y, width, sectionHeight }, "CROP");
                y += sectionHeight;
            }
            drawRowLabel(g, { pad, y, width, rowHeight }, rows[(size_t)i].title);
            y += rowHeight;
        }
    }
};

// --- Clip Effects ---------------------------------------------------------------------------------------------

class ClipWindow::EffectsPage final : public juce::Component
{
public:
    EffectsPage(ClipWindow& window, TimingContext& c) : owner(window), context(c), content(*this), settings(c), key(c)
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
        content.addAndMakeVisible(key);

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
            // The pages with something for the clip's kind: a lyric chunk's are
            // Lyric Video Maker's, a visualizer clip's Audio Playground's
            // (its visualizers among them), a video clip's its light and lens.
            design.setFilter([kind](LookPage page)
                             {
                                 if (page == LookPage::quick) return kind == LayerKind::text; // (Input gain and the macros: a lyric chunk's.)
                                 if (!TimingLooks::isClipPage(page)) return false;
                                 for (const auto& control : lookControls)
                                     if (control.page == page && !control.hidden && TimingLooks::appliesTo(control, kind)) return true;
                                 return false;
                             },
                             [kind](const LookControl& control) { return TimingLooks::appliesTo(control, kind); });
        }
        design.refreshKeyframes();
        settings.refresh();
        key.refresh();
        layOut();
        content.repaint();
    }

    void projectChanged()
    {
        settings.refresh();
        key.refresh();
        design.refreshKeyframes();
        content.repaint();
    }

    void playheadMoved()
    {
        settings.refresh();
        key.refresh();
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
    KeySettings key;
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
        for (auto* component : std::initializer_list<juce::Component*> { &search, &settings, &key, &looksButton, &saveLookButton, &design })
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
        // A video clip's key (cut-outs too), after its playback.
        key.setVisible(!key.targets().isEmpty());
        if (key.isVisible())
        {
            key.setBounds(0, y, width, key.getIdealHeight());
            y += key.getHeight();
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
                      : kind == LayerKind::audio ? "Audio clip on " : kind == LayerKind::visualizer ? "Visualizer on "
                      : "Video clip on ") + layerName;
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
        if (onPicked) onPicked();
    }

    std::function<void()> onPicked; // Clicked with a transition selected: it changed to this one.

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

// A transition's colour: a swatch to click for a colour picker (right-click
// or double-click: the kind's own colour again).
class TransitionSwatch final : public juce::Button
{
public:
    TransitionSwatch() : juce::Button("Colour") {}
    juce::Colour colour;
    bool own = true;                    // The kind's own colour (none chosen).
    bool fromPicture = false;           // Its own colour comes from the picture.
    std::function<void(juce::Colour)> onPick;
    std::function<void()> onReset;

    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        auto box = getLocalBounds().toFloat().reduced(1.0f);
        auto chip = box.removeFromLeft(box.getHeight() * 1.6f);
        if (fromPicture && own)
        {
            juce::ColourGradient rainbow(juce::Colours::red, chip.getX(), 0, juce::Colours::blue, chip.getRight(), 0, false);
            rainbow.addColour(0.5, juce::Colours::lime);
            g.setGradientFill(rainbow);
        }
        else g.setColour(colour);
        g.fillRoundedRectangle(chip, 4.0f);
        g.setColour(over ? LyricTheme::borderStrong : LyricTheme::border);
        g.drawRoundedRectangle(chip.reduced(0.5f), 4.0f, 1.0f);
        g.setColour(own ? LyricTheme::muted : LyricTheme::text);
        g.setFont(LyricTheme::ui(11.5f));
        g.drawText(own ? (fromPicture ? juce::String("From the picture") : juce::String("Its own")) : "#" + colour.toDisplayString(false),
                   box.withTrimmedLeft(8.0f), juce::Justification::centredLeft);
    }

    void clicked(const juce::ModifierKeys& modifiers) override
    {
        if (modifiers.isPopupMenu()) { if (onReset) onReset(); return; }
        auto selector = std::make_unique<juce::ColourSelector>(juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders
                                                               | juce::ColourSelector::showColourspace);
        selector->setCurrentColour(colour.getAlpha() > 0 ? colour : juce::Colours::white, juce::dontSendNotification);
        selector->setSize(260, 280);
        struct Listener final : juce::ChangeListener
        {
            juce::Component::SafePointer<TransitionSwatch> owner;
            void changeListenerCallback(juce::ChangeBroadcaster* source) override
            {
                if (auto* s = dynamic_cast<juce::ColourSelector*>(source); s != nullptr && owner != nullptr && owner->onPick)
                    owner->onPick(s->getCurrentColour().withAlpha(1.0f));
            }
        };
        auto listener = std::make_shared<Listener>();
        listener->owner = this;
        selector->addChangeListener(listener.get());
        selector->getProperties().set("listener", juce::var(new ListenerHolder(listener)));
        juce::CallOutBox::launchAsynchronously(std::move(selector), getScreenBounds(), nullptr);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (onReset) onReset(); }

private:
    // Keeps the picker's listener alive as long as the picker.
    struct ListenerHolder final : juce::ReferenceCountedObject
    {
        explicit ListenerHolder(std::shared_ptr<juce::ChangeListener> l) : listener(std::move(l)) {}
        std::shared_ptr<juce::ChangeListener> listener;
    };
};

// Between the selected transition's settings and the list of transitions:
// a back arrow (to the list) or a forward one (back to its settings).
class TransitionNavButton final : public juce::Button
{
public:
    TransitionNavButton() : juce::Button("Transitions") { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    bool forward = false;

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.0f, 2.0f);
        if (over || down)
        {
            g.setColour(LyricTheme::elevated.withAlpha(down ? 1.0f : 0.7f));
            g.fillRoundedRectangle(bounds, 6.0f);
        }
        auto content = bounds.reduced(6.0f, 0.0f);
        const auto colour = over ? LyricTheme::text : LyricTheme::muted;
        auto arrow = forward ? content.removeFromRight(14.0f) : content.removeFromLeft(14.0f);
        LyricIcons::draw(g, forward ? "chevronRight" : "chevronLeft", arrow.withSizeKeepingCentre(14.0f, 14.0f), colour);
        content.removeFromLeft(forward ? 0.0f : 4.0f);
        g.setColour(colour);
        g.setFont(LyricTheme::ui(12.0f, true));
        g.drawText(getButtonText(), content, forward ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
    }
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
            // Picked from the list: it is that one now, and its settings show again.
            tile->onPicked = [this] { showList(false); };
            content.addChildComponent(*tile);
            tiles.push_back(std::move(tile));
        }

        // The selected one's settings and the list of transitions are apart:
        // the arrow goes from one to the other.
        navButton.onClick = [this] { showList(!listing); };
        content.addChildComponent(navButton);

        // Timing: how it moves through its length (every transition).
        for (int i = 0; i < (int)std::size(TimingNames::transitionTimingNames); ++i) timingBox.addItem(TimingNames::transitionTimingNames[i], i + 1);
        timingBox.setTitle("Transition timing");
        timingBox.setTooltip("How it moves through its length: as designed, or starting or ending slowly, or both, or starting fast");
        timingBox.onChange = [this] { if (timingBox.getSelectedId() > 0) set(TimingIds::timing, timingBox.getSelectedId() - 1); };
        content.addChildComponent(timingBox);
        // Colours: those its kind has (Silkscreen's inks and paper, the chalk, the tube...).
        for (int slot = 0; slot < (int)swatches.size(); ++slot)
        {
            auto& swatch = swatches[(size_t)slot];
            swatch.setTooltip("Click to choose this colour; right-click or double-click for the transition's own again");
            swatch.onPick = [this, slot](juce::Colour colour) { setColour(slot, colour); };
            swatch.onReset = [this, slot] { setColour(slot, juce::Colour()); };
            content.addChildComponent(swatch);
        }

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
        lengthSlider.onValueChange = [this] { set(TimingIds::duration, juce::jmin(lengthSlider.getValue(), longest())); };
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
        const auto previous = shown;
        shown = transition.isValid() ? transition[id].toString() : juce::String();
        // Another one selected: its settings (the list is a press of the arrow away).
        if (shown != previous)
        {
            listing = false;
            viewport.setViewPosition(0, 0);
        }
        const bool any = shown.isNotEmpty();
        const bool settings = any && !listing;
        for (auto* component : std::initializer_list<juce::Component*> { &lengthSlider, &strengthSlider, &playButton, &removeButton })
            component->setVisible(settings);
        for (auto& tile : tiles) tile->setVisible(!settings);
        navButton.setVisible(any);
        if (any)
        {
            const auto kind = TimingNames::transitionKind(transition[TimingIds::kind].toString());
            shownTitle = TimingNames::transitionTitle(kind);
            navButton.forward = listing;
            navButton.setButtonText(listing ? "Back to " + shownTitle : juce::String("All transitions"));
            navButton.setTitle(navButton.getButtonText());
            navButton.setTooltip(listing ? "Back to this transition's settings"
                                         : "The list of transitions: pick one to change this one to it");
            navButton.repaint();
        }
        if (any && !dragging)
        {
            const auto kind = TimingNames::transitionKind(transition[TimingIds::kind].toString());
            // (Never longer than its clips allow, so the length shown is the one it has.)
            lengthSlider.setValue(juce::jmin((double)transition.getProperty(TimingIds::duration, 0.6), longest()), juce::dontSendNotification);
            strengthSlider.setValue((double)transition.getProperty(TimingIds::amount, 1.0f), juce::dontSendNotification);
            directionSlider.setValue((double)transition.getProperty(TimingIds::direction, 0.0f), juce::dontSendNotification);
            directionSlider.setVisible(settings && usesDirection(kind));
            strengthTitle = strengthName(kind);
            timingBox.setSelectedId((int)transition.getProperty(TimingIds::timing, 0) + 1, juce::dontSendNotification);
            const auto own = TimingNames::transitionColours(kind);
            const auto palette = paletteOf(transition);
            colourTitles.clear();
            for (size_t slot = 0; slot < swatches.size(); ++slot)
            {
                auto& swatch = swatches[slot];
                swatch.setVisible(settings && slot < own.size());
                if (slot >= own.size()) continue;
                colourTitles.add(own[slot].name);
                swatch.own = palette[slot].getAlpha() == 0;
                swatch.fromPicture = own[slot].argb == 0;
                swatch.colour = TimingNames::transitionColour(palette, kind, (int)slot);
                swatch.setTitle(juce::String(own[slot].name) + " colour");
                swatch.repaint();
            }
        }
        if (!settings) directionSlider.setVisible(false);
        timingBox.setVisible(settings);
        if (!settings)
        {
            for (auto& swatch : swatches) swatch.setVisible(false);
            colourTitles.clear();
        }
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
    juce::ComboBox timingBox;
    TransitionNavButton navButton;
    std::array<TransitionSwatch, 4> swatches;
    juce::StringArray colourTitles;
    NonScrollSlider lengthSlider, strengthSlider, directionSlider;
    juce::TextButton playButton { "Play it" }, removeButton { "Remove" };
    juce::String shown, shownTitle, strengthTitle { "Strength" };
    bool dragging = false;
    bool listing = false; // A transition selected: the list of transitions instead of its settings.
    int settingsTop = 0, tilesTop = 0, hintTop = 0, entrancesTop = -1;

    // The shown transition as it plays (none when its clips no longer meet).
    std::optional<TransitionView> shownView() const
    {
        const auto snapshot = context.processor.getSnapshot();
        for (const auto& view : snapshot->transitions)
            if (view.id == shown) return view;
        return std::nullopt;
    }

    // The longest the shown one can be: its clips' bounds.
    double longest() const
    {
        const auto snapshot = context.processor.getSnapshot();
        const auto transition = context.project.findTransition(shown);
        if (snapshot == nullptr || !transition.isValid()) return 8.0;
        const int layer = snapshot->layerIndex(transition[TimingIds::layer].toString());
        if (layer < 0) return 8.0;
        const auto& view = snapshot->layers[(size_t)layer];
        return juce::jmax(0.04, longestTransition(view, view.clipIndex(transition[TimingIds::from].toString()),
                                                  view.clipIndex(transition[TimingIds::to].toString())));
    }

    void showList(bool shouldList)
    {
        listing = shouldList && shown.isNotEmpty();
        viewport.setViewPosition(0, 0);
        refresh();
    }

    static TimingNames::TransitionPalette paletteOf(const juce::ValueTree& transition)
    {
        TimingNames::TransitionPalette palette {};
        for (const auto& pair : juce::StringArray::fromTokens(transition[TimingIds::colours].toString(), " ", ""))
        {
            const int slot = pair.upToFirstOccurrenceOf(":", false, false).getIntValue();
            if (slot >= 0 && slot < (int)palette.size() && pair.containsChar(':'))
                palette[(size_t)slot] = juce::Colour((juce::uint32)pair.fromFirstOccurrenceOf(":", false, false).getHexValue64());
        }
        return palette;
    }

    // A colour chosen for a slot (transparent: the kind's own again).
    void setColour(int slot, juce::Colour colour)
    {
        const auto transition = context.project.findTransition(shown);
        if (!transition.isValid()) return;
        auto palette = paletteOf(transition);
        palette[(size_t)slot] = colour;
        juce::StringArray pairs;
        for (size_t i = 0; i < palette.size(); ++i)
            if (palette[i].getAlpha() > 0) pairs.add(juce::String((int)i) + ":" + palette[i].toString());
        // (A picker's drag is many changes: one undo step while it stays on this colour.)
        if (lastColourSlot != slot || juce::Time::getMillisecondCounter() - lastColourMs > 1500) context.project.beginTransaction("Transition colour");
        lastColourSlot = slot;
        lastColourMs = juce::Time::getMillisecondCounter();
        context.project.setTransitionProperty(shown, TimingIds::colours, pairs.joinIntoString(" "));
    }
    int lastColourSlot = -1;
    juce::uint32 lastColourMs = 0;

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
        // A transition selected: the arrow to the list (or back to its settings).
        if (shown.isNotEmpty())
        {
            navButton.setBounds(pad - 6, y, width - pad * 2 + 12, 30);
            y += 36;
        }
        // Its settings, or the list.
        settingsTop = y;
        if (shown.isNotEmpty() && !listing)
        {
            y += sectionHeight + 24;
            const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
            lengthSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
            strengthSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
            y += rowHeight;
            if (directionSlider.isVisible())
            {
                directionSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
                y += rowHeight;
            }
            timingBox.setBounds(controlX, y + 4, controlWidth, rowHeight - 8);
            y += rowHeight;
            for (auto& swatch : swatches)
                if (swatch.isVisible())
                {
                    swatch.setBounds(controlX, y + 5, controlWidth, rowHeight - 10);
                    y += rowHeight;
                }
            auto buttons = juce::Rectangle<int>(pad, y + 6, width - pad * 2, 30);
            playButton.setBounds(buttons.removeFromLeft(110));
            removeButton.setBounds(buttons.removeFromRight(110));
            y += 50;
            tilesTop = -1;
            entrancesTop = -1;
            hintTop = -1;
            content.setSize(width, y);
            content.painter = [this, width](juce::Graphics& g) { paintContent(g, width); };
            return;
        }
        // The transitions, to drag onto the timeline (or pick one for the selected one).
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
        if (shown.isNotEmpty() && !listing)
        {
            const int y = settingsTop;
            drawSection(g, { pad, y, width - pad * 2, sectionHeight }, "SELECTED: " + shownTitle.toUpperCase());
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
            for (const auto& title : juce::StringArray { "Length", strengthTitle })
            {
                drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, title);
                rowY += rowHeight;
            }
            if (directionSlider.isVisible())
            {
                drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, "Direction");
                rowY += rowHeight;
            }
            drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, "Timing");
            rowY += rowHeight;
            for (const auto& title : colourTitles)
            {
                drawRowLabel(g, { pad, rowY, width - pad * 2, rowHeight }, title);
                rowY += rowHeight;
            }
        }
        if (tilesTop < 0) return; // (Its settings: no list.)
        drawSection(g, { pad, tilesTop, width - pad * 2, sectionHeight }, "TRANSITIONS");
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        g.drawFittedText(shown.isNotEmpty()
                             ? "Click one to change " + shownTitle + " to it, or drag one onto the timeline to add another."
                             : juce::String("Drag one onto the timeline: onto the cut between two clips that touch (or two lyric lines), or onto a "
                                            "clip's first or last moment to bring it in from nothing or take it out."),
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
            g.drawFittedText("Click a transition on the timeline to set its length, strength, direction, timing and colours.",
                             pad, hintTop + 8, width - pad * 2, 32, juce::Justification::topLeft, 2);
        }
    }
};

// --- The window --------------------------------------------------------------------------------------------------

ClipWindow::ClipWindow(TimingContext& c) : context(c)
{
    setTitle("Clip window");
    effects = std::make_unique<EffectsPage>(*this, context);
    position = std::make_unique<PositionPage>(context);
    transitions = std::make_unique<TransitionsPage>(context);
    addAndMakeVisible(*effects);
    addChildComponent(*position);
    addChildComponent(*transitions);
    tabs.onChange = [this](int tab) { showTab(tab); };
    addAndMakeVisible(tabs);
    effects->design.onPickColour = [this](const ColourSpec& spec) { if (onPickColour) onPickColour(spec); };
    effects->design.onNotice = [this](const juce::String& text) { context.notice(text); };
    effects->design.onCustomFontSelected = [this](const juce::File& file) { context.processor.setCustomFontPath(file.getFullPathName()); };
    effects->design.onBrowseFonts = [this](int) { if (onBrowseFonts) onBrowseFonts(effects->design); };
    effects->design.onBrowseSpamFonts = [this] { if (onBrowseSpamFonts) onBrowseSpamFonts(effects->design); };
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
    position->setVisible(tab == positionTab);
    transitions->setVisible(tab == transitionsTab);
    if (tab == positionTab) position->refresh();
}

void ClipWindow::setPlayhead(double seconds)
{
    if (seconds == context.processor.getEditPlayhead()) return;
    context.processor.setEditPlayhead(seconds);
    effects->playheadMoved();
    if (position->isVisible()) position->refresh();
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
    if (position->isVisible()) position->refresh();
    const int count = context.getChosenClips().size();
    tabs.setDetail(effectsTab, count > 1 ? juce::String(count) : juce::String());
    tabs.setDetail(positionTab, count > 1 ? juce::String(count) : juce::String());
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
    position->setBounds(bounds);
    transitions->setBounds(bounds);
}
