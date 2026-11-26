#include "DesignPanel.h"
#include "CurveEditor.h"
#include "FontLibrary.h"
#include "LyricLookAndFeel.h"
#include "LookModifiers.h"
#include "AudioRoutes.h"
#include "AppMode.h"
#include "Transparency.h"

namespace
{
// Tooltips that mention the DAW have an app version.
juce::String controlTooltip(const LookControl& control)
{
    if (AppMode::isStandalone() && juce::String(control.id) == "beat_amount")
        return "Master strength of every pulse below. Pulses follow the tempo set at the top of the timeline (BPM) "
               "(120 BPM when it is empty).";
    return control.tooltip;
}

const juce::Colour labelColour = LyricTheme::muted;

// A stage's mark: a small bar in its colour (Colour's is a spectrum).
void paintStageMark(juce::Graphics& g, LookStage stage, juce::Rectangle<float> area)
{
    if (stage == LookStage::colour)
    {
        juce::ColourGradient spectrum(juce::Colour(0xffff7eb6), area.getX(), area.getY(),
                                      juce::Colour(0xff5cb8ff), area.getX(), area.getBottom(), false);
        spectrum.addColour(0.5, juce::Colour(0xffffc46b));
        g.setGradientFill(spectrum);
    }
    else
        g.setColour(LyricTheme::stageColour((int)stage));
    g.fillRoundedRectangle(area, juce::jmin(area.getWidth(), area.getHeight()) * 0.5f);
}

}

// Keyframes take sliders' values (not toggles or choices).
static bool ClipKeysAllowed(const LookControl& control) { return !control.stepped(); }

// --- One control on a page ------------------------------------------------------

struct DesignPanel::ControlRow
{
    const LookControl* control = nullptr; // nullptr: the typeface row.
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<NonScrollSlider> slider;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<ColourSwatchButton> swatch; // Colours: opens the picker.
    std::unique_ptr<juce::TextButton> fontButton; // Typeface: opens the font browser.
    std::unique_ptr<KeyDiamond> key;             // Keyframes (when the panel has them).
    float swatchValue = 0.0f;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachment;
    std::unique_ptr<juce::ParameterAttachment> comboAttachment;
    int fontValue = 0; // Typeface row: a font_choice (FontLibrary.h).

    juce::String id() const { return control != nullptr ? juce::String(control->id) : juce::String("font_choice"); }
    LookPage page() const { return control != nullptr ? control->page : LookPage::type; }
    juce::String section() const { return control != nullptr ? juce::String(control->section) : juce::String("TYPEFACE"); }
    juce::Component& component() const
    {
        if (slider) return *slider;
        if (toggle) return *toggle;
        if (swatch) return *swatch;
        if (fontButton) return *fontButton;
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
        auto bounds = getLocalBounds().toFloat().reduced(1.0f, 2.0f);
        g.setColour((over ? LyricTheme::elevated : LyricTheme::raised).darker(down ? 0.1f : 0.0f));
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(over ? LyricTheme::borderStrong : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
        auto content = bounds.reduced(10.0f, 5.0f);
        content.removeFromLeft(18.0f);
        const auto centre = dotArea().getCentre();
        const auto stageColour = LyricTheme::stageColour((int)info.stage);
        if (info.bypassId != nullptr)
        {
            if (dotHover)
            {
                g.setColour(LyricTheme::text.withAlpha(0.12f));
                g.fillEllipse(juce::Rectangle<float>(18.0f, 18.0f).withCentre(centre));
            }
            const auto dot = juce::Rectangle<float>(8.0f, 8.0f).withCentre(centre);
            if (bypassed)
            {
                g.setColour(lit ? stageColour.withAlpha(0.85f) : LyricTheme::subtle);
                g.drawEllipse(dot.reduced(0.5f), 1.4f);
            }
            else
            {
                g.setColour(lit ? stageColour : LyricTheme::border);
                g.fillEllipse(dot);
            }
            if (solo)
            {
                g.setColour(LyricTheme::accent);
                g.drawEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre(centre), 1.3f);
            }
        }
        else
        {
            g.setColour(LyricTheme::subtle);
            g.fillRoundedRectangle(juce::Rectangle<float>(6.0f, 2.0f).withCentre(centre), 1.0f);
        }
        LyricIcons::draw(g, "chevronRight", content.removeFromRight(14.0f).withSizeKeepingCentre(13.0f, 13.0f),
                         over ? LyricTheme::text : LyricTheme::subtle);
        g.setColour(bypassed ? LyricTheme::muted : LyricTheme::text);
        g.setFont(LyricTheme::ui(12.5f, true));
        g.drawText(juce::String(info.name) + (bypassed ? "  (bypassed)" : solo ? "  (solo)" : ""),
                   content.removeFromTop(content.getHeight() * 0.52f), juce::Justification::bottomLeft, true);
        g.setColour(badge.isNotEmpty() ? LyricTheme::accent : LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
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

// --- A stage heading on the look stack ---------------------------------------------------

class DesignPanel::StageHeader final : public juce::Component
{
public:
    explicit StageHeader(const LookStageInfo& stageInfo) : info(stageInfo)
    {
        setTitle(juce::String("Stage: ") + info.name);
        setInterceptsMouseClicks(false, false);
    }

    const LookStageInfo& info;

    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(4, 2);
        auto title = area.removeFromTop(22).withTrimmedTop(6);
        paintStageMark(g, info.stage, title.removeFromLeft(3).toFloat().withSizeKeepingCentre(3.0f, 11.0f));
        title.removeFromLeft(7);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::overline().withHeight(10.5f));
        g.drawText(juce::String(info.name).toUpperCase(), title, juce::Justification::centredLeft, true);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
        g.drawFittedText(info.purpose, area.withTrimmedLeft(10), juce::Justification::topLeft, 2, 0.9f);
    }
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
        g.setColour(over ? LyricTheme::borderStrong : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
        auto content = bounds.reduced(10.0f, 2.0f);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(12.0f, true));
        g.drawText(name, content.removeFromLeft(content.getWidth() * 0.5f), juce::Justification::centredLeft, true);
        g.setColour(page ? LyricTheme::accent : LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption());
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
    LookPage page = LookPage::type;

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.0f, 3.0f);
        if (over || down)
        {
            g.setColour(LyricTheme::elevated.withAlpha(down ? 1.0f : 0.7f));
            g.fillRoundedRectangle(bounds, 6.0f);
        }
        auto content = bounds.reduced(8.0f, 0.0f);
        LyricIcons::draw(g, "chevronLeft", content.removeFromLeft(14.0f).withSizeKeepingCentre(14.0f, 14.0f),
                         over ? LyricTheme::text : LyricTheme::muted);
        content.removeFromLeft(4.0f);
        // Where the page is: its stage, then its name.
        const juce::String stageName = stageInfo(pageInfo(page).stage).name;
        g.setFont(LyricTheme::Type::caption());
        g.setColour(LyricTheme::subtle);
        const int stageWidth = juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), stageName + "  /  ");
        g.drawText(stageName + "  /  ", content.removeFromLeft((float)stageWidth), juce::Justification::centredLeft, false);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(12.5f, true));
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
        auto header = std::make_unique<StageHeader>(stage);
        addChildComponent(*header);
        stageHeaders.push_back(std::move(header));
    }
    for (const auto& info : lookPages)
    {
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

    for (auto* button : { &randomiseButton, &varyButton })
        addChildComponent(button);
    LyricTheme::setStyle(randomiseButton, LyricTheme::ButtonStyle::secondary, "dice");
    LyricTheme::setStyle(varyButton, LyricTheme::ButtonStyle::secondary, "sparkle");
    randomiseButton.setTooltip("A new random look");
    randomiseButton.onClick = [this] { randomise(); };
    varyButton.setTooltip("Nudge the look a little: the same idea, slightly different");
    varyButton.onClick = [this] { vary(); };

    fromImageButton.setTooltip(Edition::lyrics ? "Take the background and word colors from a picture, such as the cover art; the words are kept readable"
                                               : "Take the background and foreground colors from a picture, such as the cover art");
    fromImageButton.onClick = [this] { chooseImagePalette(); };
    lutButton.setTooltip("Load a .cube color lookup table (3D or 1D). It applies after the grade, at LUT strength, to every look in this project.");
    lutButton.onClick = [this] { if (onLoadLut) onLoadLut(); };
    lutClearButton.setTooltip("Remove the LUT from this project");
    lutClearButton.onClick = [this] { if (onClearLut) onClearLut(); };
    spamFontsButton.setTitle("Font spam fonts");
    spamFontsButton.setTooltip("Choose the typefaces Font spam cycles through. Every font is in until you leave it out.");
    spamFontsButton.onClick = [this] { if (onBrowseSpamFonts) onBrowseSpamFonts(); };
    addChildComponent(spamFontsButton);
    LyricTheme::setStyle(spamFontsButton, LyricTheme::ButtonStyle::secondary);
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
    curveEditor = std::make_unique<CurveEditor>();
    curveEditor->valueOf = [this](const juce::String& id) { return valueOf(id); };
    // (Through the point's slider: the same edit as dragging it.)
    curveEditor->setValue = [this](const juce::String& id, float value)
    {
        if (auto* row = rowFor(id); row != nullptr && row->slider != nullptr) row->slider->setValue(value, juce::sendNotificationSync);
    };
    curveEditor->onDragStart = [this](const juce::String& id)
    {
        if (parameters != nullptr)
            if (auto* parameter = parameters->getParameter(id)) parameter->beginChangeGesture();
    };
    curveEditor->onDragEnd = [this](const juce::String& id)
    {
        if (parameters != nullptr)
            if (auto* parameter = parameters->getParameter(id)) parameter->endChangeGesture();
    };
    addChildComponent(*curveEditor);

    updateVisibility();
}

DesignPanel::~DesignPanel()
{
    detachFromParameters();
}

namespace
{
// Any system or bundled typeface (not the custom slot, which may be empty).
int randomFontChoice(juce::Random& random)
{
    const int pick = random.nextInt(FontLibrary::choiceCount - 1);
    return pick < FontLibrary::customChoice ? pick : pick + 1;
}
}

void DesignPanel::addFontRow()
{
    auto row = std::make_unique<ControlRow>();
    row->label = std::make_unique<juce::Label>();
    row->label->setText("Typeface", juce::dontSendNotification);
    // The font browser is the one way to pick a font (FontBrowser.h): the row
    // shows the font in use and opens it.
    row->fontButton = std::make_unique<juce::TextButton>(FontLibrary::menuName(0));
    row->fontButton->setTitle("Lyric typeface");
    row->fontButton->setTooltip("The typeface of the words. Click to browse the fonts, with a preview, or to load a font file.");
    row->fontButton->onClick = [this, fontRow = row.get()]
    {
        if (onBrowseFonts) onBrowseFonts(fontRow->fontValue);
    };
    rows.push_back(std::move(row));
}

void DesignPanel::showFont(ControlRow& row, int choice)
{
    row.fontValue = FontLibrary::clampChoice(choice);
    if (row.fontButton != nullptr) row.fontButton->setButtonText(FontLibrary::menuName(row.fontValue));
}

void DesignPanel::chooseFont(int choice)
{
    setControl("font_choice", (float)FontLibrary::clampChoice(choice));
}

void DesignPanel::chooseFontFile(const juce::File& file)
{
    if (!file.existsAsFile()) return;
    if (onCustomFontSelected) onCustomFontSelected(file);
    chooseFont(FontLibrary::customChoice);
}

void DesignPanel::addControl(const LookControl* control)
{
    auto row = std::make_unique<ControlRow>();
    row->control = control;
    row->label = std::make_unique<juce::Label>();
    row->label->setText(control->name, juce::dontSendNotification);
    row->label->setTooltip(controlTooltip(*control));
    const juce::String id = control->id;
    if (isColourControl(*control))
    {
        row->swatch = std::make_unique<ColourSwatchButton>();
        row->swatch->setTitle(control->name);
        row->swatch->setTooltip(juce::String(controlTooltip(*control)) + " Click to choose the color.");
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
        row->toggle->setTooltip(controlTooltip(*control));
        row->toggle->setColour(juce::ToggleButton::textColourId, LyricTheme::muted);
        row->toggle->setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
        row->toggle->setColour(juce::ToggleButton::tickDisabledColourId, LyricTheme::subtle);
        row->toggle->onClick = [this, control, toggle = row->toggle.get()]
        {
            if (onEdit) onEdit(control->id, toggle->getToggleState() ? 1.0f : 0.0f);
        };
    }
    else if (control->unit == ControlUnit::choice)
    {
        row->combo = std::make_unique<juce::ComboBox>();
        row->combo->setTitle(control->name);
        row->combo->setTooltip(controlTooltip(*control));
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
        row->slider->setComponentID(control->id); // names repeat across pages; ids don't
        row->slider->setDescription(controlTooltip(*control));
        row->slider->setTooltip(controlTooltip(*control));
        row->slider->setSliderStyle(juce::Slider::LinearHorizontal);
        row->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 57, 23);
        row->slider->setColour(juce::Slider::trackColourId, LyricTheme::accent);
        row->slider->setColour(juce::Slider::thumbColourId, LyricTheme::text);
        row->slider->setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
        row->slider->setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::canvas);
        row->slider->setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
        row->slider->onContextMenu = [this, control] { showControlMenu(*control); };
        // (Values shown by showValues use dontSendNotification: only edits land here.)
        row->slider->onValueChange = [this, control, slider = row->slider.get()]
        {
            if (onEdit) onEdit(control->id, (float)slider->getValue());
            if (control->page == LookPage::colour) repaint();
        };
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
        label.setFont(LyricTheme::Type::label());
        label.setColour(juce::Label::textColourId, labelColour);
        label.setInterceptsMouseClicks(true, false);
        label.addMouseListener(this, false);
        addChildComponent(label);
        if (row->control == nullptr)
        {
            LyricTheme::setStyle(*row->fontButton, LyricTheme::ButtonStyle::secondary);
            addChildComponent(*row->fontButton);
            row->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [this, fontRow = row.get()](float value) { showFont(*fontRow, juce::roundToInt(value)); }, apvts.undoManager);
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
            combo->setColour(juce::ComboBox::arrowColourId, LyricTheme::muted);
            combo->setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
            addChildComponent(*combo);
            row->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [combo](float value) { combo->setSelectedId(juce::roundToInt(value) + 1, juce::dontSendNotification); },
                apvts.undoManager);
            combo->onChange = [this, attachment = row->comboAttachment.get(), combo, id = row->id()]
            {
                if (combo->getSelectedId() <= 0) return;
                attachment->setValueAsCompleteGesture((float)(combo->getSelectedId() - 1));
                if (onEdit) onEdit(id, (float)(combo->getSelectedId() - 1));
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
            showFont(*row, juce::roundToInt(value));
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
        if (onEdit) onEdit(id, parameter->convertFrom0to1(parameter->convertTo0to1(value)));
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
    {
        backButton->pageName = pageInfo(page()).name;
        backButton->page = page();
    }
    updateVisibility();
    setSize(getWidth(), getContentHeight());
    resized();
    repaint();
    if (onLayoutChanged) onLayoutChanged();
}

bool DesignPanel::rowShown(const ControlRow& row) const
{
    return row.control != nullptr ? controlShown(*row.control) : pageShown(LookPage::type);
}

bool DesignPanel::stageShown(LookStage stage) const
{
    for (const auto& info : lookPages)
        if (stageFor(info.page) == stage && pageShown(info.page)) return true;
    return false;
}

LookStage DesignPanel::stageFor(LookPage shown) const
{
    return stageOf ? stageOf(shown) : pageInfo(shown).stage;
}

void DesignPanel::setFilter(std::function<bool(LookPage)> pages, std::function<bool(const LookControl&)> controls)
{
    pageFilter = std::move(pages);
    controlFilter = std::move(controls);
    if (!onStack() && !pageShown(page())) currentPage = stackPageId;
    rebuildResults();
    updateVisibility();
    setSize(getWidth(), getContentHeight());
    resized();
    repaint();
    if (onLayoutChanged) onLayoutChanged();
}

bool DesignPanel::rowVisible(const ControlRow& row) const
{
    if (row.control != nullptr && row.control->hidden) return false;
    if (onStack() || !rowShown(row)) return false;
    return row.page() == page(); // (No page shows the quick macros: they are in the app bar.)
}

void DesignPanel::updateVisibility()
{
    const bool searching = onStack() && search.getText().isNotEmpty();
    search.setVisible(false); // The search field is on top of the Design column (the editor's).
    randomiseButton.setVisible(onStack() && !searching);
    varyButton.setVisible(onStack() && !searching);
    for (auto& header : stageHeaders) header->setVisible(onStack() && !searching && stageShown(header->info.stage));
    for (auto& row : stackRows) row->setVisible(onStack() && !searching && pageShown(row->info.page));
    for (auto& result : results) result->setVisible(searching);
    backButton->setVisible(!onStack());
    audioRoutes->setVisible(!onStack() && page() == LookPage::audio);
    curveEditor->setVisible(!onStack() && page() == LookPage::grade && pageShown(LookPage::grade));
    fromImageButton.setVisible(showsImagePalette && !onStack() && page() == LookPage::colour);
    // (Only where the LUT's strength shows: Timing Lab's clip grade has none, the LUT being the project's.)
    const auto* lutAmount = findControl("grade_lut_amount");
    lutButton.setVisible(!onStack() && page() == LookPage::grade
                         && (!controlFilter || (lutAmount != nullptr && controlFilter(*lutAmount))));
    spamFontsButton.setVisible(!onStack() && page() == LookPage::fontSpam && pageShown(LookPage::fontSpam));
    if (spamFontsButton.isVisible()) showSpamFontCount();
    lutClearButton.setVisible(lutButton.isVisible() && lutName.isNotEmpty());
    if (audioRoutes->isVisible()) audioRoutes->refresh();
    for (auto& row : rows)
    {
        const bool visible = rowVisible(*row) && parameters != nullptr;
        row->label->setVisible(visible);
        row->component().setVisible(visible);
        if (row->key != nullptr) row->key->setVisible(visible);
    }
}

void DesignPanel::refreshKeyframes()
{
    if (!keyframeState) return;
    for (auto& row : rows)
        if (row->key != nullptr) row->key->setState(keyframeState(row->id()));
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
        if (pageShown(info.page)
            && (juce::String(info.name).toLowerCase().contains(query) || juce::String(info.blurb).toLowerCase().contains(query)))
        {
            auto result = std::make_unique<ResultRow>(info.name, "Page in " + juce::String(stageInfo(info.stage).name),
                                                      juce::String(pageId(info.page)), true);
            result->onClick = [this, id = pageId(info.page)] { search.clear(); rebuildResults(); if (onSearchCleared) onSearchCleared(); showPage(id); };
            addAndMakeVisible(*result);
            results.push_back(std::move(result));
        }
    for (const auto& control : lookControls)
    {
        if (control.hidden || results.size() >= 40 || !controlShown(control)) continue;
        const bool nameMatch = juce::String(control.name).toLowerCase().contains(query)
                            || juce::String(control.id).replaceCharacter('_', ' ').contains(query);
        const bool textMatch = juce::String(control.tooltip).toLowerCase().contains(query)
                            || juce::String(control.section).toLowerCase().contains(query);
        if (!nameMatch && !textMatch) continue;
        auto result = std::make_unique<ResultRow>(control.name, pageInfo(control.page).name, control.id, false);
        result->onClick = [this, id = juce::String(control.id)] { search.clear(); rebuildResults(); if (onSearchCleared) onSearchCleared(); revealControl(id); };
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
        if (search.getText().isNotEmpty())
        {
            for (const auto& result : results)
            {
                if (layout.result) layout.result(*result, full(resultHeight).reduced(8, 0));
                y += resultHeight;
            }
            return y + padding;
        }
        for (const auto& header : stageHeaders)
        {
            if (!stageShown(header->info.stage)) continue;
            if (layout.stage) layout.stage(*header, full(stageHeight).reduced(4, 0));
            y += stageHeight;
            for (const auto& row : stackRows)
                if (stageFor(row->info.page) == header->info.stage && pageShown(row->info.page))
                {
                    if (layout.stackRow) layout.stackRow(*row, full(stackRowHeight).reduced(8, 0));
                    y += stackRowHeight;
                }
        }
        // Randomise and Vary sit at the end of the stack.
        y += 10;
        if (layout.buttons) layout.buttons(full(buttonRowHeight).reduced(8, 0));
        y += buttonRowHeight;
        return y + padding;
    }

    if (layout.header) layout.header(full(backRowHeight).reduced(4, 0));
    y += backRowHeight;
    if (layout.description) layout.description(full(descriptionHeight).reduced(9, 0));
    y += descriptionHeight;
    if (page() == LookPage::colour && showsImagePalette)
    {
        if (layout.palette) layout.palette(full(paletteHeight).reduced(9, 3));
        y += paletteHeight;
    }
    for (const auto& row : rows)
    {
        if (row->page() != page() || !rowShown(*row)) continue;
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
        if (row->control != nullptr && juce::String(row->control->id) == "grade_balance")
        {
            // The curves' graph, then (under their heading) the points' sliders.
            y += 6;
            if (layout.curves) layout.curves(full(curveEditorHeight).reduced(9, 0));
            y += curveEditorHeight;
        }
        if (row->control != nullptr && juce::String(row->control->id) == "fsp_rate")
        {
            if (layout.spamFonts) layout.spamFonts(full(lutHeight).reduced(9, 3));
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
    layout.curves = [this](juce::Rectangle<int> r) { curveEditor->setBounds(r); };
    layout.spamFonts = [this](juce::Rectangle<int> r) { spamFontsButton.setBounds(r); };
    layout.palette = [this](juce::Rectangle<int> r)
    {
        fromImageButton.setBounds(r.removeFromTop(26));
    };
    layout.control = [this, labelWidth](ControlRow& row, juce::Rectangle<int> r, const juce::String&)
    {
        row.label->setBounds(9, r.getY() + 6, labelWidth, 27);
        int x = labelWidth + 14;
        if (keyframeState && row.slider != nullptr && row.control != nullptr && ClipKeysAllowed(*row.control))
        {
            if (row.key == nullptr)
            {
                row.key = std::make_unique<KeyDiamond>();
                const juce::String controlId = row.control->id;
                row.key->onClick = [this, controlId] { if (onKeyframeClicked) onKeyframeClicked(controlId); };
                row.key->onClearAll = [this, controlId] { if (onKeyframesCleared) onKeyframesCleared(controlId); };
                addChildComponent(*row.key);
                row.key->setState(keyframeState(controlId));
            }
            row.key->setBounds(x - 4, r.getY() + 10, 18, 20);
            row.key->setVisible(row.component().isVisible());
            x += 16;
        }
        row.component().setBounds(x, r.getY() + 5, juce::jmax(40, r.getWidth() - x - 9), 30);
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
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::caption());
        g.drawFittedText(juce::String(info.blurb) + ".", r.removeFromTop(16), juce::Justification::centredLeft, 1, 0.9f);
    };
    layout.control = [&g, this](ControlRow& row, juce::Rectangle<int> r, const juce::String& section)
    {
        if (section.isNotEmpty())
        {
            const int y = r.getY() - sectionHeight;
            g.setColour(LyricTheme::borderSoft);
            g.drawHorizontalLine(y + 1, 9.0f, (float)getWidth() - 9.0f);
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::overline());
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
                if (background && valueOf("bg_transparent") >= 0.5f)
                {
                    // Transparent background: half the swatch is see-through.
                    const auto clear = swatch.withTrimmedLeft(swatch.getWidth() * 0.5f).reduced(0.0f, 0.5f);
                    Transparency::drawCheckerboard(g, clear);
                }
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
        g.setFont(LyricTheme::ui(10.0f, true));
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
    if (curveEditor != nullptr && curveEditor->isVisible()) curveEditor->repaint();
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
    if (onDifferentPerSection) menu.addItem(50, "Different per section...");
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

// --- Randomise, vary --------------------------------------------------------------------

void DesignPanel::randomise(int stage)
{
    const auto included = [&](const LookControl& control)
    {
        return stage < 0 || (int)pageInfo(control.page).stage == stage;
    };
    int changedCount = 0;
    std::map<juce::String, float> values;
    for (const auto& control : lookControls)
    {
        if (!LookAdvice::randomisable(control) || !included(control) || !controlShown(control)) continue;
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
        // (The palette above also names controls this panel may not show.)
        if (const auto* control = findControl(id); control == nullptr || !controlShown(*control)) continue;
        setControl(id, value);
        ++changedCount;
    }
    if (stage < 0 || stage == (int)LookStage::words)
        if (parameters != nullptr && pageShown(LookPage::type) && random.nextFloat() < 0.5f)
            setControl("font_choice", (float)randomFontChoice(random));
    if (onNotice)
        onNotice(stage >= 0 ? juce::String("Randomized ") + stageInfo((LookStage)stage).name
                            : juce::String("Randomized ") + juce::String(changedCount) + " controls");
}

void DesignPanel::vary()
{
    int changedCount = 0;
    for (const auto& control : lookControls)
    {
        if (!LookAdvice::randomisable(control) || control.stepped() || !controlShown(control)) continue;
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

// --- Solo ------------------------------------------------------------------------------------------

PreviewOverride DesignPanel::getPreviewOverride() const
{
    PreviewOverride result;
    result.soloPage = soloPage;
    return result;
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
    if (row->page() == LookPage::quick && onRevealToolbarControl)
    {
        // The quick macros are in the app bar: the editor shows it there.
        if (onRevealToolbarControl) onRevealToolbarControl(paramId);
        return;
    }
    showPage(pageId(row->page()));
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
    imageChooser = std::make_unique<juce::FileChooser>("Choose a picture for the colors",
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
            safe->applyPalette(PaletteTools::fromImage(image), "Colors from " + file.getFileName());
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

void DesignPanel::setSearchText(const juce::String& text)
{
    if (text == search.getText()) return;
    search.setText(text, false);
    if (!onStack() && text.isNotEmpty()) showPage(stackPageId);
    rebuildResults();
    updateVisibility();
    setSize(getWidth(), getContentHeight());
    resized();
    repaint();
    if (onLayoutChanged) onLayoutChanged();
}

void DesignPanel::showSpamFontCount()
{
    const auto leftOut = FontLibrary::spamMask(valueOf("fsp_skip_a"), valueOf("fsp_skip_b"), valueOf("fsp_skip_c"));
    // (Counted with the custom font: whether one is loaded is the project's to say.)
    const int count = (int)FontLibrary::spamFonts(leftOut, false).size();
    const int all = FontLibrary::spamLibrarySize(false);
    spamFontsButton.setButtonText(count >= all ? juce::String("Fonts in the cycle: all...")
                                               : "Fonts in the cycle: " + juce::String(count) + " of " + juce::String(all) + "...");
}
