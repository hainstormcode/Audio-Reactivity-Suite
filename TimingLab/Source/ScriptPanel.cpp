#include "ScriptPanel.h"
#include "HoverHelp.h"
#include "PluginProcessor.h"

using namespace TimingIds;

ScriptPanel::ScriptPanel(TimingContext& c, LyricManager& manager) : context(c), lyrics(manager), mediaEditor(c)
{
    setTitle("Scripts");
    tabs.onChange = [this](int tab)
    {
        showTab(tab);
        if (onTabChanged) onTabChanged(tab);
    };
    addAndMakeVisible(tabs);

    LyricTheme::setStyle(layerButton, LyricTheme::ButtonStyle::quiet);
    layerButton.onClick = [this] { showLayerMenu(); };
    addAndMakeVisible(layerButton);

    lyricEditor.setLyricManager(&lyrics);
    lastLyricVersion = lyrics.stateVersion.load();
    lyricEditor.onLyricsChanged = [this] { lastLyricVersion = lyrics.stateVersion.load(); update(); };
    lyricEditor.onNotice = [this](const juce::String& text) { context.notice(text); };
    lyricEditor.onSelectionChanged = [this](int row)
    {
        const auto& events = lyrics.getEvents();
        if (row >= 0 && row < (int)events.size() && events[(size_t)row].id.isNotEmpty())
            context.selectClips({ events[(size_t)row].id });
    };
    addAndMakeVisible(lyricEditor);
    addChildComponent(mediaEditor);

    context.project.addChangeListener(this);
    context.addChangeListener(this);
    update();
}

ScriptPanel::~ScriptPanel()
{
    context.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

void ScriptPanel::showTab(int tab)
{
    tabs.setCurrent(tab);
    lyricEditor.setVisible(tab == lyricTab);
    mediaEditor.setVisible(tab == mediaTab);
    update();
    resized();
}

void ScriptPanel::lyricsChangedElsewhere()
{
    if (lyrics.stateVersion.load() == lastLyricVersion) return;
    lastLyricVersion = lyrics.stateVersion.load();
    lyricEditor.rebuild();
    update();
}

void ScriptPanel::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    // (The processor has brought the lyric script up to date by now: it hears
    // the project first. Another text layer chosen shows its lines at once.)
    lyricsChangedElsewhere();
    if (source == &context)
    {
        // A lyric chunk selected elsewhere (the timeline): its line here.
        const auto primary = context.getPrimaryClip();
        const auto& events = lyrics.getEvents();
        for (size_t i = 0; i < events.size(); ++i)
            if (events[i].id == primary && primary.isNotEmpty())
            {
                if (lyricEditor.getSelectedRow() != (int)i) lyricEditor.selectRow((int)i, false);
                break;
            }
        mediaEditor.revealClip(primary);
    }
    update();
}

void ScriptPanel::update()
{
    // The layer each script is for, and how much of it is timed.
    const bool lyricShown = getTab() == lyricTab;
    const auto layer = context.project.findLayer(lyricShown ? context.getLyricLayer() : context.getMediaLayer());
    const auto layerName = (layer.isValid() ? layer[name].toString() : juce::String(lyricShown ? "No text layer" : "No video layer"))
                         + juce::String::fromUTF8(" \xe2\x96\xbe");
    if (layerButton.getButtonText() != layerName)
    {
        layerButton.setButtonText(layerName);
        resized();
    }
    layerButton.setTooltip(lyricShown ? "The text layer this script is for: choose another, or make a new one"
                                      : "The video layer this script is for: choose another, or make a new one");
    for (int tab = 0; tab < 2; ++tab)
    {
        const auto counted = context.project.findLayer(tab == lyricTab ? context.getLyricLayer() : context.getMediaLayer());
        int total = 0, timed = 0;
        for (const auto& clip : counted)
        {
            ++total;
            const double start = clip[TimingIds::start];
            if (std::isfinite(start) && start >= 0.0) ++timed;
        }
        tabs.setDetail(tab, total == 0 ? juce::String() : juce::String(timed) + "/" + juce::String(total),
                       total > 0 && timed == total ? LyricTheme::success : LyricTheme::subtle);
    }
}

void ScriptPanel::showLayerMenu()
{
    const bool lyricShown = getTab() == lyricTab;
    const auto kind = lyricShown ? LayerKind::text : LayerKind::video;
    const auto current = lyricShown ? context.getLyricLayer() : context.getMediaLayer();
    juce::PopupMenu menu;
    menu.addSectionHeader(lyricShown ? "Text layers" : "Video layers");
    juce::StringArray ids;
    const auto layers = context.project.getLayers();
    // Top first, as the timeline shows them.
    for (int i = layers.getNumChildren(); --i >= 0;)
    {
        const auto layer = layers.getChild(i);
        if (TimingProject::kindOf(layer) != kind) continue;
        ids.add(layer[id].toString());
        menu.addItem(ids.size(), layer[name].toString(), true, layer[id].toString() == current);
    }
    menu.addSeparator();
    menu.addItem(1000, lyricShown ? "New text layer" : "New video layer");
    juce::Component::SafePointer<ScriptPanel> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&layerButton), [safe, ids, lyricShown, kind](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto& c = safe->context;
        juce::String chosen;
        if (choice == 1000)
        {
            c.project.beginTransaction(lyricShown ? "New text layer" : "New video layer");
            chosen = c.project.addLayer(kind, lyricShown ? "Text 1" : "Video 1");
        }
        else chosen = ids[choice - 1];
        if (lyricShown) c.setLyricLayer(chosen);
        else c.setMediaLayer(chosen);
        safe->update();
    });
}

void ScriptPanel::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    g.setColour(LyricTheme::borderSoft);
    g.fillRect(0, headerHeight - 1, getWidth(), 1);
}

void ScriptPanel::resized()
{
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(headerHeight);
    const int room = juce::jmax(64, header.getWidth() - tabs.getIdealWidth());
    const int layerWidth = juce::jlimit(64, room,
                                        juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::button(), layerButton.getButtonText()) + 24);
    layerButton.setBounds(header.removeFromRight(layerWidth).reduced(6, 7));
    tabs.setBounds(header);
    lyricEditor.setBounds(bounds);
    mediaEditor.setBounds(bounds);
}
