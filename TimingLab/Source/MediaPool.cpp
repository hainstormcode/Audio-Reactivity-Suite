#include "MediaPool.h"
#include "HoverHelp.h"
#include "MediaService.h"
#include "PluginProcessor.h"

using namespace TimingIds;

namespace
{
juce::String showInFolderLabel()
{
   #if JUCE_WINDOWS
    return "Show in File Explorer";
   #else
    return "Show in Finder";
   #endif
}

// "1080p", "4K", or the size.
juce::String sizeName(int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    const int shorter = juce::jmin(width, height);
    if (shorter >= 2100) return "4K";
    if (shorter >= 1400) return "1440p";
    if (shorter >= 1060) return "1080p";
    if (shorter >= 700) return "720p";
    return juce::String(width) + "x" + juce::String(height);
}
}

// --- The tiles ---------------------------------------------------------------------------------------------

class MediaPool::Tiles final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Tiles(MediaPool& pool) : owner(pool), context(pool.context)
    {
        setTitle("Media files");
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);
    }

    std::function<void()> onImport;

    void refresh()
    {
        items.clear();
        for (const auto& item : context.project.getMedia())
        {
            Item entry;
            entry.id = item[id].toString();
            entry.name = item[name].toString();
            entry.file = TimingProject::mediaFile(item);
            entry.info = TimingProject::mediaInfo(item);
            entry.uses = context.project.clipsUsing(entry.id);
            items.push_back(entry);
        }
        if (std::none_of(items.begin(), items.end(), [this](const Item& item) { return item.id == selected; })) selected.clear();
        layOut(getWidth());
        repaint();
    }

    // The height for a width (the viewport sizes this component to it).
    int heightFor(int width) const
    {
        if (items.empty()) return 0;
        const auto grid = gridFor(width);
        const int rows = ((int)items.size() + grid.columns - 1) / grid.columns;
        return pad + rows * (grid.tileHeight + gap) - gap + pad;
    }

    void layOut(int width)
    {
        const int height = heightFor(width);
        if (getHeight() != height || getWidth() != width) setSize(width, height);
    }

    void paint(juce::Graphics& g) override
    {
        const auto grid = gridFor(getWidth());
        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto& item = items[i];
            const auto area = tileArea((int)i, grid).toFloat();
            const bool isSelected = item.id == selected, isHover = (int)i == hover;
            g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.14f) : isHover ? LyricTheme::elevated : LyricTheme::raised);
            g.fillRoundedRectangle(area, 6.0f);
            g.setColour(isSelected ? LyricTheme::accent : isHover ? LyricTheme::borderStrong : LyricTheme::borderSoft);
            g.drawRoundedRectangle(area.reduced(0.5f), 6.0f, isSelected ? 1.5f : 1.0f);

            auto content = area.reduced(5.0f);
            const auto picture = content.removeFromTop((float)grid.thumbHeight);
            const bool missing = isMissing(item);
            if (missing)
            {
                g.setColour(LyricTheme::canvas);
                g.fillRoundedRectangle(picture, 4.0f);
                g.setColour(LyricTheme::record);
                g.setFont(LyricTheme::Type::caption());
                g.drawFittedText(item.file.existsAsFile() ? "Cannot be read" : "File missing", picture.toNearestInt().reduced(4),
                                 juce::Justification::centred, 2);
            }
            else
            {
                const double at = juce::jmin(1.0, item.info.duration * 0.25);
                const auto still = context.media.thumbnail(item.file, at, grid.thumbHeight * 2);
                TimingUI::drawPicture(g, still, picture);
                if (!still.isValid())
                    TimingUI::drawKindMark(g, LayerKind::video, picture.withSizeKeepingCentre(22.0f, 22.0f), LyricTheme::subtle);
                // How long it is, on the picture.
                const auto lengthText = TimingUI::length(item.info.duration);
                const int lengthWidth = juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), lengthText) + 8;
                const auto badge = juce::Rectangle<float>((float)lengthWidth, 15.0f)
                                       .withPosition(picture.getRight() - (float)lengthWidth - 3.0f, picture.getBottom() - 18.0f);
                g.setColour(juce::Colours::black.withAlpha(0.62f));
                g.fillRoundedRectangle(badge, 3.0f);
                g.setColour(LyricTheme::text);
                g.setFont(LyricTheme::Type::caption().withHeight(10.0f));
                g.drawText(lengthText, badge, juce::Justification::centred, false);
            }
            if (item.uses > 0)
            {
                // In use: how many clips.
                const auto count = juce::String(item.uses);
                const auto dot = juce::Rectangle<float>(17.0f, 15.0f).withPosition(picture.getX() + 3.0f, picture.getY() + 3.0f);
                g.setColour(LyricTheme::accent);
                g.fillRoundedRectangle(dot, 7.0f);
                g.setColour(LyricTheme::onAccent);
                g.setFont(LyricTheme::ui(10.0f, true));
                g.drawText(count, dot, juce::Justification::centred, false);
            }
            content.removeFromTop(4.0f);
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::ui(11.5f, true));
            g.drawText(item.name, content.removeFromTop(15.0f), juce::Justification::centredLeft, true);
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption().withHeight(10.5f));
            juce::StringArray facts;
            if (const auto size = sizeName(item.info.width, item.info.height); size.isNotEmpty()) facts.add(size);
            if (item.info.frameRate > 0.0) facts.add(juce::String(item.info.frameRate, item.info.frameRate < 30.0 && std::abs(item.info.frameRate - std::round(item.info.frameRate)) > 0.01 ? 2 : 0) + " fps");
            g.drawText(facts.joinIntoString("  /  "), content.removeFromTop(13.0f), juce::Justification::centredLeft, true);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int over = tileAt(e.getPosition());
        if (over != hover)
        {
            hover = over;
            repaint();
            if (over >= 0)
            {
                const auto& item = items[(size_t)over];
                juce::String tip = item.name + ": " + item.file.getFullPathName();
                if (isMissing(item)) tip << ". The file is missing: right-click to find it.";
                else tip << ". Drag it into the media script or onto a video layer; double-click adds it to the end of the media script.";
                setTooltip(tip);
            }
            else setTooltip({});
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hover = -1;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStarted = false;
        const int index = tileAt(e.getPosition());
        selected = index >= 0 ? items[(size_t)index].id : juce::String();
        repaint();
        if (e.mods.isPopupMenu() && index >= 0) showMenu(items[(size_t)index]);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragStarted || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 5) return;
        const int index = tileAt(e.getMouseDownPosition());
        if (index < 0) return;
        auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
        if (container == nullptr) return;
        dragStarted = true;
        const auto& item = items[(size_t)index];
        container->startDragging(TimingUI::mediaDrag(item.id), this, juce::ScaledImage(dragImage(item)), false);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (const int index = tileAt(e.getPosition()); index >= 0) addToScript(items[(size_t)index]);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto found = std::find_if(items.begin(), items.end(), [this](const Item& item) { return item.id == selected; });
        if (found == items.end()) return false;
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            confirmRemove(*found);
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            addToScript(*found);
            return true;
        }
        return false;
    }

private:
    struct Item
    {
        juce::String id, name;
        juce::File file;
        VideoInfo info;
        int uses = 0;
    };
    struct Grid { int columns = 1, tileWidth = 100, tileHeight = 90, thumbHeight = 56; };

    MediaPool& owner;
    TimingContext& context;
    std::vector<Item> items;
    juce::String selected;
    int hover = -1;
    bool dragStarted = false;
    std::unique_ptr<juce::FileChooser> chooser;
    static constexpr int pad = 10, gap = 8, minimumTileWidth = 104, textHeight = 36;

    Grid gridFor(int width) const
    {
        Grid grid;
        grid.columns = juce::jmax(1, (width - pad * 2 + gap) / (minimumTileWidth + gap));
        grid.tileWidth = juce::jmax(40, (width - pad * 2 - gap * (grid.columns - 1)) / grid.columns);
        grid.thumbHeight = (grid.tileWidth - 10) * 9 / 16;
        grid.tileHeight = grid.thumbHeight + 10 + textHeight;
        return grid;
    }

    juce::Rectangle<int> tileArea(int index, const Grid& grid) const
    {
        const int column = index % grid.columns, row = index / grid.columns;
        return { pad + column * (grid.tileWidth + gap), pad + row * (grid.tileHeight + gap), grid.tileWidth, grid.tileHeight };
    }

    int tileAt(juce::Point<int> point) const
    {
        const auto grid = gridFor(getWidth());
        for (size_t i = 0; i < items.size(); ++i)
            if (tileArea((int)i, grid).contains(point)) return (int)i;
        return -1;
    }

    bool isMissing(const Item& item) const
    {
        if (!item.file.existsAsFile()) return true;
        const auto facts = context.media.factsOf(item.file);
        return facts.known && !facts.readable;
    }

    juce::Image dragImage(const Item& item) const
    {
        const auto still = context.media.thumbnail(item.file, juce::jmin(1.0, item.info.duration * 0.25), 140);
        juce::Image image(juce::Image::ARGB, 128, 72, true);
        juce::Graphics g(image);
        TimingUI::drawPicture(g, still, image.getBounds().toFloat(), 5.0f);
        g.setColour(LyricTheme::accent);
        g.drawRoundedRectangle(image.getBounds().toFloat().reduced(0.75f), 5.0f, 1.5f);
        image.multiplyAllAlphas(0.88f);
        return image;
    }

    void addToScript(const Item& item)
    {
        const auto layerId = context.getMediaLayer();
        if (layerId.isEmpty())
        {
            context.notice("Add a video layer first (Timeline > + Video layer)");
            return;
        }
        context.project.beginTransaction("Add " + item.name + " to the media script");
        const auto clipId = context.project.addVideoClip(layerId, item.id);
        if (clipId.isEmpty()) return;
        context.selectClips({ clipId });
        if (context.showScript) context.showScript(1);
        context.notice("Added " + item.name + " to the end of the media script");
    }

    void showMenu(const Item& item)
    {
        juce::PopupMenu menu;
        menu.addSectionHeader(item.name);
        menu.addItem(1, "Add to the media script");
        menu.addSeparator();
        menu.addItem(2, showInFolderLabel(), item.file.existsAsFile());
        if (isMissing(item)) menu.addItem(3, "Find the file...");
        menu.addSeparator();
        menu.addItem(4, item.uses > 0 ? "Remove from the project (and its " + juce::String(item.uses) + (item.uses == 1 ? " clip)" : " clips)")
                                      : juce::String("Remove from the project"));
        juce::Component::SafePointer<Tiles> safe(this);
        const auto chosen = item;
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, chosen](int choice)
        {
            if (safe == nullptr) return;
            if (choice == 1) safe->addToScript(chosen);
            else if (choice == 2) chosen.file.revealToUser();
            else if (choice == 3) safe->findFile(chosen);
            else if (choice == 4) safe->confirmRemove(chosen);
        });
    }

    void findFile(const Item& item)
    {
        auto start = item.file.getParentDirectory();
        while (!start.isDirectory() && start != start.getParentDirectory()) start = start.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser>("Find " + item.file.getFileName(), start, VideoReader::fileWildcard());
        juce::Component::SafePointer<Tiles> safe(this);
        const auto mediaId = item.id;
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe, mediaId](const juce::FileChooser& fc)
                             {
                                 const auto file = fc.getResult();
                                 if (safe == nullptr || !file.existsAsFile()) return;
                                 juce::String error;
                                 const auto reader = VideoReader::open(file, error);
                                 if (reader == nullptr)
                                 {
                                     safe->context.notice(file.getFileName() + ": " + error);
                                     return;
                                 }
                                 safe->context.media.forget(file);
                                 safe->context.project.beginTransaction("Find a media file");
                                 safe->context.project.relinkMedia(mediaId, file, reader->getInfo());
                                 safe->context.notice("Found it: " + file.getFileName());
                             });
    }

    void confirmRemove(const Item& item)
    {
        if (item.uses == 0)
        {
            context.project.beginTransaction("Remove " + item.name);
            context.project.removeMedia(item.id);
            context.pruneSelection();
            return;
        }
        juce::Component::SafePointer<Tiles> safe(this);
        const auto mediaId = item.id, title = item.name;
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Remove " + item.name + "?",
            juce::String(item.uses) + (item.uses == 1 ? " clip uses" : " clips use") + " this file. They are removed with it (Undo brings them back).",
            "Remove", "Cancel", nullptr,
            juce::ModalCallbackFunction::create([safe, mediaId, title](int result)
            {
                if (safe == nullptr || result == 0) return;
                safe->context.project.beginTransaction("Remove " + title);
                safe->context.project.removeMedia(mediaId);
                safe->context.pruneSelection();
            }));
    }
};

// --- The pool ----------------------------------------------------------------------------------------------

MediaPool::MediaPool(TimingContext& c) : context(c)
{
    setTitle("Media pool");
    tiles = std::make_unique<Tiles>(*this);
    viewport.setViewedComponent(tiles.get(), false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(6);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible(viewport);

    LyricTheme::setStyle(importButton, LyricTheme::ButtonStyle::secondary, "plus");
    importButton.setTooltip("Choose video files (and a song) to bring into the project (Command-I)");
    importButton.onClick = [this] { if (onImport) onImport(); };
    addAndMakeVisible(importButton);

    context.project.addChangeListener(this);
    context.media.addChangeListener(this);
    tiles->refresh();
}

MediaPool::~MediaPool()
{
    context.media.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

void MediaPool::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context.project) tiles->refresh();
    else tiles->repaint(); // A still or a file's facts arrived.
    repaint();
}

void MediaPool::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    const int count = context.project.getMedia().getNumChildren();
    TimingUI::drawPanelTitle(g, getLocalBounds().withHeight(headerHeight).withTrimmedRight(importButton.getWidth() + 12), "Media",
                             count == 0 ? juce::String() : juce::String(count) + (count == 1 ? " file" : " files"));
    if (count == 0)
    {
        // Where files go.
        const auto area = viewport.getBounds().reduced(10, 6).toFloat();
        juce::Path outline;
        outline.addRoundedRectangle(area, 8.0f);
        const float dashes[] { 5.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(LyricTheme::border);
        g.fillPath(dashed);
        auto text = area.toNearestInt().reduced(12);
        TimingUI::drawKindMark(g, LayerKind::video, text.removeFromTop(text.getHeight() / 2).toFloat().withTrimmedTop(6.0f)
                                                        .withSizeKeepingCentre(26.0f, 26.0f), LyricTheme::subtle);
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::body());
        g.drawFittedText("Drop video files here\nor click Import", text, juce::Justification::centredTop, 2);
    }
}

void MediaPool::paintOverChildren(juce::Graphics& g)
{
    if (!fileDragOver) return;
    g.setColour(LyricTheme::accent.withAlpha(0.10f));
    g.fillRect(getLocalBounds());
    g.setColour(LyricTheme::accent);
    g.drawRect(getLocalBounds(), 2);
}

void MediaPool::resized()
{
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(headerHeight);
    importButton.setBounds(header.removeFromRight(96).reduced(8, 7));
    viewport.setBounds(bounds);
    tiles->layOut(viewport.getMaximumVisibleWidth());
}

bool MediaPool::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (VideoReader::isVideoFile(juce::File(path))) return true;
    return false;
}

void MediaPool::fileDragEnter(const juce::StringArray&, int, int)
{
    fileDragOver = true;
    repaint();
}

void MediaPool::fileDragExit(const juce::StringArray&)
{
    fileDragOver = false;
    repaint();
}

void MediaPool::filesDropped(const juce::StringArray& files, int, int)
{
    fileDragOver = false;
    repaint();
    juce::Array<juce::File> videos;
    for (const auto& path : files)
        if (VideoReader::isVideoFile(juce::File(path))) videos.add(juce::File(path));
    if (context.importVideos) context.importVideos(videos, {}, -1, -1.0);
}
