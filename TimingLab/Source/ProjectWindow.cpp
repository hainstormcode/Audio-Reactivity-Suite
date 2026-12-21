#include "ProjectWindow.h"
#include "AppHost.h"
#include "ColourPicker.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"
#include "TimingLooks.h"
#include "Transparency.h"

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

// A page in a scrolling view, painted by its owner.
class PaintedContent final : public juce::Component
{
public:
    std::function<void(juce::Graphics&)> painter;
    void paint(juce::Graphics& g) override { if (painter) painter(g); }
};
}

// --- Project Design ------------------------------------------------------------------------------------------

class ProjectWindow::DesignPage final : public juce::Component
{
public:
    DesignPage(ProjectWindow& window, TimingContext& c) : owner(window), context(c)
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
        addAndMakeVisible(viewport);
        content.painter = [this](juce::Graphics& g) { paintContent(g); };

        for (int index = 0; index < FrameFormats::count; ++index)
        {
            const auto format = FrameFormats::fromIndex(index);
            auto button = std::make_unique<juce::TextButton>(FrameFormats::shortName(format));
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
            button->setTooltip(FrameFormats::description(format));
            button->onClick = [this, index]
            {
                context.project.beginTransaction("Frame format");
                context.project.setSetting("frameFormat", index);
            };
            content.addAndMakeVisible(*button);
            formatButtons.push_back(std::move(button));
        }
        LyricTheme::setStyle(safeButton, LyricTheme::ButtonStyle::toggle);
        safeButton.setTooltip("Guides for the part of the frame platforms leave clear of their own buttons and captions");
        safeButton.onClick = [this]
        {
            context.project.setSetting("safeAreas", !(bool)context.project.getSetting("safeAreas", false), false);
        };
        content.addAndMakeVisible(safeButton);

        auto& parameters = context.processor.getAPVTS();
        background.setTitle("Background color");
        background.setTooltip("The color under every layer, where nothing covers the frame. Click to choose it.");
        background.colourNow = [&parameters]
        {
            const auto value = [&parameters](const char* id) { return parameters.getRawParameterValue(id)->load(); };
            return juce::Colour::fromHSV(value("background_hue") / 360.0f, value("background_saturation"), value("background_value"), 1.0f);
        };
        background.onClick = [this]
        {
            if (const auto* control = findControl("background_hue"); control != nullptr && owner.onPickColour)
                owner.onPickColour(colourSpecFor(*control));
        };
        content.addAndMakeVisible(background);
        transparent.setButtonText("Transparent background");
        transparent.setTooltip("Nothing under the layers: the export is a MOV with transparency, for laying over other video "
                               "(the preview shows a checkerboard)");
        transparent.setColour(juce::ToggleButton::textColourId, LyricTheme::text);
        transparent.setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
        transparentAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(parameters, "bg_transparent", transparent);
        content.addAndMakeVisible(transparent);

        search.setTextToShowWhenEmpty("Search the project's design (camera, grade...)", LyricTheme::muted);
        search.setTitle("Search Project Design");
        search.onTextChange = [this] { panel.setSearchText(search.getText()); };
        search.onEscapeKey = [this] { search.clear(); panel.setSearchText({}); };
        content.addAndMakeVisible(search);

        panel.attachToParameters(parameters);
        panel.setFilter([](LookPage page) { return TimingLooks::isProjectPage(page); },
                        [](const LookControl& control) { return TimingLooks::isProjectControl(control); });
        panel.onSearchCleared = [this] { search.clear(); };
        panel.onNotice = [this](const juce::String& text) { context.notice(text); };
        panel.onPickColour = [this](const ColourSpec& spec) { if (owner.onPickColour) owner.onPickColour(spec); };
        panel.onLoadLut = [this] { if (owner.onChooseLut) owner.onChooseLut(); };
        panel.onClearLut = [this]
        {
            context.processor.setLutPath({});
            context.notice("Removed the LUT from this project");
        };
        panel.onLayoutChanged = [this]
        {
            layOut();
            viewport.setViewPosition(0, panel.getPageId() == DesignPanel::stackPageId ? panel.getScrollTarget()
                                                                                      : juce::jmax(0, panel.getY() - 8));
        };
        panel.onHeightChanged = [this]
        {
            const auto position = viewport.getViewPosition();
            layOut();
            viewport.setViewPosition(position);
        };
        content.addAndMakeVisible(panel);
        refresh();
    }

    ~DesignPage() override
    {
        transparentAttachment.reset();
        panel.detachFromParameters();
    }

    void refresh()
    {
        const int format = (int)context.project.getSetting("frameFormat", 0);
        for (size_t i = 0; i < formatButtons.size(); ++i) formatButtons[i]->setToggleState((int)i == format, juce::dontSendNotification);
        safeButton.setToggleState((bool)context.project.getSetting("safeAreas", false), juce::dontSendNotification);
        const auto lutPath = context.project.getSetting("lutPath").toString();
        panel.setLutName(lutPath.isNotEmpty() ? juce::File(lutPath).getFileName() : juce::String());
        background.repaint();
    }

    void focusSearch()
    {
        search.setWantsKeyboardFocus(true);
        search.grabKeyboardFocus();
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        layOut();
    }

    DesignPanel panel;

private:
    ProjectWindow& owner;
    TimingContext& context;
    juce::Viewport viewport;
    PaintedContent content;
    std::vector<std::unique_ptr<juce::TextButton>> formatButtons;
    juce::TextButton safeButton { "Safe areas" };
    ColourSwatchButton background;
    juce::ToggleButton transparent;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> transparentAttachment;
    ClickToFocusEditor search;

    void layOut()
    {
        const int width = juce::jmax(120, viewport.getMaximumVisibleWidth());
        const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
        int y = sectionHeight;
        auto formats = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
        const int each = formats.getWidth() / juce::jmax(1, (int)formatButtons.size());
        for (auto& button : formatButtons) button->setBounds(formats.removeFromLeft(each).reduced(2, 0));
        y += rowHeight;
        safeButton.setBounds(controlX + 2, y + 4, juce::jmin(controlWidth - 4, 120), rowHeight - 8);
        y += rowHeight + sectionHeight;
        background.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        transparent.setBounds(controlX, y + 4, controlWidth, rowHeight - 8);
        y += rowHeight + 10;
        search.setBounds(pad, y + 2, width - pad * 2, 28);
        y += 36;
        panel.setBounds(0, y, width, panel.getContentHeight());
        y += panel.getHeight();
        content.setSize(width, y + 12);
    }

    void paintContent(juce::Graphics& g)
    {
        const int width = content.getWidth() - pad * 2;
        int y = 0;
        drawSection(g, { pad, y, width, sectionHeight }, "FRAME");
        y += sectionHeight;
        drawRowLabel(g, { pad, y, width, rowHeight }, "Shape");
        y += rowHeight;
        drawRowLabel(g, { pad, y, width, rowHeight }, "Guides");
        y += rowHeight;
        drawSection(g, { pad, y, width, sectionHeight }, "BACKGROUND");
        y += sectionHeight;
        drawRowLabel(g, { pad, y, width, rowHeight }, "Color");
    }
};

// --- Masking -----------------------------------------------------------------------------------------------------

// --- A video clip's key (Masking) ------------------------------------------------------------------------------------------

// Masking > Key: a colour of the selected video clips made see-through (a
// green or blue screen), ChromaKey.h. Its colour is picked off the preview
// (the eyedropper), or chosen; Tolerance, Softness and Spill take keyframes
// (their diamonds), as the Position page's settings do.
class ProjectWindow::KeySection final : public juce::Component
{
public:
    explicit KeySection(TimingContext& c) : context(c)
    {
        setTitle("Key");
        LyricTheme::setStyle(onButton, LyricTheme::ButtonStyle::toggle);
        onButton.setClickingTogglesState(false);
        onButton.setTooltip("Make a color of the clip see-through (a green or blue screen): what is under it shows there");
        onButton.onClick = [this]
        {
            auto key = current();
            key.on = !key.on;
            apply(key, key.on ? "Key out a color" : "Stop keying");
        };
        addAndMakeVisible(onButton);
        LyricTheme::setStyle(invertButton, LyricTheme::ButtonStyle::toggle);
        invertButton.setClickingTogglesState(false);
        invertButton.setTooltip("Keep only the key color instead: everything else goes see-through");
        invertButton.onClick = [this]
        {
            const bool inverted = !current().invert;
            applyEach([inverted](ChromaKeySettings& key)
            {
                key.invert = inverted;
                key.on = true; // (Inverting a key turns it on.)
            }, inverted ? "Invert the key" : "Key out the color again");
        };
        addAndMakeVisible(invertButton);
        swatch.colourNow = [this] { return current().colour; };
        swatch.setTooltip("The color made see-through: click for green, blue or any color");
        swatch.onClick = [this] { showColourMenu(); };
        swatch.onMenu = [this] { showColourMenu(); };
        addAndMakeVisible(swatch);
        LyricTheme::setStyle(pickButton, LyricTheme::ButtonStyle::secondary);
        pickButton.setTooltip("Then click the color on the preview (the screen behind the subject); Escape: not");
        pickButton.onClick = [this] { if (context.pickKeyColour) context.pickKeyColour(); };
        addAndMakeVisible(pickButton);
        const struct { const char* param; const char* title; const char* tip; } rowInfo[] {
            { "keyTolerance", "Tolerance", "How far from the key color a color still goes: raise it until the screen is gone, lower it if the subject thins" },
            { "keySoftness", "Softness", "How soft the edge is: colors a little past the tolerance fade, rather than cut off" },
            { "keySpill", "Spill", "Takes the key color's tint out of what stays (the green on hair and edges a green screen throws)" } };
        for (const auto& info : rowInfo)
        {
            auto slider = std::make_unique<NonScrollSlider>();
            styleSlider(*slider);
            slider->setTitle(info.title);
            slider->setTooltip(info.tip);
            slider->setRange(0.0, 1.0, 0.001);
            slider->textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
            slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
            slider->onDragStart = [this] { context.project.beginGesture("Key"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
            const juce::String param = info.param;
            slider->onValueChange = [this, param, raw = slider.get()] { applySetting(param, (float)raw->getValue()); };
            addAndMakeVisible(*slider);
            rows.push_back(std::move(slider));
            auto diamond = std::make_unique<KeyDiamond>();
            diamond->setTooltip("Keyframe it: a key at the playhead (then a change elsewhere keys it there)");
            diamond->onClick = [this, param]
            {
                context.processor.toggleKeyframe(param);
                refresh();
            };
            diamond->onClearAll = [this, param]
            {
                context.processor.clearKeyframes(param);
                refresh();
                context.notice("Cleared its keyframes: it keeps the value it had at the playhead");
            };
            addAndMakeVisible(*diamond);
            diamonds.push_back(std::move(diamond));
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
        onButton.setButtonText(key.on ? "Keying on" : "Key out a color");
        onButton.setToggleState(key.on, juce::dontSendNotification);
        invertButton.setToggleState(key.invert, juce::dontSendNotification);
        // (Keyframed: their values at the playhead.)
        const auto clip = context.project.findClip(targets()[0]);
        const double at = context.processor.getEditPlayhead();
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& param = ClipKeys::keySettings()[(int)i];
            rows[i]->setValue(clip.isValid() ? context.project.keyedPlacement(clip, param, at) : ClipKeys::neutral(param),
                              juce::dontSendNotification);
            rows[i]->setEnabled(key.on);
            diamonds[i]->setState(context.processor.keyframeState(param));
        }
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
        for (const auto* title : { "Key", "Color", "Tolerance", "Softness", "Spill" })
        {
            drawRowLabel(g, { pad, y, width, rowHeight }, title);
            y += rowHeight;
        }
    }

    void resized() override
    {
        int y = sectionHeight;
        const int controlX = pad + labelWidth, controlWidth = getWidth() - pad - controlX;
        auto keyRow = juce::Rectangle<int>(controlX, y + 4, controlWidth, rowHeight - 8);
        invertButton.setBounds(keyRow.removeFromRight(juce::jmin(72, keyRow.getWidth() / 3)).reduced(2, 0));
        onButton.setBounds(keyRow.reduced(2, 0));
        y += rowHeight;
        auto colourRow = juce::Rectangle<int>(controlX, y + 2, controlWidth, rowHeight - 4);
        pickButton.setBounds(colourRow.removeFromRight(juce::jmin(64, colourRow.getWidth() / 3)).reduced(2, 2));
        swatch.setBounds(colourRow.reduced(2, 0));
        y += rowHeight;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            diamonds[i]->setBounds(controlX - 4, y + 8, 18, 20);
            rows[i]->setBounds(controlX + 16, y + 3, controlWidth - 16, rowHeight - 6);
            y += rowHeight;
        }
    }

private:
    enum RowIndex { toleranceRow, softnessRow, spillRow };
    TimingContext& context;
    juce::TextButton onButton { "Key out a color" }, invertButton { "Invert" }, pickButton { "Pick" };
    ColourSwatchButton swatch;
    std::vector<std::unique_ptr<NonScrollSlider>> rows;
    std::vector<std::unique_ptr<KeyDiamond>> diamonds;
    bool dragging = false;

    ChromaKeySettings current() const
    {
        return ::TimingProject::clipChromaKey(context.project.findClip(targets()[0]));
    }

    // `key` on every clip it keys (each keeps what `change` does not touch).
    void applyEach(const std::function<void(ChromaKeySettings&)>& change, const juce::String& step)
    {
        if (!dragging) context.project.beginTransaction(step);
        for (const auto& clipId : targets())
        {
            auto key = ::TimingProject::clipChromaKey(context.project.findClip(clipId));
            change(key);
            context.project.setClipChromaKey(clipId, key);
        }
    }
    void apply(const ChromaKeySettings& wanted, const juce::String& step)
    {
        applyEach([&wanted](ChromaKeySettings& key) { key.on = wanted.on; }, step);
    }
    // A tolerance, softness or spill: at the playhead's key when it is keyframed.
    void applySetting(const juce::String& param, float value)
    {
        if (!dragging) context.project.beginTransaction("Key");
        for (const auto& clipId : targets()) context.processor.setPlacement(clipId, param, value);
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
        menu.addItem(4, "Choose a color...");
        juce::Component::SafePointer<KeySection> safe(this);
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
        explicit Chooser(KeySection& owner)
            : juce::ColourSelector(juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders
                                   | juce::ColourSelector::showColourAtTop),
              settings(&owner), project(owner.context.project), clips(owner.targets())
        {
            setCurrentColour(owner.current().colour, juce::dontSendNotification);
            setSize(280, 320);
            project.beginGesture("Key color");
        }
        ~Chooser() override { project.endGesture(); }
        void changed()
        {
            const auto colour = getCurrentColour().withAlpha((juce::uint8)255);
            for (const auto& clipId : clips)
            {
                auto key = ::TimingProject::clipChromaKey(project.findClip(clipId));
                key.colour = colour;
                key.on = true;
                project.setClipChromaKey(clipId, key);
            }
            if (settings != nullptr) settings->refresh();
        }

    private:
        juce::Component::SafePointer<KeySection> settings;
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

class ProjectWindow::MaskingPage final : public juce::Component
{
public:
    MaskingPage(ProjectWindow& window, TimingContext& c) : owner(window), context(c), keySection(c)
    {
        content.addChildComponent(keySection);
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        addAndMakeVisible(viewport);
        content.painter = [this](juce::Graphics& g) { paintContent(g); };

        LyricTheme::setStyle(cutButton, LyricTheme::ButtonStyle::primary, "sparkle");
        cutButton.setTooltip("Cuts the selected video clip's subject out: a copy of the clip on a track above it, showing only the "
                             "subject you paint on the preview");
        cutButton.onClick = [this]
        {
            const auto primary = context.project.findClip(context.getPrimaryClip());
            if (primary.isValid()) owner.startMasking(primary[id].toString());
        };
        LyricTheme::setStyle(doneButton, LyricTheme::ButtonStyle::secondary);
        doneButton.setTooltip("Stop painting (the cut-out keeps its strokes and goes on tracking)");
        doneButton.onClick = [this] { owner.maskEditor.edit({}); };
        LyricTheme::setStyle(goButton, LyricTheme::ButtonStyle::secondary, "play");
        goButton.onClick = [this] { owner.maskEditor.goToClip(); };
        for (auto* button : { &previousButton, &clearKeyButton, &nextButton })
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::secondary);
        previousButton.setTooltip("The playhead to the frame painted before");
        nextButton.setTooltip("The playhead to the frame painted after");
        clearKeyButton.setTooltip("Takes away this frame's strokes (its cut comes from the frames either side again)");
        previousButton.onClick = [this] { owner.maskEditor.goToKey(-1); };
        nextButton.onClick = [this] { owner.maskEditor.goToKey(1); };
        clearKeyButton.onClick = [this] { owner.maskEditor.clearKeyHere(); };

        styleSlider(brushSlider);
        brushSlider.setRange(MaskEditor::smallestBrush, MaskEditor::largestBrush, 1.0);
        brushSlider.setSkewFactorFromMidPoint(16.0);
        brushSlider.setDoubleClickReturnValue(true, 14.0);
        brushSlider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value)) + " px"; };
        brushSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        brushSlider.setTooltip("The brush's size on the preview (also Command-drag sideways on it, or [ and ])");
        brushSlider.onValueChange = [this] { owner.maskEditor.setBrushSize((float)brushSlider.getValue()); };
        styleSlider(spreadSlider);
        spreadSlider.setRange(0.0, 1.0, 0.01);
        spreadSlider.setDoubleClickReturnValue(true, 0.5);
        spreadSlider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        spreadSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        spreadSlider.setTooltip("How much the brush selects (lower: just the part you paint on, such as a shirt; higher: all of the "
                                "subject it belongs to, and a little more around its edge). Every frame is tracked again with it");
        spreadSlider.onDragStart = [this] { context.project.beginGesture("Masking brush spread"); dragging = true; };
        spreadSlider.onDragEnd = [this] { dragging = false; context.project.endGesture(); };
        spreadSlider.onValueChange = [this]
        {
            if (!dragging) context.project.beginTransaction("Masking brush spread");
            context.project.setRotoSpread(owner.maskEditor.getSubject(), (float)spreadSlider.getValue());
        };
        spreadSlider.updateText();

        for (auto* slider : { &featherSlider, &expandSlider })
        {
            styleSlider(*slider);
            slider->onDragStart = [this] { context.project.beginGesture("Cut-out edge"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
        }
        featherSlider.setRange(0.0, 0.05, 0.0005);
        featherSlider.setSkewFactorFromMidPoint(0.008);
        featherSlider.setDoubleClickReturnValue(true, 0.0015);
        featherSlider.textFromValueFunction = [](double value) { return juce::String(value * 100.0, 1) + "%"; };
        featherSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        featherSlider.setTooltip("How soft the subject's edge is (a share of the frame's height)");
        featherSlider.onValueChange = [this] { setMask([this](::Mask& mask) { mask.feather = (float)featherSlider.getValue(); }, "Cut-out feather"); };
        expandSlider.setRange(-0.05, 0.05, 0.0005);
        expandSlider.setDoubleClickReturnValue(true, 0.0);
        expandSlider.textFromValueFunction = [](double value) { return juce::String(std::abs(value) < 5.0e-4 ? 0.0 : value * 100.0, 1) + "%"; };
        expandSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        expandSlider.setTooltip("Grows the subject's edge (or shrinks it, below 0) all round");
        expandSlider.onValueChange = [this] { setMask([this](::Mask& mask) { mask.expand = (float)expandSlider.getValue(); }, "Cut-out expand"); };
        featherSlider.updateText();
        expandSlider.updateText();
        brushSlider.updateText();
        for (auto* button : { &invertButton, &aloneButton })
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
        invertButton.setTooltip("Keep everything but the subject instead");
        aloneButton.setTooltip("The preview shows the cut-out as it is (over a checkerboard) instead of the frame you paint on");
        invertButton.onClick = [this] { setMask([](::Mask& mask) { mask.invert = !mask.invert; }, "Invert the cut-out"); };
        aloneButton.setClickingTogglesState(true);
        LyricTheme::setStyle(clearButton, LyricTheme::ButtonStyle::quiet);
        LyricTheme::setStyle(removeButton, LyricTheme::ButtonStyle::quiet, "close");
        clearButton.setTooltip("Takes away every stroke (on every frame)");
        clearButton.onClick = [this] { owner.maskEditor.clearAll(); };
        removeButton.onClick = [this] { removeCutout(); };
        for (auto* component : std::initializer_list<juce::Component*> {
                 &cutButton, &doneButton, &goButton, &previousButton, &clearKeyButton, &nextButton, &brushSlider, &spreadSlider,
                 &featherSlider, &expandSlider, &invertButton, &aloneButton, &clearButton, &removeButton })
            content.addChildComponent(component);
        refresh();
    }

    bool showsAlone() const { return aloneButton.getToggleState(); }

    // The brush's state changed: shown again when it differs in what the page shows.
    void stateChanged()
    {
        const auto state = owner.maskEditor.getState();
        const int seen = (state.editing ? 1 : 0) | (state.onClip ? 2 : 0) | (state.painted ? 4 : 0) | (state.keyHere ? 8 : 0)
                       | (state.tracking ? 16 : 0) | (state.baseHere ? 32 : 0) | (state.oldOutline ? 64 : 0) | (state.hidden ? 128 : 0);
        const int percent = juce::roundToInt(state.progress * 100.0f);
        if (seen == lastSeen && state.keys == lastKeys && percent == lastPercent
            && juce::roundToInt(owner.maskEditor.getBrushSize()) == juce::roundToInt(brushSlider.getValue()))
            return;
        lastSeen = seen;
        lastKeys = state.keys;
        lastPercent = percent;
        refresh();
    }

    void refresh()
    {
        const auto state = owner.maskEditor.getState();
        const bool editing = state.editing;
        const auto primary = context.project.findClip(context.getPrimaryClip());
        const bool videoSelected = primary.isValid() && TimingProject::kindOf(primary.getParent()) == LayerKind::video;
        cutButton.setVisible(!editing);
        cutButton.setEnabled(videoSelected);
        cutButton.setButtonText(videoSelected && TimingProject::isCutout(primary) ? "Paint the selected cut-out"
                                                                                  : "Cut out the selected clip's subject");
        for (auto* component : std::initializer_list<juce::Component*> {
                 &doneButton, &brushSlider, &spreadSlider, &featherSlider, &expandSlider, &invertButton, &aloneButton, &clearButton, &removeButton })
            component->setVisible(editing);
        goButton.setVisible(editing && !state.onClip);
        for (auto* button : { &previousButton, &clearKeyButton, &nextButton })
            button->setVisible(editing && state.painted);
        clearKeyButton.setEnabled(state.keyHere);
        clearButton.setEnabled(state.keys > 0);
        if (editing)
        {
            brushSlider.setValue(owner.maskEditor.getBrushSize(), juce::dontSendNotification);
            if (!dragging)
                spreadSlider.setValue(TimingProject::clipBrush(context.project.findClip(owner.maskEditor.getSubject())).spread,
                                      juce::dontSendNotification);
            if (!dragging)
            {
                const auto mask = TimingProject::clipMask(context.project.findClip(owner.maskEditor.getSubject()));
                featherSlider.setValue(mask.feather, juce::dontSendNotification);
                expandSlider.setValue(mask.expand, juce::dontSendNotification);
                invertButton.setToggleState(mask.invert, juce::dontSendNotification);
            }
        }
        // The cut-outs there are, to paint one again.
        cutouts.clear();
        for (const auto& layer : context.project.getLayers())
            if (TimingProject::kindOf(layer) == LayerKind::video)
                for (const auto& clip : layer)
                    if (TimingProject::isCutout(clip)) cutouts.add(clip[id].toString());
        rebuildCutoutButtons(editing);
        keySection.setVisible(!keySection.targets().isEmpty());
        keySection.refresh();
        layOut();
        content.repaint();
    }

    // The playhead moved: keyframed key settings show their values there.
    void playheadMoved(double seconds)
    {
        if (std::abs(seconds - shownAt) < 1.0e-6 || !keySection.isShowing()) return;
        shownAt = seconds;
        keySection.refresh();
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        layOut();
    }

private:
    ProjectWindow& owner;
    TimingContext& context;
    juce::Viewport viewport;
    PaintedContent content;
    juce::TextButton cutButton { "Cut out the selected clip's subject" }, doneButton { "Done" }, goButton { "Go to the clip" };
    juce::TextButton previousButton { "< Painted" }, clearKeyButton { "Clear this frame" }, nextButton { "Painted >" };
    NonScrollSlider brushSlider, spreadSlider, featherSlider, expandSlider;
    juce::TextButton invertButton { "Invert" }, aloneButton { "Show the cut-out alone" };
    juce::TextButton clearButton { "Clear all strokes" }, removeButton { "Delete the cut-out" };
    KeySection keySection;
    double shownAt = -1.0;
    juce::StringArray cutouts;
    std::vector<std::unique_ptr<juce::TextButton>> cutoutButtons;
    bool dragging = false;
    int cutoutsTop = 0, brushTop = 0, framesTop = 0, edgeTop = 0;
    int lastSeen = -1, lastKeys = -1, lastPercent = -1;

    void setMask(const std::function<void(::Mask&)>& change, const juce::String& step)
    {
        const auto subject = owner.maskEditor.getSubject();
        auto mask = TimingProject::clipMask(context.project.findClip(subject));
        change(mask);
        if (!dragging) context.project.beginTransaction(step);
        context.project.setClipMask(subject, mask);
    }

    void removeCutout()
    {
        const auto subject = owner.maskEditor.getSubject();
        const auto clip = context.project.findClip(subject);
        if (!clip.isValid()) return;
        const auto layerId = clip.getParent()[id].toString();
        owner.maskEditor.edit({});
        context.project.beginTransaction("Delete a cut-out");
        context.project.removeClip(subject);
        // Its track goes too when it was made for cut-outs and nothing is left on it.
        if (const auto layer = context.project.findLayer(layerId);
            layer.isValid() && layer.getNumChildren() == 0 && layer[cutoutOf].toString().isNotEmpty())
            context.project.removeLayer(layerId);
        context.pruneSelection();
        context.notice("Deleted the cut-out (Undo brings it back)");
    }

public:
    // A cut-out's button: select it and paint it (on its clip).
    void paintCutout(const juce::String clipId)
    {
        if (!context.project.findClip(clipId).isValid()) return;
        context.selectClips({ clipId });
        owner.maskEditor.edit(clipId);
        if (const auto state = owner.maskEditor.getState(); state.editing && !state.onClip) owner.maskEditor.goToClip();
    }

private:
    void rebuildCutoutButtons(bool editing)
    {
        for (auto& button : cutoutButtons) content.removeChildComponent(button.get());
        cutoutButtons.clear();
        if (editing) return;
        for (const auto& clipId : cutouts)
        {
            const auto clip = context.project.findClip(clipId);
            auto button = std::make_unique<juce::TextButton>(context.clipName(clip) + "  (" + clip.getParent()[name].toString() + ")");
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::secondary);
            button->setTooltip("Paint this cut-out");
            // After the click: selecting the clip refreshes this page, which
            // rebuilds these buttons, so this one (and what its callback
            // holds) is gone by then. Run while it was still alive, that
            // read a freed clip id and crashed.
            button->onClick = [this, clipId]
            {
                juce::Component::SafePointer<juce::Component> safe(this);
                juce::MessageManager::callAsync([safe, this, clipId]
                {
                    if (safe == nullptr) return;
                    paintCutout(clipId);
                });
            };
            content.addAndMakeVisible(*button);
            cutoutButtons.push_back(std::move(button));
        }
    }

    void layOut()
    {
        const int width = juce::jmax(120, viewport.getMaximumVisibleWidth());
        const int inner = width - pad * 2;
        const auto state = owner.maskEditor.getState();
        int y = 98;
        if (!state.editing)
        {
            cutButton.setBounds(pad, y, inner, 34);
            y += 50;
            cutoutsTop = y;
            y += sectionHeight + 4;
            for (auto& button : cutoutButtons)
            {
                button->setBounds(pad, y, inner, 30);
                y += 34;
            }
            if (cutoutButtons.empty()) y += 24;
            y = placeKey(y + 8, width);
            content.setSize(width, y + 12);
            return;
        }
        y = 76;
        doneButton.setBounds(width - pad - 70, 14, 70, 28);
        if (goButton.isVisible())
        {
            goButton.setBounds(pad, y, juce::jmin(inner, 160), 30);
            y += 40;
        }
        const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
        brushTop = y;
        y += sectionHeight;
        brushSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        spreadSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        framesTop = y;
        if (previousButton.isVisible())
        {
            y += sectionHeight;
            auto row = juce::Rectangle<int>(pad, y + 2, inner, 30);
            const int each = row.getWidth() / 3;
            for (auto* button : { &previousButton, &clearKeyButton, &nextButton })
                button->setBounds(row.removeFromLeft(each).reduced(2, 0));
            y += 40;
        }
        edgeTop = y;
        y += sectionHeight;
        featherSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        expandSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        auto toggles = juce::Rectangle<int>(pad, y + 4, inner, rowHeight - 8);
        invertButton.setBounds(toggles.removeFromLeft(inner / 3).reduced(2, 0));
        aloneButton.setBounds(toggles.reduced(2, 0));
        y += rowHeight + 10;
        clearButton.setBounds(pad, y, inner / 2 - 3, 30);
        removeButton.setBounds(pad + inner / 2 + 3, y, inner - inner / 2 - 3, 30);
        y += 42;
        y = placeKey(y, width);
        content.setSize(width, y);
    }

    // The key (a video clip selected), from `y`; where it ends.
    int placeKey(int y, int width)
    {
        if (!keySection.isVisible()) return y;
        keySection.setBounds(0, y, width, keySection.getIdealHeight());
        return y + keySection.getHeight();
    }

    void paintContent(juce::Graphics& g)
    {
        const int width = content.getWidth() - pad * 2;
        const auto state = owner.maskEditor.getState();
        if (!state.editing)
        {
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::Type::panelTitle());
            g.drawText("Cut a subject out (masking brush)", pad, 12, width, 18, juce::Justification::centredLeft);
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText("Select a video clip and cut its subject out: a copy of the clip goes on a track above it, showing only "
                             "the subject. Paint roughly inside the subject on the preview; it is tracked through every frame. "
                             "The cut-out is a clip like any other: move it, give it effects and transitions.",
                             pad, 32, width, 62, juce::Justification::topLeft, 4);
            drawSection(g, { pad, cutoutsTop, width, sectionHeight }, "CUT-OUTS");
            if (cutouts.isEmpty())
            {
                g.setColour(LyricTheme::subtle);
                g.setFont(LyricTheme::Type::caption());
                g.drawText("None yet", pad, cutoutsTop + sectionHeight + 2, width, 20, juce::Justification::centredLeft);
            }
            return;
        }
        const auto subject = context.project.findClip(owner.maskEditor.getSubject());
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::panelTitle());
        g.drawText(context.clipName(subject), pad, 12, width - 80, 18, juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        juce::String line;
        if (state.hidden) line = "Its track is hidden: the preview shows what is under it. Show the track again to paint";
        else if (!state.onClip) line = "The clip plays " + TimingUI::clock(state.clipStart) + " - " + TimingUI::clock(state.clipEnd) + ": go to it to paint";
        else if (!state.painted) line = "Paint roughly inside the subject on the preview. Option (Alt): paint over what is not it";
        else if (state.tracking) line = "Tracking through the clip: " + juce::String(juce::roundToInt(state.progress * 100.0f)) + "%";
        else line = "Tracked through the clip. Paint on any frame to correct it from there on";
        g.drawFittedText(line, pad, 34, width - 80, 36, juce::Justification::topLeft, 2);
        if (state.painted && state.tracking)
        {
            const auto bar = juce::Rectangle<float>((float)pad, 66.0f, (float)width, 3.0f);
            g.setColour(LyricTheme::borderSoft);
            g.fillRoundedRectangle(bar, 1.5f);
            g.setColour(LyricTheme::accent);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * state.progress), 1.5f);
        }
        drawSection(g, { pad, brushTop, width, sectionHeight }, "BRUSH");
        drawRowLabel(g, { pad, brushTop + sectionHeight, width, rowHeight }, "Size");
        drawRowLabel(g, { pad, brushTop + sectionHeight + rowHeight, width, rowHeight }, "Spread");
        if (previousButton.isVisible())
            drawSection(g, { pad, framesTop, width, sectionHeight },
                        juce::String(state.keys) + (state.keys == 1 ? " FRAME PAINTED" : " FRAMES PAINTED"));
        drawSection(g, { pad, edgeTop, width, sectionHeight }, "EDGE");
        drawRowLabel(g, { pad, edgeTop + sectionHeight, width, rowHeight }, "Feather");
        drawRowLabel(g, { pad, edgeTop + sectionHeight + rowHeight, width, rowHeight }, "Expand");
    }
};

// --- The window ------------------------------------------------------------------------------------------------

ProjectWindow::ProjectWindow(TimingContext& c) : context(c), maskEditor(c)
{
    setTitle("Project window");
    design = std::make_unique<DesignPage>(*this, context);
    masking = std::make_unique<MaskingPage>(*this, context);
    addAndMakeVisible(*design);
    addChildComponent(*masking);
    tabs.onChange = [this](int tab) { showTab(tab); };
    addAndMakeVisible(tabs);
    maskEditor.onStateChanged = [this] { masking->stateChanged(); };
    context.project.addChangeListener(this);
    context.addChangeListener(this);
}

ProjectWindow::~ProjectWindow()
{
    maskEditor.onStateChanged = nullptr;
    context.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

DesignPanel& ProjectWindow::getDesignPanel() { return design->panel; }

void ProjectWindow::showTab(int tab)
{
    tabs.setCurrent(tab);
    design->setVisible(tab == designTab);
    masking->setVisible(tab == maskingTab);
    if (tab == maskingTab) followSelection(true);
    masking->refresh();
}

void ProjectWindow::followSelection(bool always)
{
    const auto primaryId = context.getPrimaryClip();
    if (!always && primaryId == followedClip) return;
    followedClip = primaryId;
    const auto primary = context.project.findClip(primaryId);
    if (!primary.isValid() || TimingProject::kindOf(primary.getParent()) != LayerKind::video) return;
    juce::String cutout;
    if (TimingProject::isCutout(primary))
        cutout = primary[id].toString();
    else
        // A clip with a cut-out made of it: that cut-out.
        for (const auto& other : context.project.partnerClips(primary[id].toString()))
            if (const auto clip = context.project.findClip(other); clip.isValid() && TimingProject::isCutout(clip)
                && TimingProject::kindOf(clip.getParent()) == LayerKind::video)
            {
                cutout = other;
                break;
            }
    if (cutout.isEmpty()) return;
    if (cutout != maskEditor.getSubject()) maskEditor.edit(cutout);
    // Into the cut-out, when the playhead is elsewhere.
    if (const auto state = maskEditor.getState(); state.editing && !state.onClip) maskEditor.goToClip();
}

void ProjectWindow::focusSearch()
{
    showTab(designTab);
    design->focusSearch();
}

void ProjectWindow::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context.project) design->refresh();
    // Another clip selected while Masking shows: it follows.
    if (source == &context && getTab() == maskingTab && isVisible()) followSelection();
    masking->refresh();
}

void ProjectWindow::startMasking(const juce::String& clipId)
{
    const auto clip = context.project.findClip(clipId);
    if (!clip.isValid()) return;
    if (TimingProject::kindOf(clip.getParent()) != LayerKind::video)
    {
        context.notice("Masking works on video clips: select one");
        return;
    }
    juce::String cutout = clipId;
    if (!TimingProject::isCutout(clip))
    {
        // As long as the clip shows now.
        double shownEnd = -1.0;
        const auto snapshot = context.processor.getSnapshot();
        for (const auto& layer : snapshot->layers)
            if (const int index = layer.clipIndex(clipId); index >= 0) shownEnd = layer.clips[(size_t)index].end;
        context.project.beginTransaction("Cut out a subject");
        cutout = context.project.cutOutClip(clipId, shownEnd);
        if (cutout.isEmpty()) return;
        context.notice("A cut-out of it on " + context.project.findClip(cutout).getParent()[name].toString()
                       + ": paint roughly inside the subject on the preview");
    }
    showTab(maskingTab);
    maskEditor.edit(cutout);
    context.selectClips({ cutout });
    const double start = context.project.findClip(cutout)[TimingIds::start];
    if (!std::isfinite(start) || start < 0.0)
        context.notice("Time the clip first (Start timing in its media script): its cut-out shows where it plays");
    else if (const auto state = maskEditor.getState(); state.editing && !state.onClip)
        maskEditor.goToClip();
}

bool ProjectWindow::isMasking() const
{
    return getTab() == maskingTab && isVisible() && maskEditor.getState().editing;
}

juce::String ProjectWindow::getUnmaskedClip() const
{
    return isMasking() && !masking->showsAlone() ? maskEditor.getSubject() : juce::String();
}

void ProjectWindow::trackingChanged()
{
    maskEditor.trackingChanged();
}

juce::String ProjectWindow::getSoloLayer() const
{
    if (!isMasking() || !masking->showsAlone()) return {};
    const auto clip = context.project.findClip(maskEditor.getSubject());
    return clip.isValid() ? clip.getParent()[id].toString() : juce::String();
}

void ProjectWindow::setPlayhead(double seconds)
{
    maskEditor.setPlayhead(seconds);
    masking->playheadMoved(seconds);
}

void ProjectWindow::setTabsShown(bool shown)
{
    tabsShown = shown;
    tabs.setVisible(shown);
    resized();
    repaint();
}

void ProjectWindow::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    if (!tabsShown) return;
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(0, headerHeight - 1, getWidth(), 1);
}

void ProjectWindow::resized()
{
    auto bounds = getLocalBounds();
    if (tabsShown) tabs.setBounds(bounds.removeFromTop(headerHeight));
    design->setBounds(bounds);
    masking->setBounds(bounds);
}
