#include "LooksLibrary.h"
#include "AudioVisual.h"
#include "FrameFormats.h"
#include "HoverHelp.h"
#include "LookLibrary.h"
#include "PluginProcessor.h"
#include "PresetBlend.h"
#include "TimingLooks.h"
#include "TimingRender.h"
#include "Transparency.h"

using namespace TimingIds;

namespace
{
juce::String showLookLabel()
{
   #if JUCE_WINDOWS
    return "Show in File Explorer";
   #else
    return "Show in Finder";
   #endif
}

void setUp(juce::Component& parent, juce::TextButton& button, bool primary)
{
    parent.addAndMakeVisible(button);
    LyricTheme::setStyle(button, primary ? LyricTheme::ButtonStyle::primary : LyricTheme::ButtonStyle::secondary);
}
}

LooksLibrary::LooksLibrary(TimingContext& c, PresetManager& manager, bool saving) : context(c), presets(manager), saveMode(saving)
{
    setTitle(saveMode ? "Save the clip's look" : "Looks library");
    setWantsKeyboardFocus(true);
    presets.loadPresets();
    buildList();

    addAndMakeVisible(list);
    list.setTitle("Looks");
    list.setModel(this);
    list.setRowHeight(36);
    list.setOutlineThickness(0);
    list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.getViewport()->setScrollBarThickness(5);

    if (saveMode)
    {
        addAndMakeVisible(nameEditor);
        const auto primary = context.project.findClip(context.getPrimaryClip());
        nameEditor.setText(primary.isValid() ? context.clipName(primary).substring(0, 40) + " look" : juce::String("My look"));
        nameEditor.setFont(LyricTheme::ui(14.0f));
        nameEditor.setIndents(12, 10);
        nameEditor.selectAll();
        nameEditor.onReturnKey = [this] { save(false); };
        nameEditor.onEscapeKey = [this] { close(); };
        nameEditor.onTextChange = [this] { saveButton.setEnabled(nameEditor.getText().trim().isNotEmpty()); };
        setUp(*this, saveButton, true);
        saveButton.onClick = [this] { save(false); };
        setUp(*this, cancelButton, false);
        cancelButton.onClick = [this] { close(); };
        renderStill(nullptr);
    }
    else
    {
        setUp(*this, closeButton, false);
        closeButton.setTooltip("Close the Looks library (Escape)");
        closeButton.onClick = [this] { close(); };
        setUp(*this, applyButton, true);
        applyButton.onClick = [this] { applySelected(); };
        setUp(*this, deleteButton, false);
        deleteButton.onClick = [this] { confirmDelete(); };
        showButton.setButtonText(showLookLabel());
        setUp(*this, showButton, false);
        showButton.setTooltip("Shows this look's file, to copy or share (Project > Import look files brings looks in)");
        showButton.onClick = [this]
        {
            const auto file = LookLibrary::fileToShow(presets.getPresetByName(selectedName()), presets);
            if (file.existsAsFile()) file.revealToUser();
        };
        for (auto* label : { &nameLabel, &sourceLabel, &detailLabel, &placeholder })
        {
            addAndMakeVisible(label);
            label->setBorderSize(juce::BorderSize<int>(0));
        }
        nameLabel.setFont(LyricTheme::ui(22.0f, true));
        nameLabel.setColour(juce::Label::textColourId, LyricTheme::text);
        sourceLabel.setFont(LyricTheme::Type::overline());
        sourceLabel.setColour(juce::Label::textColourId, LyricTheme::subtle);
        detailLabel.setFont(LyricTheme::ui(11.5f));
        detailLabel.setColour(juce::Label::textColourId, LyricTheme::muted);
        placeholder.setText("Select a look", juce::dontSendNotification);
        placeholder.setColour(juce::Label::textColourId, LyricTheme::muted);
        placeholder.setJustificationType(juce::Justification::centred);
        showDetails(false);
        // Start on the first look.
        for (int row = 0; row < items.size(); ++row)
            if (!items.getReference(row).isHeader)
            {
                list.selectRow(row);
                break;
            }
    }
}

LooksLibrary::~LooksLibrary() { list.setModel(nullptr); }

void LooksLibrary::parentSizeChanged()
{
    if (auto* parent = getParentComponent()) setBounds(parent->getLocalBounds());
}

void LooksLibrary::focusInitialControl()
{
    if (saveMode) nameEditor.grabKeyboardFocus();
    else list.grabKeyboardFocus();
}

bool LooksLibrary::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return juce::Component::keyPressed(key);
}

void LooksLibrary::buildList()
{
    juce::StringArray factory, yours;
    for (const auto& preset : presets.getPresets()) (preset.isFactory ? factory : yours).add(preset.name);
    items.clear();
    if (!factory.isEmpty())
    {
        items.add({ (presets.isAudioLabEdition() ? "Audio Playground  /  " : "Hainstorm  /  ") + juce::String(factory.size()), true });
        for (const auto& look : factory) items.add({ look, false });
    }
    if (!yours.isEmpty())
    {
        items.add({ "Your looks  /  " + juce::String(yours.size()), true });
        for (const auto& look : yours) items.add({ look, false });
    }
}

juce::String LooksLibrary::selectedName() const
{
    const int row = list.getSelectedRow();
    if (row < 0 || row >= items.size() || items.getReference(row).isHeader) return {};
    return items.getReference(row).text;
}

void LooksLibrary::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= items.size()) return;
    const auto& item = items.getReference(row);
    const auto bounds = juce::Rectangle<int>(width, height).reduced(4, 3);
    if (selected && !item.isHeader)
    {
        g.setColour(LyricTheme::accent.withAlpha(0.13f));
        g.fillRoundedRectangle(bounds.toFloat(), 6.0f);
        g.setColour(LyricTheme::accent);
        g.fillRoundedRectangle((float)bounds.getX() + 1.0f, (float)bounds.getY() + 9.0f, 2.5f, (float)bounds.getHeight() - 18.0f, 1.25f);
    }
    g.setColour(item.isHeader ? LyricTheme::subtle : selected ? LyricTheme::text : LyricTheme::muted);
    g.setFont(item.isHeader ? juce::Font(LyricTheme::ui(10.0f, true)) : juce::Font(LyricTheme::ui(12.5f)));
    g.drawText(item.isHeader ? item.text.toUpperCase() : item.text, 16, item.isHeader ? 5 : 0, width - 36,
               height - (item.isHeader ? 5 : 0), juce::Justification::centredLeft, true);
}

void LooksLibrary::selectedRowsChanged(int)
{
    const auto look = selectedName();
    if (saveMode)
    {
        if (look.isNotEmpty()) nameEditor.setText(look, juce::dontSendNotification);
        return;
    }
    if (look.isEmpty())
    {
        showDetails(false);
        still = {};
        repaint();
        return;
    }
    const auto preset = presets.getPresetByName(look);
    nameLabel.setText(look, juce::dontSendNotification);
    sourceLabel.setText(preset.isFactory ? "HAINSTORM COLLECTION" : "YOUR COLLECTION", juce::dontSendNotification);
    const auto file = presets.getPresetFile(look);
    const bool yours = !preset.isFactory && file.existsAsFile();
    const auto selected = context.getChosenClips();
    juce::String detail = yours ? "Saved " + file.getLastModificationTime().formatted("%b %d, %Y")
                                : juce::String("Included with ") + Edition::productNameOf(presets.isAudioLabEdition());
    detail << "   /   " << (selected.isEmpty() ? juce::String("Select clips to apply it to")
                                               : "Applies to " + juce::String(selected.size()) + (selected.size() == 1 ? " clip" : " clips"));
    detailLabel.setText(detail, juce::dontSendNotification);
    showDetails(true);
    deleteButton.setVisible(yours);
    applyButton.setEnabled(!selected.isEmpty());
    renderStill(&preset);
    repaint();
}

void LooksLibrary::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    if (!saveMode && row >= 0 && row < items.size() && !items.getReference(row).isHeader) applySelected();
}

void LooksLibrary::returnKeyPressed(int)
{
    if (saveMode) save(false);
    else applySelected();
}

void LooksLibrary::showDetails(bool shown)
{
    for (auto* component : std::initializer_list<juce::Component*> { &nameLabel, &sourceLabel, &detailLabel, &showButton, &deleteButton, &applyButton })
        component->setVisible(shown);
    placeholder.setVisible(!shown);
}

void LooksLibrary::renderStill(const VisualPreset* preset)
{
    // The selected clip at a moment of its own, wearing the look (nothing in
    // the project changes): the snapshot is copied and the copy's clip dressed.
    const auto snapshot = context.processor.getSnapshot();
    auto dressed = std::make_shared<TimingSnapshot>(*snapshot);
    const auto primary = context.getPrimaryClip();
    double time = context.getPlayhead();
    for (auto& layer : dressed->layers)
        for (auto& clip : layer.clips)
            if (clip.id == primary)
            {
                if (preset != nullptr) clip.look = TimingLooks::appliedTo(clip.look, preset->look, layer.kind);
                if (time < clip.start || time >= clip.end) time = clip.start + juce::jmin(0.5, clip.length() * 0.5);
            }
    const auto format = FrameFormats::fromIndex((int)context.project.getSetting("frameFormat", 0));
    const auto size = FrameFormats::fit({ 0, 0, 640, 360 }, format);
    TimingRender::FrameRequest request;
    request.time = time;
    request.width = size.getWidth();
    request.height = size.getHeight();
    request.quality = 0.75f;
    request.audio = AudioVisual::demoFrame();
    request.bass = 0.45f;
    request.mid = 0.3f;
    request.treble = 0.2f;
    TimingRender::Renderer renderer;
    still = renderer.render(*dressed, request);
}

void LooksLibrary::applySelected()
{
    if (closing) return;
    const auto look = selectedName();
    if (look.isEmpty()) return;
    const auto selected = context.getChosenClips();
    if (selected.isEmpty())
    {
        context.notice("Select the clips to dress first (on the timeline or in a script), then apply a look");
        return;
    }
    context.processor.applyLookToEditingClips(presets.getPresetByName(look).look, look);
    context.notice("Applied " + look + " to " + (selected.size() == 1 ? juce::String("the clip") : juce::String(selected.size()) + " clips"));
    close();
}

void LooksLibrary::confirmDelete()
{
    const auto look = selectedName();
    if (look.isEmpty()) return;
    juce::Component::SafePointer<LooksLibrary> safe(this);
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Delete look?",
        "Delete \"" + look + "\" from your library?", "Delete", "Cancel", nullptr,
        juce::ModalCallbackFunction::create([safe, look](int result)
        {
            if (safe == nullptr || result == 0) return;
            safe->presets.deletePreset(look);
            safe->buildList();
            safe->list.updateContent();
            safe->list.deselectAllRows();
            safe->showDetails(false);
            safe->still = {};
            safe->repaint();
        }));
}

void LooksLibrary::save(bool confirmed)
{
    if (closing || confirming) return;
    const auto wanted = PresetManager::legalName(nameEditor.getText());
    if (wanted.isEmpty())
    {
        nameEditor.grabKeyboardFocus();
        return;
    }
    const auto primary = context.project.findClip(context.getPrimaryClip());
    if (!primary.isValid())
    {
        context.notice("Select the clip whose look to keep");
        close();
        return;
    }
    if (!confirmed)
        for (const auto& preset : presets.getPresets())
            if (!preset.isFactory && preset.name.equalsIgnoreCase(wanted))
            {
                confirming = true;
                juce::Component::SafePointer<LooksLibrary> safe(this);
                juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Replace look?",
                    "A look named \"" + wanted + "\" is in your library. Replace it?", "Replace", "Cancel", nullptr,
                    juce::ModalCallbackFunction::create([safe](int result)
                    {
                        if (safe == nullptr) return;
                        safe->confirming = false;
                        if (result != 0) safe->save(true);
                    }));
                return;
            }
    // The clip's look with the project's design: a whole look, as the library keeps them.
    const auto look = TimingLooks::merged(context.project.clipLook(primary), context.project.getDesign());
    const auto saved = presets.savePreset(PresetBlend::toPreset(look, wanted));
    if (saved.isEmpty()) context.notice("Could not save that look: is your Looks library folder writable?");
    else context.notice(saved == wanted ? "Saved the look \"" + saved + "\" to your Looks library"
                                        : "Factory looks cannot be changed: saved as \"" + saved + "\"");
    close();
}

void LooksLibrary::close()
{
    if (closing) return;
    closing = true;
    setVisible(false);
    if (onClose) onClose();
}

juce::Rectangle<int> LooksLibrary::panelArea() const
{
    const auto available = getLocalBounds().reduced(24, 32);
    return available.withSizeKeepingCentre(juce::jmin(980, available.getWidth()), juce::jmin(640, available.getHeight()));
}

int LooksLibrary::listWidth() const { return juce::jlimit(190, 300, (int)(panelArea().getWidth() * 0.32)); }

juce::Rectangle<int> LooksLibrary::detailArea() const
{
    const auto panel = panelArea();
    const int left = panel.getX() + 18 + listWidth() + 36;
    return { left, panel.getY() + 107, panel.getRight() - 26 - left, panel.getHeight() - 190 };
}

void LooksLibrary::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas.withAlpha(0.84f));
    const auto panel = panelArea();
    g.setColour(LyricTheme::panel);
    g.fillRoundedRectangle(panel.toFloat(), 12.0f);
    g.setColour(LyricTheme::border);
    g.drawRoundedRectangle(panel.toFloat().reduced(0.5f), 12.0f, 1.0f);
    g.setColour(LyricTheme::text);
    g.setFont(LyricTheme::ui(23.0f, true));
    g.drawText(saveMode ? "Save the clip's look" : "Looks", panel.getX() + 26, panel.getY() + 20, panel.getWidth() - 140, 31,
               juce::Justification::centredLeft);
    g.setColour(LyricTheme::muted);
    g.setFont(LyricTheme::ui(12.5f));
    g.drawText(saveMode ? "Keep this clip's look (with the project's design) for your next video."
                        : "A starting point for the selected clips. Each clip keeps a look of its own.",
               panel.getX() + 26, panel.getY() + 54, panel.getWidth() - 52, 20, juce::Justification::centredLeft);
    g.setColour(LyricTheme::borderSoft);
    g.drawHorizontalLine(panel.getY() + 88, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
    g.drawHorizontalLine(panel.getBottom() - 66, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
    g.drawVerticalLine(list.getRight() + 13, (float)panel.getY() + 106.0f, (float)panel.getBottom() - 83.0f);
    if (saveMode)
    {
        const auto detail = detailArea();
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::ui(10.0f, true));
        g.drawText("LOOK NAME", detail.withHeight(16), juce::Justification::centredLeft);
        g.setFont(LyricTheme::ui(11.5f));
        g.drawFittedText("Choose an existing name to update a look of yours.", detail.withY(detail.getY() + 75).withHeight(34),
                         juce::Justification::topLeft, 2);
    }
    if (still.isValid())
    {
        g.setColour(LyricTheme::canvas);
        g.fillRoundedRectangle(stillArea.toFloat(), 7.0f);
        {
            juce::Graphics::ScopedSaveState save(g);
            juce::Path clip;
            clip.addRoundedRectangle(stillArea.toFloat(), 7.0f);
            g.reduceClipRegion(clip);
            const auto placed = juce::RectanglePlacement(juce::RectanglePlacement::centred)
                                    .appliedTo(still.getBounds().toFloat(), stillArea.toFloat());
            if (context.project.getDesign().effects.bgTransparent >= 0.5f) Transparency::drawCheckerboard(g, placed);
            g.drawImage(still, placed);
        }
        g.setColour(LyricTheme::borderSoft);
        g.drawRoundedRectangle(stillArea.toFloat().reduced(0.5f), 7.0f, 1.0f);
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::ui(9.5f, true));
        g.drawText(context.getSelectedClips().isEmpty() ? "THE FRAME AT THE PLAYHEAD" : "THE SELECTED CLIP, WEARING IT",
                   stillArea.withY(stillArea.getBottom() + 10).withHeight(16), juce::Justification::centredLeft);
    }
}

void LooksLibrary::resized()
{
    const auto panel = panelArea();
    const auto detail = detailArea();
    list.setBounds(panel.getX() + 18, panel.getY() + 98, listWidth(), panel.getHeight() - 176);
    const int stillHeight = juce::jmin(juce::jmax(90, detail.getHeight() - 150), (int)(detail.getWidth() * 9.0 / 16.0));
    stillArea = { detail.getX(), detail.getY() + (saveMode ? 121 : 92), stillHeight * 16 / 9, stillHeight };
    const int actionY = panel.getBottom() - 50;
    if (saveMode)
    {
        nameEditor.setBounds(detail.getX(), detail.getY() + 24, detail.getWidth(), 42);
        saveButton.setBounds(panel.getRight() - 154, actionY, 128, 34);
        cancelButton.setBounds(panel.getRight() - 248, actionY, 84, 34);
        return;
    }
    closeButton.setBounds(panel.getRight() - 98, panel.getY() + 24, 72, 32);
    sourceLabel.setBounds(detail.withHeight(16));
    nameLabel.setBounds(detail.getX(), detail.getY() + 25, detail.getWidth(), 54);
    detailLabel.setBounds(detail.getX(), stillArea.getBottom() + 34, detail.getWidth(), 22);
    applyButton.setBounds(panel.getRight() - 154, actionY, 128, 34);
    const int showWidth = juce::GlyphArrangement::getStringWidthInt(LyricTheme::ui(14.0f), showLookLabel()) + 34;
    showButton.setBounds(panel.getRight() - 164 - showWidth, actionY, showWidth, 34);
    deleteButton.setBounds(showButton.getX() - 84, actionY, 74, 34);
    placeholder.setBounds(detail);
}

void LooksLibrary::mouseUp(const juce::MouseEvent& e)
{
    if (!panelArea().contains(e.getPosition())) close();
}
