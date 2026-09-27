#include "DesignPanel.h"
#include "LyricLookAndFeel.h"
#include "LookModifiers.h"
#include "AudioRoutes.h"

namespace
{
const juce::Colour labelColour = LyricTheme::text.withAlpha(0.82f);

}

// --- One control on a page ------------------------------------------------------

struct DesignPanel::ControlRow
{
    const LookControl* control = nullptr; // nullptr: the typeface row.
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<NonScrollSlider> slider;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<ColourSwatchButton> swatch; // Colours: opens the picker.
    float swatchValue = 0.0f;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachment;
    std::unique_ptr<juce::ParameterAttachment> comboAttachment;
    int fontValue = 0; // Typeface row: 0-5 built in, 6 custom.

    juce::String id() const { return control != nullptr ? juce::String(control->id) : juce::String("font_choice"); }
    LookPage page() const { return control != nullptr ? control->page : LookPage::type; }
    juce::String section() const { return control != nullptr ? juce::String(control->section) : juce::String("TYPEFACE"); }
    juce::Component& component() const
    {
        if (slider) return *slider;
        if (toggle) return *toggle;
        if (swatch) return *swatch;
        return *combo;
    }
};

// --- A page row on the look stack --------------------------------------------------

class DesignPanel::StackRow final : public juce::Button
{
public:
    StackRow(const LookPageInfo& pageInfo, DesignPanel& panel) : juce::Button(pageInfo.name), info(pageInfo), owner(panel)
    {
        setTitle(juce::String("Look stack: ") + info.name);
        setTooltip(juce::String(info.name) + ": " + info.blurb + ". Click to edit."
                   + (info.bypassId != nullptr ? " Click the dot to try it (or to bypass it once set); Alt-click it to solo." : ""));
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    const LookPageInfo& info;
    juce::String badge;
    bool lit = false, bypassed = false, solo = false;

    juce::Rectangle<float> dotArea() const { return { 4.0f, 0.0f, 26.0f, (float)getHeight() }; }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(1.0f, 2.5f);
        g.setColour((over ? LyricTheme::elevated : LyricTheme::raised).darker(down ? 0.1f : 0.0f));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(over ? LyricTheme::accent.withAlpha(0.55f) : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);
        auto content = bounds.reduced(10.0f, 5.0f);
        content.removeFromLeft(18.0f);
        const auto centre = dotArea().getCentre();
        if (info.bypassId != nullptr)
        {
            if (dotHover)
            {
                g.setColour(LyricTheme::accent.withAlpha(0.22f));
                g.fillEllipse(juce::Rectangle<float>(18.0f, 18.0f).withCentre(centre));
            }
            const auto dot = juce::Rectangle<float>(8.0f, 8.0f).withCentre(centre);
            if (bypassed)
            {
                g.setColour(lit ? LyricTheme::accent.withAlpha(0.8f) : LyricTheme::muted);
                g.drawEllipse(dot.reduced(0.5f), 1.4f);
            }
            else
            {
                g.setColour(lit ? LyricTheme::accent : LyricTheme::border);
                g.fillEllipse(dot);
            }
            if (solo)
            {
                g.setColour(LyricTheme::accent);
                g.drawEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre(centre), 1.2f);
            }
        }
        else
        {
            g.setColour(LyricTheme::subtle);
            g.fillRoundedRectangle(juce::Rectangle<float>(6.0f, 2.0f).withCentre(centre), 1.0f);
        }
        const auto chevronArea = content.removeFromRight(14.0f);
        juce::Path chevron;
        const auto c = chevronArea.getCentre();
        chevron.startNewSubPath(c.x - 2.5f, c.y - 5.0f);
        chevron.lineTo(c.x + 2.5f, c.y);
        chevron.lineTo(c.x - 2.5f, c.y + 5.0f);
        g.setColour(over ? LyricTheme::text : LyricTheme::muted);
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(bypassed ? LyricTheme::muted : LyricTheme::text);
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(juce::String(info.name) + (bypassed ? "  (bypassed)" : solo ? "  (solo)" : ""),
                   content.removeFromTop(content.getHeight() * 0.5f), juce::Justification::bottomLeft, true);
        g.setColour(badge.isNotEmpty() ? LyricTheme::accent : LyricTheme::muted);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(badge.isNotEmpty() ? badge : juce::String(info.blurb), content, juce::Justification::topLeft, true);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const bool hover = info.bypassId != nullptr && dotArea().contains(e.position);
        if (hover != dotHover) { dotHover = hover; repaint(); }
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void mouseExit(const juce::MouseEvent& e) override { dotHover = false; juce::Button::mouseExit(e); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (info.bypassId != nullptr && dotArea().contains(e.position) && !e.mouseWasDraggedSinceMouseDown())
        {
            setState(juce::Button::buttonNormal);
            if (e.mods.isAltDown()) owner.soloPage = owner.soloPage == (int)info.page ? -1 : (int)info.page;
            else owner.toggleBypass(info);
            owner.refreshCreativeList();
            return;
        }
        juce::Button::mouseUp(e);
    }

private:
    DesignPanel& owner;
    bool dotHover = false;
};

// --- A stage heading on the look stack, with randomise and lock -------------------

class DesignPanel::StageHeader final : public juce::Component
{
public:
    StageHeader(const LookStageInfo& stageInfo, DesignPanel& panel) : info(stageInfo), owner(panel)
    {
        dice.setTooltip("Randomise this stage");
        dice.onClick = [this] { owner.randomise((int)info.stage); };
        lock.setTooltip("Lock this stage: Randomise and Vary leave it alone");
        lock.setClickingTogglesState(true);
        lock.onClick = [this] { owner.setStageLocked(info.stage, lock.getToggleState()); };
        for (auto* button : { &dice, &lock })
        {
            button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
            button->setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.35f));
            button->setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
            button->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
            addAndMakeVisible(button);
        }
        setTitle(juce::String("Stage: ") + info.name);
    }

    const LookStageInfo& info;
    juce::TextButton dice { "Dice" }, lock { "Lock" };

    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(4, 2);
        area.removeFromRight(102);
        g.setColour(LyricTheme::borderSoft);
        g.drawHorizontalLine(1, 4.0f, (float)getWidth() - 4.0f);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(juce::String(info.name).toUpperCase(), area.removeFromTop(20).withTrimmedTop(4),
                   juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(10.0f));
        g.drawFittedText(info.purpose, area, juce::Justification::topLeft, 2, 0.9f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(4, 8).removeFromRight(98);
        lock.setBounds(area.removeFromRight(46).withSizeKeepingCentre(46, 24));
        area.removeFromRight(4);
        dice.setBounds(area.removeFromRight(46).withSizeKeepingCentre(46, 24));
    }

private:
    DesignPanel& owner;
};

// --- A search result -----------------------------------------------------------------

class DesignPanel::ResultRow final : public juce::Button
{
public:
    ResultRow(juce::String title, juce::String detail, juce::String target, bool isPage)
        : juce::Button(title), name(std::move(title)), where(std::move(detail)), id(std::move(target)), page(isPage)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle("Search result: " + name);
    }
    juce::String name, where, id;
    bool page;

    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(1.0f, 2.0f);
        g.setColour(over ? LyricTheme::elevated : LyricTheme::raised);
        g.fillRoundedRectangle(bounds, 6.0f);
        auto content = bounds.reduced(10.0f, 2.0f);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(name, content.removeFromLeft(content.getWidth() * 0.5f), juce::Justification::centredLeft, true);
        g.setColour(page ? LyricTheme::accent : LyricTheme::muted);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(where, content, juce::Justification::centredRight, true);
    }
};

// --- "< Look stack" link shown above a page's controls -------------------------------

class DesignPanel::BackButton final : public juce::Button
{
public:
    BackButton() : juce::Button("Back to the look stack")
    {
        setTitle("Back to the look stack");
        setTooltip("Back to every stage of the look");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    juce::String pageName;

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.0f, 3.0f);
        if (over || down)
        {
            g.setColour(LyricTheme::elevated.withAlpha(down ? 1.0f : 0.7f));
            g.fillRoundedRectangle(bounds, 6.0f);
        }
        auto content = bounds.reduced(8.0f, 0.0f);
        const auto arrowArea = content.removeFromLeft(12.0f);
        const auto c = arrowArea.getCentre();
        juce::Path arrow;
        arrow.startNewSubPath(c.x + 2.5f, c.y - 5.0f);
        arrow.lineTo(c.x - 2.5f, c.y);
        arrow.lineTo(c.x + 2.5f, c.y + 5.0f);
        g.setColour(LyricTheme::accent);
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        content.removeFromLeft(6.0f);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(pageName, content, juce::Justification::centredLeft, true);
    }
};

// --- Construction --------------------------------------------------------------------

DesignPanel::DesignPanel()
{
    addFontRow();
    // Bypass switches get rows too (never shown) so the stack's dots read
    // the look being edited, like every other control.
    for (const auto& control : lookControls)
        addControl(&control);
    // The typeface row was added first; move it to just before Size.
    {
        auto font = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row->control == nullptr; });
        auto size = std::find_if(rows.begin(), rows.end(),
                                 [](const auto& row) { return row->control != nullptr && juce::String(row->control->id) == "text_size"; });
        if (font != rows.end() && size != rows.end())
        {
            auto moved = std::move(*font);
            rows.erase(font);
            size = std::find_if(rows.begin(), rows.end(),
                                [](const auto& row) { return row->control != nullptr && juce::String(row->control->id) == "text_size"; });
            rows.insert(size, std::move(moved));
        }
    }
    for (auto& row : rows) rowById[row->id()] = row.get();

    for (const auto& stage : lookStages)
    {
        auto header = std::make_unique<StageHeader>(stage, *this);
        addChildComponent(*header);
        stageHeaders.push_back(std::move(header));
    }
    for (const auto& info : lookPages)
    {
        if (info.page == LookPage::quick) continue; // Its knobs sit right on the stack.
        auto row = std::make_unique<StackRow>(info, *this);
        row->onClick = [this, page = info.page] { showPage(pageId(page)); };
        addChildComponent(*row);
        stackRows.push_back(std::move(row));
    }
    backButton = std::make_unique<BackButton>();
    backButton->onClick = [this] { showPage(stackPageId); };
    addChildComponent(*backButton);

    search.setTextToShowWhenEmpty("Search every control...", LyricTheme::muted);
    search.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
    search.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
    search.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    search.setColour(juce::TextEditor::textColourId, LyricTheme::text);
    search.setTitle("Search controls");
    search.setTooltip("Type a control's name (glow, blur, hue...) to find it on any page");
    search.onTextChange = [this] { rebuildResults(); updateVisibility(); resized(); if (onHeightChanged) onHeightChanged(); };
    search.onEscapeKey = [this] { search.clear(); rebuildResults(); updateVisibility(); resized(); if (onHeightChanged) onHeightChanged(); };
    addChildComponent(search);

    for (auto* button : { &randomiseButton, &varyButton, &compareButton })
    {
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        addChildComponent(button);
    }
    randomiseButton.setTooltip("A new random look for every stage that is not locked (Lock sits on each stage)");
    randomiseButton.onClick = [this] { randomise(); };
    varyButton.setTooltip("Nudge the unlocked stages a little: the same idea, slightly different");
    varyButton.onClick = [this] { vary(); };
    compareButton.setTooltip("Hold to see the look without this page (hold the \\\\ key anywhere for the same)");
    compareButton.onStateChange = [this] { setComparing(compareButton.isDown()); };

    fromImageButton.setTooltip("Take the background and word colours from a picture, such as the cover art; the words are kept readable");
    fromImageButton.onClick = [this] { chooseImagePalette(); };
    lutButton.setTooltip("Load a .cube colour lookup table (3D or 1D). It applies after the grade, at LUT strength, to every look in this project.");
    lutButton.onClick = [this] { if (onLoadLut) onLoadLut(); };
    lutClearButton.setTooltip("Remove the LUT from this project");
    lutClearButton.onClick = [this] { if (onClearLut) onClearLut(); };
    for (auto* button : { &lutButton, &lutClearButton })
    {
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        addChildComponent(button);
    }
    for (auto* button : { &fromImageButton })
    {
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        addChildComponent(button);
    }

    audioRoutes = std::make_unique<AudioRoutesList>([this]
    {
        return activeAudioRoutes([this](const char* id) { return valueOf(id); });
    });
    audioRoutes->onReveal = [this](const juce::String& id) { revealControl(id); };
    addChildComponent(*audioRoutes);

    updateVisibility();
}

DesignPanel::~DesignPanel()
{
    detachFromParameters();
}

void DesignPanel::addFontRow()
{
    auto row = std::make_unique<ControlRow>();
    row->label = std::make_unique<juce::Label>();
    row->label->setText("Typeface", juce::dontSendNotification);
    row->combo = std::make_unique<juce::ComboBox>();
    for (const auto* name : { "Default Sans", "Courier", "Typewriter", "Monaco", "Impact", "Georgia", "Custom font" })
        row->combo->addItem(name, row->combo->getNumItems() + 1);
    row->combo->addSeparator();
    row->combo->addItem("Choose font file...", 8);
    row->combo->setTitle("Lyric typeface");
    row->combo->setTooltip("Choose a built-in typeface, or use Choose font file to load or replace a custom font.");
    row->combo->onChange = [this, fontRow = row.get()]
    {
        auto* combo = fontRow->combo.get();
        const int selectedId = combo->getSelectedId();
        if (selectedId != 7 && selectedId != 8)
        {
            if (selectedId >= 1 && selectedId <= 6 && fontRow->comboAttachment != nullptr)
                fontRow->comboAttachment->setValueAsCompleteGesture((float)(selectedId - 1));
            return;
        }
        // The chooser is an action, not a value: restore the current item.
        combo->setSelectedId(fontRow->fontValue >= 6 ? 7 : fontRow->fontValue + 1, juce::dontSendNotification);
        if (!onCustomFontSelected || fontRow->comboAttachment == nullptr) return;
        auto chooser = std::make_shared<juce::FileChooser>(
            "Choose a font", juce::File::getSpecialLocation(juce::File::userHomeDirectory), "*.ttf;*.otf");
        juce::Component::SafePointer<DesignPanel> safeThis(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [chooser, safeThis, fontRow](const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (safeThis == nullptr || !file.existsAsFile() || !safeThis->onCustomFontSelected
                    || fontRow->comboAttachment == nullptr)
                    return;
                safeThis->onCustomFontSelected(file);
                if (safeThis == nullptr || fontRow->comboAttachment == nullptr) return;
                fontRow->comboAttachment->setValueAsCompleteGesture(6.0f);
                fontRow->combo->setSelectedId(7, juce::dontSendNotification);
            });
    };
    rows.push_back(std::move(row));
}

void DesignPanel::addControl(const LookControl* control)
{
    auto row = std::make_unique<ControlRow>();
    row->control = control;
    row->label = std::make_unique<juce::Label>();
    row->label->setText(control->name, juce::dontSendNotification);
    row->label->setTooltip(control->tooltip);
    const juce::String id = control->id;
    if (isColourControl(*control))
    {
        row->swatch = std::make_unique<ColourSwatchButton>();
        row->swatch->setTitle(control->name);
        row->swatch->setTooltip(juce::String(control->tooltip) + " Click to choose the colour.");
        const auto spec = colourSpecFor(*control);
        row->swatch->colourNow = [this, spec] { return colourOf(spec, [this](const juce::String& part) { return valueOf(part); }); };
        row->swatch->onClick = [this, spec] { if (onPickColour) onPickColour(spec); };
        row->swatch->onMenu = [this, control] { showControlMenu(*control); };
    }
    else if (control->unit == ControlUnit::toggle)
    {
        row->toggle = std::make_unique<juce::ToggleButton>(control->name);
        row->toggle->setTitle(control->name);
        row->toggle->setButtonText("On");
        row->toggle->setTooltip(control->tooltip);
        row->toggle->setColour(juce::ToggleButton::textColourId, LyricTheme::muted);
        row->toggle->setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
        row->toggle->setColour(juce::ToggleButton::tickDisabledColourId, LyricTheme::subtle);
    }
    else if (control->unit == ControlUnit::choice)
    {
        row->combo = std::make_unique<juce::ComboBox>();
        row->combo->setTitle(control->name);
        row->combo->setTooltip(control->tooltip);
        if (juce::String(control->choices) == "@targets")
        {
            // Modulation targets, grouped by page (item ID = target index + 1).
            const auto& targets = LookModifiers::targets();
            row->combo->addItem(targets[0].name, 1);
            std::map<int, juce::PopupMenu> byPage;
            std::vector<int> order;
            for (size_t i = 1; i < targets.size(); ++i)
            {
                const int page = (int)targets[i].control->page;
                if (byPage.find(page) == byPage.end()) order.push_back(page);
                byPage[page].addItem((int)i + 1, targets[i].control->name);
            }
            for (int page : order)
                row->combo->getRootMenu()->addSubMenu(pageInfo((LookPage)page).name, byPage[page]);
        }
        else
        {
            const auto labels = juce::StringArray::fromTokens(control->choices != nullptr ? control->choices : "", "|", "");
            for (int i = 0; i < labels.size(); ++i)
                row->combo->addItem(labels[i], i + 1);
        }
    }
    else
    {
        row->slider = std::make_unique<NonScrollSlider>();
        row->slider->setTitle(control->name);
        row->slider->setDescription(control->tooltip);
        row->slider->setTooltip(control->tooltip);
        row->slider->setSliderStyle(juce::Slider::LinearHorizontal);
        row->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 57, 23);
        row->slider->setColour(juce::Slider::trackColourId, LyricTheme::accent);
        row->slider->setColour(juce::Slider::thumbColourId, LyricTheme::text);
        row->slider->setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
        row->slider->setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::raised);
        row->slider->setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
        row->slider->onContextMenu = [this, control] { showControlMenu(*control); };
        if (control->page == LookPage::colour)
            row->slider->onValueChange = [this] { repaint(); };
    }
    rows.push_back(std::move(row));
}

// --- Parameters -------------------------------------------------------------------------

void DesignPanel::attachToParameters(juce::AudioProcessorValueTreeState& apvts)
{
    parameters = &apvts;
    for (auto& row : rows)
    {
        auto* parameter = apvts.getParameter(row->id());
        if (parameter == nullptr) continue;
        auto& label = *row->label;
        label.setJustificationType(juce::Justification::centredLeft);
        label.setFont(juce::FontOptions(11.5f));
        label.setColour(juce::Label::textColourId, labelColour);
        label.setInterceptsMouseClicks(true, false);
        label.addMouseListener(this, false);
        addChildComponent(label);
        if (row->control == nullptr)
        {
            row->combo->setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
            row->combo->setColour(juce::ComboBox::textColourId, LyricTheme::text);
            row->combo->setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
            row->combo->setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
            addChildComponent(*row->combo);
            row->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [fontRow = row.get()](float value)
                {
                    fontRow->fontValue = juce::jlimit(0, 6, juce::roundToInt(value));
                    // Parameter restores and host automation must never launch a chooser.
                    fontRow->combo->setSelectedId(fontRow->fontValue >= 6 ? 7 : fontRow->fontValue + 1,
                                                  juce::dontSendNotification);
                }, apvts.undoManager);
            row->comboAttachment->sendInitialUpdate();
            continue;
        }
        const auto& control = *row->control;
        if (row->swatch)
        {
            addChildComponent(*row->swatch);
            row->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [swatchRow = row.get(), this](float value)
                {
                    swatchRow->swatchValue = value;
                    swatchRow->swatch->repaint();
                    repaint(); // Section swatches on the Colour page.
                }, apvts.undoManager);
            row->comboAttachment->sendInitialUpdate();
            continue;
        }
        if (row->slider)
        {
            addChildComponent(*row->slider);
            row->slider->setDoubleClickReturnValue(true, parameter->convertFrom0to1(parameter->getDefaultValue()));
            row->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                apvts, row->id(), *row->slider);
            row->slider->textFromValueFunction = [&control](double value) { return formatControlValue(control, value); };
            row->slider->valueFromTextFunction = [&control](const juce::String& text)
            {
                return text.getDoubleValue() / (control.unit == ControlUnit::percent ? 100.0 : 1.0);
            };
            row->slider->updateText();
        }
        else if (row->toggle)
        {
            addChildComponent(*row->toggle);
            row->toggleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
                apvts, row->id(), *row->toggle);
        }
        else
        {
            auto* combo = row->combo.get();
            combo->setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
            combo->setColour(juce::ComboBox::textColourId, LyricTheme::text);
            combo->setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
            combo->setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
            addChildComponent(*combo);
            row->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [combo](float value) { combo->setSelectedId(juce::roundToInt(value) + 1, juce::dontSendNotification); },
                apvts.undoManager);
            combo->onChange = [attachment = row->comboAttachment.get(), combo]
            {
                if (combo->getSelectedId() > 0)
                    attachment->setValueAsCompleteGesture((float)(combo->getSelectedId() - 1));
            };
            row->comboAttachment->sendInitialUpdate();
        }
    }
    updateVisibility();
}

void DesignPanel::detachFromParameters()
{
    for (auto& row : rows)
    {
        if (row->combo && row->control != nullptr) row->combo->onChange = nullptr;
        row->sliderAttachment.reset();
        row->toggleAttachment.reset();
        row->comboAttachment.reset();
    }
}

void DesignPanel::showValues(const std::function<float(const juce::String&)>& valueFor)
{
    for (auto& row : rows)
    {
        const float value = valueFor(row->id());
        if (!std::isfinite(value)) continue;
        if (row->control == nullptr)
        {
            row->fontValue = juce::jlimit(0, 6, juce::roundToInt(value));
            row->combo->setSelectedId(row->fontValue >= 6 ? 7 : row->fontValue + 1, juce::dontSendNotification);
        }
        else if (row->slider) row->slider->setValue(value, juce::dontSendNotification);
        else if (row->swatch) { row->swatchValue = value; row->swatch->repaint(); }
        else if (row->toggle) row->toggle->setToggleState(value >= 0.5f, juce::dontSendNotification);
        else row->combo->setSelectedId(juce::roundToInt(value) + 1, juce::dontSendNotification);
    }
    refreshCreativeList();
    repaint();
}

DesignPanel::ControlRow* DesignPanel::rowFor(const juce::String& id) const
{
    const auto found = rowById.find(id);
    return found != rowById.end() ? found->second : nullptr;
}

float DesignPanel::valueOf(const juce::String& id) const
{
    if (const auto* row = rowFor(id))
    {
        if (row->control == nullptr) return (float)row->fontValue;
        if (row->slider) return (float)row->slider->getValue();
        if (row->swatch) return row->swatchValue;
        if (row->toggle) return row->toggle->getToggleState() ? 1.0f : 0.0f;
        return (float)juce::jmax(0, row->combo->getSelectedId() - 1);
    }
    if (parameters != nullptr)
        if (const auto* value = parameters->getRawParameterValue(id)) return value->load();
    return 0.0f;
}

void DesignPanel::setControl(const juce::String& id, float value)
{
    if (parameters == nullptr) return;
    if (auto* parameter = parameters->getParameter(id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
        parameter->endChangeGesture();
    }
}

std::vector<float> DesignPanel::pageValues(LookPage page) const
{
    std::vector<float> values;
    for (const auto& control : lookControls)
        if (control.page == page) values.push_back(valueOf(control.id));
    return values;
}

float DesignPanel::defaultOf(const LookControl& control) const
{
    if (parameters != nullptr)
        if (auto* parameter = parameters->getParameter(control.id))
            return parameter->convertFrom0to1(parameter->getDefaultValue());
    return control.defaultValue;
}

void DesignPanel::toggleBypass(const LookPageInfo& info)
{
    if (info.bypassId == nullptr) return;
    const auto key = (int)info.page;
    // Turned on by the dot and not touched since: the dot puts it back.
    if (const auto tried = triedPages.find(key); tried != triedPages.end())
    {
        const bool untouchedSince = tried->second == pageValues(info.page);
        triedPages.erase(tried);
        if (untouchedSince)
        {
            for (const auto& control : lookControls)
                if (control.page == info.page) setControl(control.id, defaultOf(control));
            if (onNotice) onNotice(juce::String(info.name) + " is back to its defaults");
            return;
        }
    }
    // An effect nobody has touched: the dot switches it on to try it.
    bool untouched = true;
    for (const auto& control : lookControls)
        if (control.page == info.page && std::abs(valueOf(control.id) - defaultOf(control)) > 1.0e-4f)
            untouched = false;
    if (untouched)
    {
        if (info.page == LookPage::beat)
        {
            setControl("beat1_target", (float)LookModifiers::targetIndex("text_size"));
            setControl("beat1_depth", 0.06f);
        }
        else
        {
            const auto [id, value] = LookAdvice::pageSwitch(info);
            if (id.isEmpty()) return;
            setControl(id, value);
        }
        triedPages[key] = pageValues(info.page);
        if (onNotice) onNotice(juce::String(info.name) + " is on to try it. Click the dot again to put it back");
        return;
    }
    setControl(info.bypassId, valueOf(info.bypassId) >= 0.5f ? 0.0f : 1.0f);
}

// --- Pages and visibility -----------------------------------------------------------------

int DesignPanel::getPageId() const { return currentPage; }

void DesignPanel::showPage(int id)
{
    if (onStack() && id != stackPageId)
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            stackScroll = viewport->getViewPositionY();
    currentPage = id == stackPageId ? stackPageId : juce::jlimit(1, (int)LookPage::repetition + 1, id);
    if (!onStack())
        backButton->pageName = pageInfo(page()).name;
    comparing = false;
    updateVisibility();
    setSize(getWidth(), getContentHeight());
    resized();
    repaint();
    if (onLayoutChanged) onLayoutChanged();
}

bool DesignPanel::rowVisible(const ControlRow& row) const
{
    if (row.control != nullptr && row.control->hidden) return false;
    if (onStack()) return search.getText().isEmpty() && row.page() == LookPage::quick;
    return row.page() == page();
}

void DesignPanel::updateVisibility()
{
    const bool searching = onStack() && search.getText().isNotEmpty();
    search.setVisible(onStack());
    randomiseButton.setVisible(onStack() && !searching);
    varyButton.setVisible(onStack() && !searching);
    for (auto& header : stageHeaders) header->setVisible(onStack() && !searching);
    for (auto& row : stackRows) row->setVisible(onStack() && !searching);
    for (auto& result : results) result->setVisible(searching);
    backButton->setVisible(!onStack());
    compareButton.setVisible(!onStack() && page() != LookPage::type && page() != LookPage::colour);
    audioRoutes->setVisible(!onStack() && page() == LookPage::audio);
    fromImageButton.setVisible(!onStack() && page() == LookPage::colour);
    lutButton.setVisible(!onStack() && page() == LookPage::grade);
    lutClearButton.setVisible(lutButton.isVisible() && lutName.isNotEmpty());
    if (audioRoutes->isVisible()) audioRoutes->refresh();
    for (auto& row : rows)
    {
        const bool visible = rowVisible(*row) && parameters != nullptr;
        row->label->setVisible(visible);
        row->component().setVisible(visible);
    }
}

void DesignPanel::rebuildResults()
{
    // A result's click rebuilds the list: delete the old rows afterwards.
    for (auto& result : results)
    {
        removeChildComponent(result.get());
        staleResults.push_back(std::move(result));
    }
    results.clear();
    if (!staleResults.empty())
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<DesignPanel>(this)]
        {
            if (safe != nullptr) safe->staleResults.clear();
        });
    const auto query = search.getText().trim().toLowerCase();
    if (query.isEmpty()) return;
    for (const auto& info : lookPages)
        if (juce::String(info.name).toLowerCase().contains(query) || juce::String(info.blurb).toLowerCase().contains(query))
        {
            auto result = std::make_unique<ResultRow>(info.name, "Page in " + juce::String(stageInfo(info.stage).name),
                                                      juce::String(pageId(info.page)), true);
            result->onClick = [this, id = pageId(info.page)] { search.clear(); rebuildResults(); showPage(id); };
            addAndMakeVisible(*result);
            results.push_back(std::move(result));
        }
    for (const auto& control : lookControls)
    {
        if (control.hidden || results.size() >= 40) continue;
        const bool nameMatch = juce::String(control.name).toLowerCase().contains(query)
                            || juce::String(control.id).replaceCharacter('_', ' ').contains(query);
        const bool textMatch = juce::String(control.tooltip).toLowerCase().contains(query)
                            || juce::String(control.section).toLowerCase().contains(query);
        if (!nameMatch && !textMatch) continue;
        auto result = std::make_unique<ResultRow>(control.name, pageInfo(control.page).name, control.id, false);
        result->onClick = [this, id = juce::String(control.id)] { search.clear(); rebuildResults(); revealControl(id); };
        addAndMakeVisible(*result);
        // Name matches first.
        if (nameMatch)
        {
            auto position = std::find_if(results.begin(), results.end(), [](const auto& r) { return !r->page; });
            while (position != results.end() && juce::String((*position)->name).toLowerCase().contains(query)) ++position;
            results.insert(position, std::move(result));
        }
        else results.push_back(std::move(result));
    }
    if (results.empty())
    {
        auto none = std::make_unique<ResultRow>("No control matches", "try glow, blur, hue, size...", juce::String(), false);
        none->setEnabled(false);
        addAndMakeVisible(*none);
        results.push_back(std::move(none));
    }
}

// --- Layout -----------------------------------------------------------------------------------

int DesignPanel::walk(const Layout& layout) const
{
    int y = padding;
    const int width = getWidth();
    const auto full = [&](int height) { return juce::Rectangle<int>(0, y, width, height); };
    if (onStack())
    {
        if (layout.search) layout.search(full(searchHeight).reduced(8, 0));
        y += searchHeight + 6;
        if (search.getText().isNotEmpty())
        {
            for (const auto& result : results)
            {
                if (layout.result) layout.result(*result, full(resultHeight).reduced(8, 0));
                y += resultHeight;
            }
            return y + padding;
        }
        if (layout.buttons) layout.buttons(full(buttonRowHeight).reduced(8, 0));
        y += buttonRowHeight + 4;
        for (const auto& header : stageHeaders)
        {
            if (layout.stage) layout.stage(*header, full(stageHeight).reduced(4, 0));
            y += stageHeight;
            if (header->info.stage == LookStage::quick)
            {
                for (const auto& row : rows)
                    if (row->page() == LookPage::quick)
                    {
                        if (layout.control) layout.control(*row, full(rowHeight), {});
                        y += rowHeight;
                    }
                continue;
            }
            for (const auto& row : stackRows)
                if (row->info.stage == header->info.stage)
                {
                    if (layout.stackRow) layout.stackRow(*row, full(stackRowHeight).reduced(8, 0));
                    y += stackRowHeight;
                }
        }
        return y + padding;
    }

    if (layout.header) layout.header(full(backRowHeight).reduced(4, 0));
    y += backRowHeight;
    if (layout.description) layout.description(full(descriptionHeight).reduced(9, 0));
    y += descriptionHeight;
    if (page() == LookPage::colour)
    {
        if (layout.contrast) layout.contrast(full(contrastHeight).reduced(9, 2));
        y += contrastHeight;
        if (layout.palette) layout.palette(full(paletteHeight).reduced(9, 3));
        y += paletteHeight;
    }
    for (const auto& row : rows)
    {
        if (row->page() != page()) continue;
        const auto section = row->section();
        if (section.isNotEmpty()) y += sectionHeight;
        const int height = rowHeight;
        if (layout.control) layout.control(*row, full(height), section);
        y += height;
        if (row->control != nullptr && juce::String(row->control->id) == "grade_lut_amount")
        {
            if (layout.lut) layout.lut(full(lutHeight).reduced(9, 3));
            y += lutHeight;
        }
    }
    if (page() == LookPage::audio)
    {
        y += sectionHeight;
        if (layout.routes) layout.routes(full(audioRoutesHeight).reduced(8, 0));
        y += audioRoutesHeight + 8;
    }
    return y + padding;
}

int DesignPanel::getContentHeight() const
{
    return walk({});
}

void DesignPanel::resized()
{
    const int labelWidth = juce::jlimit(80, 96, getWidth() / 3);
    Layout layout;
    layout.search = [this](juce::Rectangle<int> r) { search.setBounds(r); };
    layout.result = [](ResultRow& row, juce::Rectangle<int> r) { row.setBounds(r); };
    layout.buttons = [this](juce::Rectangle<int> r)
    {
        randomiseButton.setBounds(r.removeFromLeft(r.getWidth() / 2 - 3));
        r.removeFromLeft(6);
        varyButton.setBounds(r);
    };
    layout.stage = [](StageHeader& header, juce::Rectangle<int> r) { header.setBounds(r); };
    layout.stackRow = [](StackRow& row, juce::Rectangle<int> r) { row.setBounds(r); };
    layout.header = [this](juce::Rectangle<int> r)
    {
        if (compareButton.isVisible())
        {
            compareButton.setBounds(r.removeFromRight(98).reduced(0, 5));
            r.removeFromRight(4);
        }
        backButton->setBounds(r);
    };
    layout.routes = [this](juce::Rectangle<int> r) { audioRoutes->setBounds(r); };
    layout.lut = [this](juce::Rectangle<int> r)
    {
        if (lutClearButton.isVisible())
        {
            lutClearButton.setBounds(r.removeFromRight(64));
            r.removeFromRight(6);
        }
        lutButton.setBounds(r);
    };
    layout.palette = [this](juce::Rectangle<int> r)
    {
        fromImageButton.setBounds(r.removeFromTop(26));
    };
    layout.control = [labelWidth](ControlRow& row, juce::Rectangle<int> r, const juce::String&)
    {
        row.label->setBounds(9, r.getY() + 6, labelWidth, 27);
        row.component().setBounds(labelWidth + 14, r.getY() + 5, juce::jmax(40, r.getWidth() - labelWidth - 23), 30);
    };
    walk(layout);
}

void DesignPanel::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    Layout layout;
    layout.description = [this, &g](juce::Rectangle<int> r)
    {
        const auto& info = pageInfo(page());
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(juce::String(info.blurb) + ".", r.removeFromTop(16), juce::Justification::centredLeft, 1, 0.9f);
        g.setColour(LyricTheme::accent.withAlpha(0.85f));
        g.setFont(juce::FontOptions(10.5f));
        g.drawFittedText(info.tryThis, r, juce::Justification::topLeft, 2, 0.9f);
    };
    layout.contrast = [this, &g](juce::Rectangle<int> r)
    {
        const auto contrast = LookAdvice::contrastOf([this](const juce::String& id) { return valueOf(id); });
        const bool guard = valueOf("contrast_guard") >= 0.5f;
        g.setColour(LyricTheme::raised);
        g.fillRoundedRectangle(r.toFloat(), 5.0f);
        const bool readable = contrast.shown >= 2.95f;
        g.setColour(readable ? LyricTheme::accent : LyricTheme::danger);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ (float)r.getX() + 11.0f, (float)r.getCentreY() }));
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(11.0f));
        juce::String text = "Contrast " + juce::String(contrast.asSet, 1) + ":1";
        if (guard && contrast.adjusted())
            text += "  ->  shown at " + juce::String(contrast.shown, 1) + ":1 (kept readable)";
        else
            text += contrast.asSet >= 4.5f ? "  (easy to read)" : contrast.asSet >= 3.0f ? "  (readable)" : "  (hard to read)";
        g.drawText(text, r.withTrimmedLeft(22), juce::Justification::centredLeft, true);
    };
    layout.control = [&g, this](ControlRow& row, juce::Rectangle<int> r, const juce::String& section)
    {
        if (section.isNotEmpty())
        {
            const int y = r.getY() - sectionHeight;
            g.setColour(LyricTheme::borderSoft);
            g.drawHorizontalLine(y + 1, 9.0f, (float)getWidth() - 9.0f);
            g.setColour(LyricTheme::subtle);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(section, 9, y + 5, getWidth() - 18, sectionHeight - 6, juce::Justification::centredLeft);
            if (page() == LookPage::colour && (section == "FOREGROUND" || section == "BACKGROUND"))
            {
                const bool background = section == "BACKGROUND";
                const auto colour = juce::Colour::fromHSV(
                    valueOf(background ? "background_hue" : "text_hue") / 360.0f,
                    valueOf(background ? "background_saturation" : "text_saturation"),
                    valueOf(background ? "background_value" : "foreground_value"), 1.0f);
                const juce::Rectangle<float> swatch((float)getWidth() - 100.0f, (float)y + 7, 20, 11);
                g.setColour(colour); g.fillRoundedRectangle(swatch, 2.0f);
                g.setColour(LyricTheme::border); g.drawRoundedRectangle(swatch, 2.0f, 1.0f);
                g.setColour(LyricTheme::muted);
                g.drawText("#" + colour.toDisplayString(false), getWidth() - 74, y + 4, 66, 17, juce::Justification::centredRight);
            }
        }
    };
    walk(layout);

    if (!onStack() && page() == LookPage::audio)
    {
        const auto r = audioRoutes->getBounds();
        g.setColour(LyricTheme::subtle);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("MOVED BY AUDIO (CLICK TO FIND)", 9, r.getY() - sectionHeight + 5, getWidth() - 18, sectionHeight - 6,
                   juce::Justification::centredLeft);
    }
}

void DesignPanel::paintOverChildren(juce::Graphics& g)
{
    if (highlightedControl.isEmpty()) return;
    const auto bounds = controlBounds(highlightedControl);
    if (bounds.isEmpty()) return;
    // Three quick pulses that fade out over the five seconds.
    const float age = (float)(juce::Time::getMillisecondCounterHiRes() / 1000.0 - highlightStart);
    const float fade = juce::jlimit(0.0f, 1.0f, 1.0f - age / (float)highlightSeconds);
    const float pulse = 0.55f + 0.45f * std::cos(age * juce::MathConstants<float>::twoPi / 1.4f);
    const float alpha = fade * fade * pulse;
    const auto box = bounds.toFloat().expanded(4.0f, 3.0f);
    g.setColour(LyricTheme::accent.withAlpha(alpha * 0.18f));
    g.fillRoundedRectangle(box, 6.0f);
    g.setColour(LyricTheme::accent.withAlpha(alpha));
    g.drawRoundedRectangle(box, 6.0f, 2.0f);
}

// --- Live state: dots, badges, hints --------------------------------------------------------

void DesignPanel::refreshCreativeList()
{
    // Colour swatches also depend on their saturation, value or mix.
    for (auto& row : rows)
        if (row->swatch != nullptr && row->swatch->isVisible()) row->swatch->repaint();
    const LookAdvice::ValueOf value = [this](const juce::String& id) { return valueOf(id); };
    for (auto& row : stackRows)
    {
        const bool lit = row->info.bypassId != nullptr && LookAdvice::pageOn(row->info, value);
        const bool bypassed = LookAdvice::pageBypassed(row->info, value);
        const bool solo = soloPage == (int)row->info.page;
        const auto badge = LookAdvice::interactionBadge(row->info.page, value);
        if (lit != row->lit || bypassed != row->bypassed || solo != row->solo || badge != row->badge)
        {
            row->lit = lit; row->bypassed = bypassed; row->solo = solo; row->badge = badge;
            row->repaint();
        }
    }
}

void DesignPanel::mouseUp(const juce::MouseEvent& e)
{
    // Right-click on a control's name opens its menu.
    if (e.mods.isPopupMenu())
        for (const auto& row : rows)
            if (row->control != nullptr && e.eventComponent == row->label.get())
            {
                showControlMenu(*row->control);
                return;
            }
}

// --- Right-click menu ----------------------------------------------------------------------

void DesignPanel::addPulse(const LookControl& control, int source, int rate)
{
    const int target = LookModifiers::targetIndex(control.id);
    if (target <= 0) return;
    int slot = 0;
    for (int k = 1; k <= 4 && slot == 0; ++k)
        if (valueOf("beat" + juce::String(k) + "_target") < 0.5f) slot = k;
    if (slot == 0)
    {
        if (onNotice) onNotice("All four Beat choreography pulses are in use: clear one on the Beat choreography page");
        return;
    }
    const juce::String prefix = "beat" + juce::String(slot) + "_";
    setControl(prefix + "target", (float)target);
    setControl(prefix + "source", (float)source);
    setControl(prefix + "depth", source == 0 ? 0.2f : 0.3f);
    if (source == 0) setControl(prefix + "rate", (float)rate);
    if (valueOf("byp_beat") >= 0.5f) setControl("byp_beat", 0.0f);
    if (valueOf("beat_amount") < 0.05f) setControl("beat_amount", 1.0f);
    if (onNotice)
        onNotice(juce::String(control.name) + (source == 0 ? " now pulses on the beat" : " now follows the music")
                 + " (Beat choreography, pulse " + juce::String(slot) + ")");
}

void DesignPanel::showControlMenu(const LookControl& control)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const juce::String id = control.id;
    menu.addSectionHeader(control.name);
    menu.addItem(1, "Reset to default");
    const bool modulatable = LookModifiers::targetIndex(id) > 0;
    std::vector<int> slotsOnThis;
    for (int k = 1; k <= 4; ++k)
        if ((int)std::lround(valueOf("beat" + juce::String(k) + "_target")) == LookModifiers::targetIndex(id) && modulatable)
            slotsOnThis.push_back(k);
    if (modulatable)
    {
        juce::PopupMenu pulse;
        pulse.addItem(10, "Every bar");
        pulse.addItem(11, "Every half bar");
        pulse.addItem(12, "Every beat");
        pulse.addItem(13, "Every eighth note");
        menu.addSubMenu("Pulse on the beat", pulse);
        juce::PopupMenu follow;
        follow.addItem(21, "The bass");
        follow.addItem(22, "The mids");
        follow.addItem(23, "The treble");
        menu.addSubMenu("Follow the level of", follow);
        if (!slotsOnThis.empty()) menu.addItem(30, "Stop pulsing / following");
    }
    menu.addSeparator();
    if (findControl(id) != nullptr)
        for (const auto& route : activeAudioRoutes([this](const char* rid) { return valueOf(rid); }))
            if (route.control == id) { menu.addItem(40, "Show in Moved by audio"); break; }
    menu.addItem(50, "Different per section...");
    juce::Component::SafePointer<DesignPanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
        [safe, &control, slotsOnThis](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 1)
            {
                if (safe->parameters != nullptr)
                    if (auto* parameter = safe->parameters->getParameter(control.id))
                        safe->setControl(control.id, parameter->convertFrom0to1(parameter->getDefaultValue()));
            }
            else if (choice >= 10 && choice <= 13) safe->addPulse(control, 0, choice - 9); // Rate: bar=1 ... eighth=4.
            else if (choice >= 21 && choice <= 23) safe->addPulse(control, choice - 20, 3);
            else if (choice == 30)
                for (int k : slotsOnThis) safe->setControl("beat" + juce::String(k) + "_target", 0.0f);
            else if (choice == 40) safe->showPage(pageId(LookPage::audio));
            else if (choice == 50 && safe->onDifferentPerSection) safe->onDifferentPerSection();
        });
}

// --- Randomise, vary, lock --------------------------------------------------------------------

void DesignPanel::setStageLocked(LookStage stage, bool locked)
{
    if (locked) lockedStages.insert(stage); else lockedStages.erase(stage);
    for (auto& header : stageHeaders)
        if (header->info.stage == stage) header->lock.setToggleState(locked, juce::dontSendNotification);
}

void DesignPanel::randomise(int stage)
{
    const auto included = [&](const LookControl& control)
    {
        const auto controlStage = pageInfo(control.page).stage;
        if (stage >= 0) return (int)controlStage == stage;
        return lockedStages.count(controlStage) == 0;
    };
    int changedCount = 0;
    std::map<juce::String, float> values;
    for (const auto& control : lookControls)
    {
        if (!LookAdvice::randomisable(control) || !included(control)) continue;
        const auto& info = pageInfo(control.page);
        const auto switchIds = LookAdvice::activeIdsOf(info);
        float value = 0.0f;
        if (control.stepped())
            value = (float)random.nextInt(juce::Range<int>((int)control.minimum, (int)control.maximum + 1));
        else
        {
            const auto range = LookAdvice::randomRange(control);
            value = range.low + random.nextFloat() * (range.high - range.low);
        }
        // Effects switch on now and then, so a random look is not all effects at once.
        if (info.bypassId != nullptr && switchIds.contains(control.id))
            value = random.nextFloat() < 0.3f ? juce::jmax(value, 0.5f) : 0.0f;
        values[control.id] = value;
    }
    // Palettes that read: light words on dark, or dark words on light.
    if (values.count("background_value"))
    {
        const bool light = random.nextFloat() < 0.35f;
        values["background_value"] = light ? 0.85f + 0.13f * random.nextFloat() : 0.02f + 0.18f * random.nextFloat();
        values["foreground_value"] = light ? 0.05f + 0.3f * random.nextFloat() : 0.8f + 0.2f * random.nextFloat();
        values["background_saturation"] = 0.5f * random.nextFloat();
        values["text_saturation"] = 0.8f * random.nextFloat();
    }
    for (const auto& [id, value] : values)
    {
        setControl(id, value);
        ++changedCount;
    }
    if ((stage < 0 && lockedStages.count(LookStage::words) == 0) || stage == (int)LookStage::words)
        if (parameters != nullptr && random.nextFloat() < 0.5f) setControl("font_choice", (float)random.nextInt(6));
    if (onNotice)
        onNotice(stage >= 0 ? juce::String("Randomised ") + stageInfo((LookStage)stage).name
                            : juce::String("Randomised ") + juce::String(changedCount) + " controls"
                              + (lockedStages.empty() ? juce::String() : " (locked stages kept)"));
}

void DesignPanel::vary()
{
    int changedCount = 0;
    for (const auto& control : lookControls)
    {
        if (!LookAdvice::randomisable(control) || control.stepped()) continue;
        if (lockedStages.count(pageInfo(control.page).stage) > 0) continue;
        const float current = valueOf(control.id);
        // Only what the look already uses: switched-off effects stay off.
        const auto& info = pageInfo(control.page);
        if (info.bypassId != nullptr && !LookAdvice::pageOn(info, [this](const juce::String& id) { return valueOf(id); }))
            continue;
        if (LookAdvice::activeIdsOf(info).contains(control.id)) continue;
        const float span = control.maximum - control.minimum;
        float next = current + (random.nextFloat() * 2.0f - 1.0f) * 0.08f * span;
        next = control.circular() ? control.minimum + std::fmod(next - control.minimum + span, span)
                                  : juce::jlimit(control.minimum, control.maximum, next);
        setControl(control.id, next);
        ++changedCount;
    }
    if (onNotice) onNotice("Varied " + juce::String(changedCount) + " controls a little");
}

// --- Solo and before/after ----------------------------------------------------------------------

PreviewOverride DesignPanel::getPreviewOverride() const
{
    PreviewOverride result;
    result.soloPage = soloPage;
    if (comparing && !onStack()) result.hiddenPage = (int)page();
    return result;
}

void DesignPanel::setComparing(bool held)
{
    comparing = held;
}

// --- Reveal ---------------------------------------------------------------------------------------

juce::Rectangle<int> DesignPanel::controlBounds(const juce::String& paramId) const
{
    if (const auto* row = rowFor(paramId); row != nullptr && row->label->isVisible())
        return row->label->getBounds().getUnion(row->component().getBounds());
    return {};
}

void DesignPanel::revealControl(const juce::String& paramId)
{
    const auto* row = rowFor(paramId);
    if (row == nullptr) return;
    if (row->page() == LookPage::quick) showPage(stackPageId);
    else showPage(pageId(row->page()));
    highlightedControl = paramId;
    highlightStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    startTimerHz(30);
    const auto bounds = controlBounds(paramId);
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>(); viewport != nullptr && !bounds.isEmpty())
        viewport->setViewPosition(0, juce::jmax(0, bounds.getCentreY() - viewport->getViewHeight() / 2));
    repaint();
}

void DesignPanel::timerCallback()
{
    const double age = juce::Time::getMillisecondCounterHiRes() / 1000.0 - highlightStart;
    if (highlightedControl.isEmpty() || age > highlightSeconds)
    {
        highlightedControl.clear();
        stopTimer();
    }
    repaint();
}

// --- Palette tools ----------------------------------------------------------------------------

void DesignPanel::applyPalette(const PaletteTools::Palette& palette, const juce::String& what)
{
    const auto values = palette.asArray();
    const auto& ids = PaletteTools::Palette::ids();
    for (size_t i = 0; i < ids.size(); ++i)
        setControl(ids[i], values[i]);
    if (onNotice) onNotice(what + ": contrast " + juce::String(palette.contrast(), 1) + ":1");
    repaint();
}

void DesignPanel::chooseImagePalette()
{
    imageChooser = std::make_unique<juce::FileChooser>("Choose a picture for the colours",
        juce::File::getSpecialLocation(juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
    juce::Component::SafePointer<DesignPanel> safe(this);
    imageChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe == nullptr || !file.existsAsFile()) return;
            const auto image = juce::ImageFileFormat::loadFrom(file);
            if (!image.isValid())
            {
                if (safe->onNotice) safe->onNotice("Could not read that picture");
                return;
            }
            safe->applyPalette(PaletteTools::fromImage(image), "Colours from " + file.getFileName());
        });
}

void DesignPanel::setLutName(const juce::String& name)
{
    if (name == lutName) return;
    lutName = name;
    lutButton.setButtonText(name.isEmpty() ? juce::String("Load .cube LUT...") : "LUT: " + name);
    updateVisibility();
    resized();
}
