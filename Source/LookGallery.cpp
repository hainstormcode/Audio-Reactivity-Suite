#include "LookGallery.h"
#include "FrameRenderer.h"
#include "PresetBlend.h"

// --- One card ---------------------------------------------------------------------------

class LookGallery::Card final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Card(LookGallery& galleryToUse, int itemIndex) : gallery(galleryToUse), index(itemIndex)
    {
        const auto& item = gallery.items[(size_t)index];
        setTitle("Look card: " + item.name);
        setTooltip(item.note.isNotEmpty() ? item.name + ": " + item.note
                                          : item.name + ". Hover to preview, click to apply to the snapshot you are editing.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    const int index;

    void paint(juce::Graphics& g) override
    {
        const auto& item = gallery.items[(size_t)index];
        auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(over ? LyricTheme::elevated : LyricTheme::raised);
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(over ? LyricTheme::accent : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, over ? 1.5f : 1.0f);

        auto content = bounds.reduced(5.0f);
        const float thumbHeight = content.getWidth() * 9.0f / 16.0f;
        const auto thumb = content.removeFromTop(thumbHeight);
        const auto& image = gallery.thumbnails[(size_t)index];
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(thumb, 4.0f);
            g.reduceClipRegion(clip);
            g.setColour(LyricTheme::canvas);
            g.fillRect(thumb);
            if (image.isValid())
                g.drawImage(image, thumb, juce::RectanglePlacement::fillDestination);
            else
            {
                g.setColour(LyricTheme::subtle);
                g.setFont(juce::FontOptions(10.0f));
                g.drawText("Rendering...", thumb, juce::Justification::centred, false);
            }
        }
        content.removeFromTop(4.0f);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(item.name, content.removeFromTop(15.0f), juce::Justification::centredLeft, true);
        g.setColour(item.kind == Tab::recipes ? LyricTheme::accent.withAlpha(0.9f) : LyricTheme::muted);
        g.setFont(juce::FontOptions(10.0f));
        const auto detail = item.kind == Tab::looks
            ? (item.isFactory ? juce::String() : juce::String("Yours  /  ")) + item.tags.joinIntoString(", ")
            : item.kind == Tab::stages ? item.tags.joinIntoString("") + (item.isFactory ? "" : "  /  yours")
                                       : juce::String("Recipe");
        g.drawText(detail, content.removeFromTop(13.0f), juce::Justification::centredLeft, true);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        over = true;
        repaint();
        if (gallery.onHover) gallery.onHover(&gallery.items[(size_t)index]);
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        over = false;
        repaint();
        if (gallery.onHover) gallery.onHover(nullptr);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown()) return;
        const auto item = gallery.items[(size_t)index]; // Copy: applying may refresh the gallery.
        if (e.mods.isPopupMenu()) { showMenu(item); return; }
        if (gallery.onApply) gallery.onApply(item);
    }

private:
    LookGallery& gallery;
    bool over = false;

    void showMenu(const Item& item)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        menu.addSectionHeader(item.name);
        menu.addItem(1, item.kind == Tab::stages ? "Apply this " + item.tags.joinIntoString("") + " stage"
                                                 : juce::String("Apply to this snapshot"));
        if (!item.isFactory && item.kind != Tab::recipes)
            menu.addItem(2, "Delete...");
        juce::Component::SafePointer<LookGallery> safe(&gallery);
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, item](int choice)
        {
            if (safe == nullptr) return;
            if (choice == 1 && safe->onApply) safe->onApply(item);
            if (choice == 2 && safe->onDelete) safe->onDelete(item);
        });
    }
};

// --- Gallery ------------------------------------------------------------------------------

LookGallery::LookGallery(PresetManager& library) : presets(library)
{
    setTitle("Looks gallery");
    for (auto* button : { &closeButton, &looksTab, &recipesTab, &stagesTab, &saveLookButton, &saveStageButton })
    {
        button->setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        button->setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.3f));
        button->setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        button->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
        addAndMakeVisible(button);
    }
    closeButton.setTooltip("Back to the look stack");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    looksTab.setTooltip("Whole looks: the Hainstorm collection and yours");
    recipesTab.setTooltip("Starting looks that combine several effects, with a note on how they work together");
    stagesTab.setTooltip("One stage of a look (a Lens, a palette, a light...) applied on top of the look you have");
    looksTab.onClick = [this] { showTab(Tab::looks); };
    recipesTab.onClick = [this] { showTab(Tab::recipes); };
    stagesTab.onClick = [this] { showTab(Tab::stages); };
    saveLookButton.setTooltip("Save the look you are editing to your library");
    saveStageButton.setTooltip("Save one stage of the look you are editing (for example just the Lens) to apply to other looks");
    saveLookButton.onClick = [this] { if (onSaveLook) onSaveLook(); };
    saveStageButton.onClick = [this] { if (onSaveStage) onSaveStage(); };
    showTab(Tab::looks);
    startTimerHz(10);
}

LookGallery::~LookGallery()
{
    stopTimer();
    ++generation;
    pool.removeAllJobs(true, 5000);
}

void LookGallery::refresh(const LookParams& current, const juce::String& lyric)
{
    currentLook = current;
    currentLook.blendBank.reset();
    currentLook.blendPosition = 0.0f;
    lyricText = lyric.isNotEmpty() ? lyric : juce::String("Words in motion");
    rebuildItems();
    rebuildVisible();
    queueThumbnails();
}

void LookGallery::showTab(Tab newTab)
{
    tab = newTab;
    filter.clear();
    looksTab.setToggleState(tab == Tab::looks, juce::dontSendNotification);
    recipesTab.setToggleState(tab == Tab::recipes, juce::dontSendNotification);
    stagesTab.setToggleState(tab == Tab::stages, juce::dontSendNotification);
    rebuildChips();
    rebuildVisible();
}

void LookGallery::rebuildItems()
{
    items.clear();
    const auto withProjectFont = [this](LookParams look)
    {
        look.fontChoice = currentLook.fontChoice;
        look.customFont = currentLook.customFont;
        look.lut = currentLook.lut;
        look.blendBank.reset();
        return look;
    };
    for (const auto& preset : presets.getPresets())
    {
        Item item;
        item.kind = Tab::looks;
        item.name = preset.name;
        item.isFactory = preset.isFactory;
        item.look = withProjectFont(preset.look);
        item.tags = LookLibrary::tagsFor(preset.look);
        items.push_back(std::move(item));
    }
    for (const auto& recipe : LookLibrary::recipes())
    {
        Item item;
        item.kind = Tab::recipes;
        item.name = recipe.name;
        item.note = recipe.note;
        item.look = withProjectFont(recipe.look);
        item.tags = LookLibrary::tagsFor(recipe.look);
        items.push_back(std::move(item));
    }
    for (const auto& stage : LookLibrary::loadStageLooks())
    {
        Item item;
        item.kind = Tab::stages;
        item.name = stage.name;
        item.note = stage.note;
        item.isFactory = stage.isFactory;
        item.stage = stage;
        item.tags = juce::StringArray(stageInfo(stage.stage).name);
        item.look = currentLook;
        LookLibrary::apply(item.look, stage);
        items.push_back(std::move(item));
    }
    thumbnails.assign(items.size(), juce::Image());
}

void LookGallery::rebuildChips()
{
    for (auto& chip : chips) removeChildComponent(chip.get());
    chips.clear();
    juce::StringArray names;
    if (tab == Tab::looks)
    {
        names.add("All");
        names.add("Yours");
        names.addArray(LookLibrary::allTags());
    }
    else if (tab == Tab::stages)
    {
        names.add("All");
        for (const auto& info : lookStages)
            if (LookLibrary::stageCanBeSaved(info.stage)) names.add(info.name);
    }
    for (const auto& name : names)
    {
        auto chip = std::make_unique<juce::TextButton>(name);
        chip->setColour(juce::TextButton::buttonColourId, LyricTheme::panel);
        chip->setColour(juce::TextButton::buttonOnColourId, LyricTheme::accent.withAlpha(0.35f));
        chip->setColour(juce::TextButton::textColourOffId, LyricTheme::muted);
        chip->setColour(juce::TextButton::textColourOnId, LyricTheme::text);
        chip->setToggleState(name == "All" ? filter.isEmpty() : filter == name, juce::dontSendNotification);
        chip->setTitle("Filter: " + name);
        chip->onClick = [this, name]
        {
            filter = name == "All" ? juce::String() : name;
            for (auto& other : chips)
                other->setToggleState(other->getButtonText() == (filter.isEmpty() ? juce::String("All") : filter),
                                      juce::dontSendNotification);
            rebuildVisible();
        };
        addAndMakeVisible(*chip);
        chips.push_back(std::move(chip));
    }
}

void LookGallery::rebuildVisible()
{
    visible.clear();
    for (size_t i = 0; i < items.size(); ++i)
    {
        const auto& item = items[i];
        if (item.kind != tab) continue;
        if (filter.isNotEmpty())
        {
            if (tab == Tab::looks && filter == "Yours" && item.isFactory) continue;
            if (filter != "Yours" && !item.tags.contains(filter)) continue;
        }
        visible.push_back((int)i);
    }
    for (auto& card : cards) removeChildComponent(card.get());
    cards.clear();
    for (const int index : visible)
    {
        auto card = std::make_unique<Card>(*this, index);
        addAndMakeVisible(*card);
        cards.push_back(std::move(card));
    }
    saveStageButton.setVisible(tab == Tab::stages || tab == Tab::looks);
    setSize(getWidth(), getContentHeight());
    resized();
    repaint();
    if (onLayoutChanged) onLayoutChanged();
}

int LookGallery::getNumVisibleItems() const { return (int)visible.size(); }

const LookGallery::Item* LookGallery::getVisibleItem(int index) const
{
    return index >= 0 && index < (int)visible.size() ? &items[(size_t)visible[(size_t)index]] : nullptr;
}

void LookGallery::queueThumbnails()
{
    const int job = ++generation;
    pool.removeAllJobs(false, 0);
    const auto text = lyricText;
    for (size_t i = 0; i < items.size(); ++i)
    {
        auto look = items[i].look;
        pool.addJob([this, job, i, look, text]
        {
            if (generation.load() != job) return;
            constexpr int width = 320, height = 180;
            juce::Image image(juce::Image::RGB, width, height, true);
            {
                juce::Graphics g(image);
                LyricRenderContext context;
                context.timed = true;
                context.cueIndex = 1;
                context.elapsed = 1.6;
                context.timelineTime = 11.6;
                context.duration = 3.0;
                context.wordCount = juce::StringArray::fromTokens(text, true).size();
                FrameRenderer::render(g, width, height, 11.6, text, look, 0.35f, 0.2f, 0.15f, 1.0f, 1, false, context);
            }
            if (generation.load() != job) return;
            const std::lock_guard<std::mutex> lock(renderedLock);
            rendered.emplace_back((int)i, image);
        });
    }
}

void LookGallery::timerCallback() { collectThumbnails(); }

void LookGallery::collectThumbnails()
{
    std::vector<std::pair<int, juce::Image>> ready;
    {
        const std::lock_guard<std::mutex> lock(renderedLock);
        ready.swap(rendered);
    }
    for (auto& [index, image] : ready)
        if (index >= 0 && index < (int)thumbnails.size())
        {
            thumbnails[(size_t)index] = image;
            for (auto& card : cards)
                if (card->index == index) card->repaint();
        }
}

LookGallery::Layout LookGallery::computeLayout() const
{
    Layout layout;
    const int width = juce::jmax(120, getWidth());
    int y = 6;
    layout.close = { width - 8 - 58, y + 4, 58, 26 };
    y += headerHeight;
    layout.tabs = { 8, y, width - 16, tabHeight - 4 };
    y += tabHeight + 4;
    // Chips wrap onto as many rows as they need.
    int x = 8;
    int rowY = y;
    for (const auto& chip : chips)
    {
        const int chipWidth = juce::GlyphArrangement::getStringWidthInt(juce::Font(juce::FontOptions(12.0f)),
                                                                     chip->getButtonText()) + 18;
        if (x + chipWidth > width - 8 && x > 8) { x = 8; rowY += chipHeight + 4; }
        layout.chips.push_back({ x, rowY, chipWidth, chipHeight });
        x += chipWidth + 4;
    }
    if (!chips.empty()) y = rowY + chipHeight + 10;
    const int columns = width >= 270 ? 2 : 1;
    const int cardWidth = (width - 16 - (columns - 1) * gap) / columns;
    const int cardHeight = (int)std::lround((cardWidth - 12) * 9.0 / 16.0) + 44;
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const int column = (int)i % columns, row = (int)i / columns;
        layout.cards.push_back({ 8 + column * (cardWidth + gap), y + row * (cardHeight + gap), cardWidth, cardHeight });
    }
    const int rows = ((int)cards.size() + columns - 1) / columns;
    y += rows * (cardHeight + gap) + 4;
    layout.footer = { 8, y, width - 16, footerHeight - 10 };
    y += footerHeight;
    layout.height = y + 6;
    return layout;
}

int LookGallery::getContentHeight() const { return computeLayout().height; }

void LookGallery::resized()
{
    const auto layout = computeLayout();
    closeButton.setBounds(layout.close);
    auto tabs = layout.tabs;
    const int tabWidth = tabs.getWidth() / 3;
    looksTab.setBounds(tabs.removeFromLeft(tabWidth).reduced(1, 0));
    recipesTab.setBounds(tabs.removeFromLeft(tabWidth).reduced(1, 0));
    stagesTab.setBounds(tabs.reduced(1, 0));
    for (size_t i = 0; i < chips.size() && i < layout.chips.size(); ++i) chips[i]->setBounds(layout.chips[i]);
    for (size_t i = 0; i < cards.size() && i < layout.cards.size(); ++i) cards[i]->setBounds(layout.cards[i]);
    auto footer = layout.footer;
    if (saveStageButton.isVisible())
    {
        saveLookButton.setBounds(footer.removeFromLeft(footer.getWidth() / 2 - 3));
        footer.removeFromLeft(6);
        saveStageButton.setBounds(footer);
    }
    else
        saveLookButton.setBounds(footer);
}

void LookGallery::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(11.0f));
    g.drawFittedText(tab == Tab::stages ? "One stage on top of your look. Hover to try, click to apply."
                                        : "Drawn with your lyric. Hover to try, click to apply.",
                     10, 6, getWidth() - 86, headerHeight - 6, juce::Justification::centredLeft, 2, 0.9f);
    if (cards.empty())
    {
        const auto layout = computeLayout();
        g.setColour(LyricTheme::subtle);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText(filter == "Yours" ? "No saved looks yet: Save look adds the one you are editing" : "Nothing here yet",
                   8, layout.footer.getY() - 34, getWidth() - 16, 24, juce::Justification::centred, true);
    }
}
