#include "ProjectWindow.h"
#include "AppHost.h"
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
        background.setTitle("Background colour");
        background.setTooltip("The colour under every layer, where nothing covers the frame. Click to choose it.");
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
        drawRowLabel(g, { pad, y, width, rowHeight }, "Colour");
    }
};

// --- Masking -----------------------------------------------------------------------------------------------------

class ProjectWindow::MaskingPage final : public juce::Component
{
public:
    MaskingPage(ProjectWindow& window, TimingContext& c) : owner(window), context(c)
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(6);
        addAndMakeVisible(viewport);
        content.painter = [this](juce::Graphics& g) { paintContent(g); };

        LyricTheme::setStyle(liftButton, LyricTheme::ButtonStyle::primary, "sparkle");
        liftButton.setTooltip("Lifts the selected video clip's subject onto a layer above it: then draw its outline on the preview");
        liftButton.onClick = [this]
        {
            const auto primary = context.project.findClip(context.getPrimaryClip());
            if (primary.isValid()) owner.startMasking(primary[id].toString());
        };
        LyricTheme::setStyle(doneButton, LyricTheme::ButtonStyle::secondary);
        doneButton.setTooltip("Stop outlining (the subject keeps its outline)");
        doneButton.onClick = [this] { owner.maskEditor.edit({}); };
        LyricTheme::setStyle(goButton, LyricTheme::ButtonStyle::secondary, "play");
        goButton.onClick = [this] { owner.maskEditor.goToClip(); };
        for (auto* button : { &previousButton, &addKeyButton, &deleteKeyButton, &nextButton })
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::secondary);
        previousButton.setTooltip("The playhead to the key before");
        nextButton.setTooltip("The playhead to the key after");
        addKeyButton.setTooltip("A key here, holding the outline as it is now (moving the outline here does the same)");
        deleteKeyButton.setTooltip("Removes the key at the playhead: the outline moves between the keys either side");
        previousButton.onClick = [this] { owner.maskEditor.goToKey(-1); };
        nextButton.onClick = [this] { owner.maskEditor.goToKey(1); };
        addKeyButton.onClick = [this] { owner.maskEditor.addKeyHere(); };
        deleteKeyButton.onClick = [this] { owner.maskEditor.deleteKeyHere(); };
        LyricTheme::setStyle(closeButton, LyricTheme::ButtonStyle::primary);
        closeButton.onClick = [this] { owner.maskEditor.finishDrawing(); };
        LyricTheme::setStyle(cancelButton, LyricTheme::ButtonStyle::quiet);
        cancelButton.onClick = [this] { owner.maskEditor.cancelDrawing(); };

        for (auto* slider : { &featherSlider, &expandSlider })
        {
            styleSlider(*slider);
            slider->onDragStart = [this] { context.project.beginGesture("Subject edge"); dragging = true; };
            slider->onDragEnd = [this] { dragging = false; context.project.endGesture(); };
        }
        featherSlider.setRange(0.0, 0.1, 0.0005);
        featherSlider.setSkewFactorFromMidPoint(0.015);
        featherSlider.setDoubleClickReturnValue(true, 0.006);
        featherSlider.textFromValueFunction = [](double value) { return juce::String(value * 100.0, 1) + "%"; };
        featherSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        featherSlider.setTooltip("How soft the outline's edge is (a share of the frame's height)");
        featherSlider.onValueChange = [this] { setMask([this](::Mask& mask) { mask.feather = (float)featherSlider.getValue(); }, "Subject feather"); };
        expandSlider.setRange(-0.1, 0.1, 0.0005);
        expandSlider.setDoubleClickReturnValue(true, 0.0);
        expandSlider.textFromValueFunction = [](double value) { return juce::String(value * 100.0, 1) + "%"; };
        expandSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        expandSlider.setTooltip("Grows the outline (or shrinks it, below 0) all round");
        expandSlider.onValueChange = [this] { setMask([this](::Mask& mask) { mask.expand = (float)expandSlider.getValue(); }, "Subject expand"); };
        featherSlider.updateText();
        expandSlider.updateText();
        for (auto* button : { &invertButton, &smoothButton, &aloneButton })
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::toggle);
        invertButton.setTooltip("Keep what is outside the outline instead");
        smoothButton.setTooltip("Curves through the points (off: straight lines between them)");
        aloneButton.setTooltip("The preview shows the subject alone, as it is cut out (over a checkerboard)");
        invertButton.onClick = [this] { setMask([](::Mask& mask) { mask.invert = !mask.invert; }, "Invert the subject"); };
        smoothButton.onClick = [this] { setMask([](::Mask& mask) { mask.smooth = !mask.smooth; }, "Smooth the outline"); };
        aloneButton.setClickingTogglesState(true);
        LyricTheme::setStyle(clearButton, LyricTheme::ButtonStyle::quiet);
        LyricTheme::setStyle(removeButton, LyricTheme::ButtonStyle::quiet, "close");
        clearButton.onClick = [this] { owner.maskEditor.clearOutline(); };
        removeButton.onClick = [this] { removeSubject(); };
        for (auto* component : std::initializer_list<juce::Component*> {
                 &liftButton, &doneButton, &goButton, &previousButton, &addKeyButton, &deleteKeyButton, &nextButton, &closeButton,
                 &cancelButton, &featherSlider, &expandSlider, &invertButton, &smoothButton, &aloneButton, &clearButton, &removeButton })
            content.addChildComponent(component);
        refresh();
    }

    bool showsAlone() const { return aloneButton.getToggleState(); }

    // The outline editor's state changed: shown again when it differs in what the page shows.
    void stateChanged()
    {
        const auto state = owner.maskEditor.getState();
        const int seen = (state.editing ? 1 : 0) | (state.onClip ? 2 : 0) | (state.hasOutline ? 4 : 0) | (state.drawing ? 8 : 0)
                       | (state.keyHere ? 16 : 0);
        const int tenths = state.keyHere ? juce::roundToInt(state.sourceTime * 10.0) : -1;
        if (seen == lastSeen && state.keys == lastKeys && tenths == lastTenths) return;
        lastSeen = seen;
        lastKeys = state.keys;
        lastTenths = tenths;
        refresh();
    }

    void refresh()
    {
        const auto state = owner.maskEditor.getState();
        const bool editing = state.editing;
        const auto primary = context.project.findClip(context.getPrimaryClip());
        const bool videoSelected = primary.isValid() && TimingProject::kindOf(primary.getParent()) == LayerKind::video;
        liftButton.setVisible(!editing);
        liftButton.setEnabled(videoSelected);
        liftButton.setButtonText(videoSelected && context.project.subjectClipFor(primary[id].toString(), false).isNotEmpty()
                                     ? "Outline its subject again" : "Lift the selected clip's subject");
        for (auto* component : std::initializer_list<juce::Component*> {
                 &doneButton, &featherSlider, &expandSlider, &invertButton, &smoothButton, &aloneButton, &clearButton, &removeButton })
            component->setVisible(editing);
        goButton.setVisible(editing && !state.onClip);
        for (auto* button : { &previousButton, &addKeyButton, &deleteKeyButton, &nextButton })
            button->setVisible(editing && state.hasOutline && !state.drawing);
        addKeyButton.setEnabled(state.onClip && !state.keyHere);
        deleteKeyButton.setEnabled(state.keyHere && state.keys > 1);
        closeButton.setVisible(editing && state.drawing);
        cancelButton.setVisible(editing && state.drawing);
        if (editing && !dragging)
        {
            const auto mask = TimingProject::clipMask(context.project.findClip(owner.maskEditor.getSubject()));
            featherSlider.setValue(mask.feather, juce::dontSendNotification);
            expandSlider.setValue(mask.expand, juce::dontSendNotification);
            invertButton.setToggleState(mask.invert, juce::dontSendNotification);
            smoothButton.setToggleState(mask.smooth, juce::dontSendNotification);
        }
        // The subjects there are, to pick one up again.
        subjects.clear();
        for (const auto& layer : context.project.getLayers())
            if (TimingProject::kindOf(layer) == LayerKind::subject)
                for (const auto& clip : layer) subjects.add(clip[id].toString());
        rebuildSubjectButtons(editing);
        layOut();
        content.repaint();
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
    juce::TextButton liftButton { "Lift the selected clip's subject" }, doneButton { "Done" }, goButton { "Go to the clip" };
    juce::TextButton previousButton { "< Key" }, addKeyButton { "Add key" }, deleteKeyButton { "Delete key" }, nextButton { "Key >" };
    juce::TextButton closeButton { "Close the outline" }, cancelButton { "Cancel" };
    NonScrollSlider featherSlider, expandSlider;
    juce::TextButton invertButton { "Invert" }, smoothButton { "Smooth" }, aloneButton { "Show the subject alone" };
    juce::TextButton clearButton { "Clear the outline" }, removeButton { "Delete the subject" };
    juce::StringArray subjects;
    std::vector<std::unique_ptr<juce::TextButton>> subjectButtons;
    bool dragging = false;
    int subjectsTop = 0, keysTop = 0, edgeTop = 0;
    int lastSeen = -1, lastKeys = -1, lastTenths = -2;

    void setMask(const std::function<void(::Mask&)>& change, const juce::String& step)
    {
        const auto subject = owner.maskEditor.getSubject();
        auto mask = TimingProject::clipMask(context.project.findClip(subject));
        change(mask);
        if (!dragging) context.project.beginTransaction(step);
        context.project.setClipMask(subject, mask);
    }

    void removeSubject()
    {
        const auto subject = owner.maskEditor.getSubject();
        const auto clip = context.project.findClip(subject);
        if (!clip.isValid()) return;
        const auto layerId = clip.getParent()[id].toString();
        owner.maskEditor.edit({});
        context.project.beginTransaction("Delete a subject");
        context.project.removeClip(subject);
        // Its layer goes too when nothing is left on it.
        if (const auto layer = context.project.findLayer(layerId); layer.isValid() && layer.getNumChildren() == 0)
            context.project.removeLayer(layerId);
        context.pruneSelection();
        context.notice("Deleted the subject (Undo brings it back)");
    }

    void rebuildSubjectButtons(bool editing)
    {
        for (auto& button : subjectButtons) content.removeChildComponent(button.get());
        subjectButtons.clear();
        if (editing) return;
        for (const auto& subjectId : subjects)
        {
            auto button = std::make_unique<juce::TextButton>(context.clipName(context.project.findClip(subjectId)));
            LyricTheme::setStyle(*button, LyricTheme::ButtonStyle::secondary);
            button->setTooltip("Outline this subject again");
            button->onClick = [this, subjectId]
            {
                context.selectClips({ subjectId });
                owner.maskEditor.edit(subjectId);
                owner.maskEditor.goToClip();
            };
            content.addAndMakeVisible(*button);
            subjectButtons.push_back(std::move(button));
        }
    }

    void layOut()
    {
        const int width = juce::jmax(120, viewport.getMaximumVisibleWidth());
        const int inner = width - pad * 2;
        const auto state = owner.maskEditor.getState();
        int y = 82;
        if (!state.editing)
        {
            liftButton.setBounds(pad, y, inner, 34);
            y += 50;
            subjectsTop = y;
            y += sectionHeight + 4;
            for (auto& button : subjectButtons)
            {
                button->setBounds(pad, y, inner, 30);
                y += 34;
            }
            if (subjectButtons.empty()) y += 24;
            content.setSize(width, y + 12);
            return;
        }
        // Outlining.
        y = 70;
        doneButton.setBounds(width - pad - 70, 14, 70, 28);
        if (goButton.isVisible())
        {
            goButton.setBounds(pad, y, juce::jmin(inner, 160), 30);
            y += 40;
        }
        if (closeButton.isVisible())
        {
            closeButton.setBounds(pad, y, inner * 3 / 5, 30);
            cancelButton.setBounds(pad + inner * 3 / 5 + 6, y, inner - inner * 3 / 5 - 6, 30);
            y += 40;
        }
        keysTop = y;
        if (previousButton.isVisible())
        {
            y += sectionHeight;
            auto keys = juce::Rectangle<int>(pad, y + 2, inner, 30);
            const int each = keys.getWidth() / 4;
            for (auto* button : { &previousButton, &addKeyButton, &deleteKeyButton, &nextButton })
                button->setBounds(keys.removeFromLeft(each).reduced(2, 0));
            y += 40;
        }
        edgeTop = y;
        y += sectionHeight;
        const int controlX = pad + labelWidth, controlWidth = width - pad - controlX;
        featherSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        expandSlider.setBounds(controlX, y + 3, controlWidth, rowHeight - 6);
        y += rowHeight;
        auto toggles = juce::Rectangle<int>(pad, y + 4, inner, rowHeight - 8);
        invertButton.setBounds(toggles.removeFromLeft(inner / 2).reduced(2, 0));
        smoothButton.setBounds(toggles.reduced(2, 0));
        y += rowHeight;
        aloneButton.setBounds(pad + 2, y + 4, inner - 4, rowHeight - 8);
        y += rowHeight + 10;
        clearButton.setBounds(pad, y, inner / 2 - 3, 30);
        removeButton.setBounds(pad + inner / 2 + 3, y, inner - inner / 2 - 3, 30);
        y += 42;
        content.setSize(width, y);
    }

    void paintContent(juce::Graphics& g)
    {
        const int width = content.getWidth() - pad * 2;
        const auto state = owner.maskEditor.getState();
        if (!state.editing)
        {
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::Type::panelTitle());
            g.drawText("Cut a subject out", pad, 12, width, 18, juce::Justification::centredLeft);
            g.setColour(LyricTheme::muted);
            g.setFont(LyricTheme::Type::caption());
            g.drawFittedText("Select a video clip, then lift its subject: it goes onto a layer above, cut out along an outline you "
                             "draw on the preview and follow through the clip. Give it effects and transitions of its own.",
                             pad, 32, width, 46, juce::Justification::topLeft, 3);
            drawSection(g, { pad, subjectsTop, width, sectionHeight }, "SUBJECTS");
            if (subjects.isEmpty())
            {
                g.setColour(LyricTheme::subtle);
                g.setFont(LyricTheme::Type::caption());
                g.drawText("None yet", pad, subjectsTop + sectionHeight + 2, width, 20, juce::Justification::centredLeft);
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
        if (!state.onClip) line = "The clip plays " + TimingUI::clock(state.clipStart) + " - " + TimingUI::clock(state.clipEnd) + ": go to it to draw";
        else if (state.drawing) line = "Click around the subject; click the first point (or press Return) to close";
        else if (!state.hasOutline) line = "Click around the subject on the preview, point by point";
        else line = juce::String(state.keys) + (state.keys == 1 ? " key" : " keys") + "  /  "
                  + (state.keyHere ? "a key here (" + TimingUI::clock(state.sourceTime) + " into the file)"
                                   : juce::String("between keys: a change here keys it"));
        g.drawFittedText(line, pad, 34, width, 30, juce::Justification::topLeft, 2);
        if (previousButton.isVisible()) drawSection(g, { pad, keysTop, width, sectionHeight }, "KEYS");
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
    masking->refresh();
}

void ProjectWindow::focusSearch()
{
    showTab(designTab);
    design->focusSearch();
}

void ProjectWindow::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context.project) design->refresh();
    masking->refresh();
}

void ProjectWindow::startMasking(const juce::String& clipId)
{
    const auto clip = context.project.findClip(clipId);
    if (!clip.isValid()) return;
    const auto kind = TimingProject::kindOf(clip.getParent());
    juce::String subject;
    if (kind == LayerKind::subject) subject = clipId;
    else if (kind == LayerKind::video)
    {
        const bool existed = context.project.subjectClipFor(clipId, false).isNotEmpty();
        if (!existed) context.project.beginTransaction("Lift a subject");
        subject = context.project.subjectClipFor(clipId, true);
        if (!existed) context.notice("Lifted onto " + context.project.findClip(subject).getParent()[name].toString()
                                     + ": now outline the subject on the preview");
    }
    else
    {
        context.notice("Masking works on video clips: select one");
        return;
    }
    showTab(maskingTab);
    maskEditor.edit(subject);
    context.selectClips({ subject });
    const double start = context.sourceOf(context.project.findClip(subject))[TimingIds::start];
    if (!std::isfinite(start) || start < 0.0)
        context.notice("Time the clip first (Start timing in its media script): its subject shows where the clip plays");
    else
    {
        const auto state = maskEditor.getState();
        if (state.editing && !state.onClip) maskEditor.goToClip();
    }
}

bool ProjectWindow::isMasking() const
{
    return getTab() == maskingTab && isVisible() && maskEditor.getState().editing;
}

juce::String ProjectWindow::getSoloLayer() const
{
    if (!isMasking() || !masking->showsAlone()) return {};
    const auto clip = context.project.findClip(maskEditor.getSubject());
    return clip.isValid() ? clip.getParent()[id].toString() : juce::String();
}

void ProjectWindow::setPlayhead(double seconds) { maskEditor.setPlayhead(seconds); }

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
