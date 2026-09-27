#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookLibrary.h"
#include "PresetManager.h"
#include "LyricLookAndFeel.h"
#include <mutex>

// The Looks gallery: whole looks, recipes and stage looks as cards with
// thumbnails of the project's own lyric. Hovering a card previews it in the
// main preview; clicking applies it to the snapshot being edited. It lives in
// the right-hand rail, so the preview stays visible beside it.
class LookGallery final : public juce::Component, private juce::Timer
{
public:
    enum class Tab { looks, recipes, stages };

    struct Item
    {
        Tab kind = Tab::looks;
        juce::String name, note;
        juce::StringArray tags;  // Looks: mood tags. Stages: the stage name.
        bool isFactory = true;
        LookParams look;         // What applying it gives (stages: on top of the current look).
        LookLibrary::StageLook stage;
    };

    explicit LookGallery(PresetManager& presets);
    ~LookGallery() override;

    // Rebuilds the cards for the look being edited and the lyric on screen;
    // thumbnails render in the background.
    void refresh(const LookParams& current, const juce::String& lyric);
    void showTab(Tab tab);
    Tab getTab() const { return tab; }
    int getContentHeight() const;
    int getNumVisibleItems() const;
    // Moves finished thumbnails onto their cards (the timer does this too).
    void collectThumbnails();
    const Item* getVisibleItem(int index) const;

    std::function<void(const Item*)> onHover; // nullptr: the pointer left the cards.
    std::function<void(const Item&)> onApply;
    std::function<void(const Item&)> onDelete;
    std::function<void()> onClose, onSaveLook, onSaveStage, onLayoutChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Card;
    PresetManager& presets;
    Tab tab = Tab::looks;
    juce::String filter; // Tag (looks) or stage name (stages); empty: all.
    std::vector<Item> items;
    std::vector<int> visible; // Indices into items.
    std::vector<std::unique_ptr<Card>> cards;
    std::vector<std::unique_ptr<juce::TextButton>> chips;
    juce::TextButton closeButton { "Done" };
    juce::TextButton looksTab { "Looks" }, recipesTab { "Recipes" }, stagesTab { "Stages" };
    juce::TextButton saveLookButton { "Save look..." }, saveStageButton { "Save a stage..." };
    LookParams currentLook;
    juce::String lyricText;

    // Thumbnails: rendered one at a time on a worker, collected by the timer.
    juce::ThreadPool pool { 1 };
    std::mutex renderedLock;
    std::vector<std::pair<int, juce::Image>> rendered; // (item index, image), guarded.
    std::atomic<int> generation { 0 };
    std::vector<juce::Image> thumbnails;               // Per item, message thread.

    void rebuildItems();
    void rebuildVisible();
    void rebuildChips();
    void queueThumbnails();
    void timerCallback() override;
    struct Layout
    {
        juce::Rectangle<int> close, tabs, footer;
        std::vector<juce::Rectangle<int>> chips, cards;
        int height = 0;
    };
    Layout computeLayout() const;

    static constexpr int headerHeight = 36, tabHeight = 30, chipHeight = 24, footerHeight = 40, gap = 8;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LookGallery)
};
