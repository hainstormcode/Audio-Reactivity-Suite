#include "MediaScript.h"
#include "HoverHelp.h"
#include "MediaService.h"
#include "PluginProcessor.h"
#include "SplitScope.h"

using namespace TimingIds;

namespace
{
constexpr int slotHeight = 54, slotGap = 4, listPad = 8;

double clipStart(const juce::ValueTree& clip)
{
    const double start = clip[TimingIds::start];
    return std::isfinite(start) && start >= 0.0 ? start : -1.0;
}

// The seconds of media a video clip plays: from its in to its out (or the media's end).
juce::Range<double> clipRange(const juce::ValueTree& clip, double mediaDuration)
{
    const double in = juce::jmax(0.0, (double)clip.getProperty(TimingIds::in, 0.0));
    const double out = clip.getProperty(TimingIds::out, -1.0);
    const double last = out >= 0.0 ? juce::jmin(out, mediaDuration > 0.0 ? mediaDuration : out) : mediaDuration;
    return { in, juce::jmax(in, last) };
}
}

// --- The order slots ---------------------------------------------------------------------------------------

class MediaScriptEditor::Slots final : public juce::Component,
                                       public juce::DragAndDropTarget,
                                       public juce::FileDragAndDropTarget,
                                       public juce::SettableTooltipClient
{
public:
    explicit Slots(MediaScriptEditor& editor) : owner(editor), context(editor.context)
    {
        setTitle("Media script order slots");
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);
    }

    bool timingArmed = false;

    void refresh()
    {
        clips.clear();
        const auto layer = context.project.findLayer(context.getMediaLayer());
        if (layer.isValid())
            for (const auto& clip : layer)
                if (clip.hasType(Clip)) clips.add(clip[id].toString());
        layOut();
        repaint();
    }

    const juce::StringArray& getClips() const { return clips; }

    void layOut()
    {
        const int wanted = listPad * 2 + (clips.size() + 1) * (slotHeight + slotGap);
        int visible = 0;
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>()) visible = viewport->getMaximumVisibleHeight();
        const int width = getParentWidth() > 0 ? getParentWidth() : getWidth();
        setSize(width, juce::jmax(wanted, visible));
    }

    juce::Rectangle<int> slotArea(int index) const
    {
        return { listPad, listPad + index * (slotHeight + slotGap), juce::jmax(10, getWidth() - listPad * 2), slotHeight };
    }

    void paint(juce::Graphics& g) override
    {
        const int untimed = owner.getFirstUntimed();
        for (int i = 0; i < clips.size(); ++i)
        {
            const auto clip = context.project.findClip(clips[i]);
            if (!clip.isValid()) continue;
            paintSlot(g, clip, i, slotArea(i), i == untimed && timingArmed);
        }
        // The empty slot at the end.
        const auto empty = slotArea(clips.size()).toFloat();
        const bool target = dropIndex == clips.size();
        juce::Path outline;
        outline.addRoundedRectangle(empty.reduced(0.5f), 6.0f);
        const float dashes[] { 5.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType(target ? 1.6f : 1.0f).createDashedStroke(dashed, outline, dashes, 2);
        if (target || hoverEmpty)
        {
            g.setColour((target ? LyricTheme::accent : LyricTheme::elevated).withAlpha(target ? 0.14f : 0.6f));
            g.fillRoundedRectangle(empty, 6.0f);
        }
        g.setColour(target ? LyricTheme::accent : hoverEmpty ? LyricTheme::borderStrong : LyricTheme::border);
        g.fillPath(dashed);
        auto text = empty.toNearestInt().reduced(12, 0);
        LyricIcons::draw(g, "plus", text.removeFromLeft(18).toFloat().withSizeKeepingCentre(14.0f, 14.0f),
                         target ? LyricTheme::accent : LyricTheme::muted);
        text.removeFromLeft(6);
        g.setColour(target ? LyricTheme::text : LyricTheme::muted);
        g.setFont(LyricTheme::Type::label());
        g.drawFittedText(clips.isEmpty() ? "Drop video files here (Finder, File Explorer), or click to choose them"
                                         : "Drop the next clip here, or click to choose files",
                         text, juce::Justification::centredLeft, 2, 0.9f);
        // Where a drag would put the clip: a line between the slots.
        if (dropIndex >= 0 && dropIndex < clips.size())
        {
            const int y = slotArea(dropIndex).getY() - slotGap / 2 - 1;
            g.setColour(LyricTheme::accent);
            g.fillRoundedRectangle((float)listPad, (float)y, (float)(getWidth() - listPad * 2), 3.0f, 1.5f);
            g.fillEllipse((float)listPad - 3.0f, (float)y - 2.0f, 7.0f, 7.0f);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const bool overEmpty = slotArea(clips.size()).contains(e.getPosition());
        if (overEmpty != hoverEmpty)
        {
            hoverEmpty = overEmpty;
            repaint();
        }
        const int index = slotAt(e.getPosition());
        setTooltip(overEmpty ? "Click to choose video files: they go in at the end of the script, in order"
                   : index >= 0 ? "Click to select (Shift: a range, Command: add). Drag to reorder. Right-click for more. "
                                  "Delete removes it from the script."
                                : juce::String());
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverEmpty)
        {
            hoverEmpty = false;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStarted = false;
        const int index = slotAt(e.getPosition());
        if (index < 0) return;
        const auto clipId = clips[index];
        if (e.mods.isPopupMenu())
        {
            if (!context.isSelected(clipId)) context.selectClips({ clipId });
            showMenu(clipId);
            return;
        }
        // A click on a selected clip keeps the selection (a drag moves the clip).
        if (!(context.isSelected(clipId) && !e.mods.isAnyModifierKeyDown()))
            context.clickClip(clipId, e.mods, clips);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragStarted || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6) return;
        const int index = slotAt(e.getMouseDownPosition());
        if (index < 0) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragStarted = true;
            container->startDragging(TimingUI::clipDrag(clips[index]), this, juce::ScaledImage(rowImage(index)), false);
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown()) return;
        if (slotArea(clips.size()).contains(e.getPosition()))
        {
            if (context.chooseVideos) context.chooseVideos(context.getMediaLayer(), clips.size());
            return;
        }
        const int index = slotAt(e.getPosition());
        if (index >= 0 && context.isSelected(clips[index]) && !e.mods.isAnyModifierKeyDown())
            context.selectClips({ clips[index] });
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int index = slotAt(e.getPosition());
        if (index < 0) return;
        const auto clip = context.project.findClip(clips[index]);
        if (const double start = clipStart(clip); start >= 0.0) context.seek(start);
        if (context.showClipTab) context.showClipTab(0);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            removeSelected();
            return true;
        }
        if (key == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0))
        {
            context.selectClips(clips);
            return true;
        }
        const bool up = key.isKeyCode(juce::KeyPress::upKey), down = key.isKeyCode(juce::KeyPress::downKey);
        if ((up || down) && !timingArmed && !clips.isEmpty())
        {
            const int current = clips.indexOf(context.getPrimaryClip());
            const int next = juce::jlimit(0, clips.size() - 1, current < 0 ? 0 : current + (down ? 1 : -1));
            context.selectClips({ clips[next] });
            owner.revealClip(clips[next]);
            return true;
        }
        return false;
    }

    // --- Dragging in: slots, files -------------------------------------------------------

    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return clips.contains(TimingUI::dragged(details.description, "clip"));
    }
    void itemDragEnter(const SourceDetails& details) override { itemDragMove(details); }
    void itemDragMove(const SourceDetails& details) override { setDropIndex(indexForDrop(details.localPosition)); autoScroll(details.localPosition); }
    void itemDragExit(const SourceDetails&) override { setDropIndex(-1); }
    void itemDropped(const SourceDetails& details) override
    {
        const int index = indexForDrop(details.localPosition);
        setDropIndex(-1);
        const auto clipId = TimingUI::dragged(details.description, "clip");
        const int from = clips.indexOf(clipId);
        if (from < 0) return;
        const int to = index > from ? index - 1 : index;
        if (to == from) return;
        context.project.beginTransaction("Reorder the media script");
        context.project.moveClip(clipId, to);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& path : files)
            if (VideoReader::isVideoFile(juce::File(path))) return true;
        return false;
    }
    void fileDragEnter(const juce::StringArray&, int x, int y) override { setDropIndex(indexForDrop({ x, y })); }
    void fileDragMove(const juce::StringArray&, int x, int y) override { setDropIndex(indexForDrop({ x, y })); autoScroll({ x, y }); }
    void fileDragExit(const juce::StringArray&) override { setDropIndex(-1); }
    void filesDropped(const juce::StringArray& files, int x, int y) override
    {
        const int index = indexForDrop({ x, y });
        setDropIndex(-1);
        juce::Array<juce::File> videos;
        for (const auto& path : files)
            if (VideoReader::isVideoFile(juce::File(path))) videos.add(juce::File(path));
        if (context.importVideos) context.importVideos(videos, context.getMediaLayer(), index, -1.0);
    }

private:
    MediaScriptEditor& owner;
    TimingContext& context;
    juce::StringArray clips;
    int dropIndex = -1;
    bool hoverEmpty = false, dragStarted = false;

    int slotAt(juce::Point<int> point) const
    {
        for (int i = 0; i < clips.size(); ++i)
            if (slotArea(i).contains(point)) return i;
        return -1;
    }

    // Where something dropped at `point` goes: before the slot it is over
    // (in its top half; after it, in its bottom half), or at the end.
    int indexForDrop(juce::Point<int> point) const
    {
        for (int i = 0; i < clips.size(); ++i)
        {
            const auto area = slotArea(i).expanded(0, slotGap / 2);
            if (point.y < area.getBottom()) return point.y < area.getCentreY() ? i : i + 1;
        }
        return clips.size();
    }

    void setDropIndex(int index)
    {
        if (index == dropIndex) return;
        dropIndex = index;
        repaint();
    }

    void autoScroll(juce::Point<int> point)
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
        {
            const auto inViewport = viewport->getLocalPoint(this, point);
            viewport->autoScroll(inViewport.x, inViewport.y, 24, 8);
        }
    }

    void paintSlot(juce::Graphics& g, const juce::ValueTree& clip, int index, juce::Rectangle<int> area, bool next)
    {
        const bool isSelected = context.isSelected(clip[id].toString());
        auto bounds = area.toFloat();
        g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.13f) : LyricTheme::raised);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(isSelected ? LyricTheme::accent.withAlpha(0.7f) : next ? LyricTheme::record.withAlpha(0.8f) : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, isSelected || next ? 1.3f : 1.0f);
        if (isSelected)
        {
            g.setColour(LyricTheme::accent);
            g.fillRoundedRectangle(bounds.getX() + 1.0f, bounds.getY() + 10.0f, 2.5f, bounds.getHeight() - 20.0f, 1.25f);
        }

        auto content = area.reduced(8, 6);
        // The slot's number.
        g.setColour(isSelected ? LyricTheme::text : LyricTheme::subtle);
        g.setFont(LyricTheme::ui(11.0f, true));
        g.drawText(juce::String(index + 1), content.removeFromLeft(20), juce::Justification::centredLeft, false);

        // A still at its in point.
        const auto item = context.mediaOf(clip);
        const auto file = TimingProject::mediaFile(item);
        const double mediaDuration = TimingProject::mediaInfo(item).duration;
        const auto range = clipRange(clip, mediaDuration);
        const auto pictureArea = content.removeFromLeft(content.getHeight() * 16 / 9).toFloat();
        const auto still = item.isValid() ? context.media.thumbnail(file, range.getStart() + juce::jmin(0.05, range.getLength() * 0.5), 80)
                                          : juce::Image();
        TimingUI::drawPicture(g, still, pictureArea, 3.0f);
        if (!item.isValid() || !file.existsAsFile())
        {
            g.setColour(LyricTheme::record);
            g.setFont(LyricTheme::Type::caption().withHeight(9.5f));
            g.drawFittedText("missing", pictureArea.toNearestInt(), juce::Justification::centred, 1);
        }
        content.removeFromLeft(9);

        // When it starts, on the right.
        const double start = clipStart(clip);
        auto right = content.removeFromRight(62);
        g.setFont(LyricTheme::ui(11.5f, start >= 0.0));
        g.setColour(start >= 0.0 ? LyricTheme::success : next ? LyricTheme::record : LyricTheme::subtle);
        g.drawText(start >= 0.0 ? TimingUI::clock(start) : next ? juce::String("next") : juce::String("untimed"),
                   right.removeFromTop(right.getHeight() / 2), juce::Justification::centredRight, false);
        if (start >= 0.0 && (bool)clip[endSet])
        {
            g.setColour(LyricTheme::subtle);
            g.setFont(LyricTheme::Type::caption().withHeight(10.0f));
            g.drawText("to " + TimingUI::clock((double)clip[TimingIds::end]), right, juce::Justification::centredRight, false);
        }

        // Its name and what of the media it plays.
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::ui(12.0f, true));
        g.drawText(context.clipName(clip), content.removeFromTop(content.getHeight() / 2), juce::Justification::centredLeft, true);
        const double speed = juce::jmax(0.01, (double)clip.getProperty(TimingIds::speed, 1.0));
        juce::String detail;
        const bool whole = range.getStart() <= 1.0e-3 && (double)clip.getProperty(TimingIds::out, -1.0) < 0.0;
        if (whole) detail << "Whole file";
        else detail << TimingUI::clock(range.getStart()) << " - " << TimingUI::clock(range.getEnd());
        detail << "  /  " << TimingUI::length(range.getLength() / speed);
        if (std::abs(speed - 1.0) > 1.0e-3) detail << "  /  " << juce::String(speed, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") << "x";
        if ((bool)clip[TimingIds::loop]) detail << "  /  loops";
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        g.drawText(detail, content, juce::Justification::centredLeft, true);
    }

    juce::Image rowImage(int index) const
    {
        const auto area = slotArea(index);
        juce::Image image(juce::Image::ARGB, area.getWidth(), area.getHeight(), true);
        {
            juce::Graphics g(image);
            g.setColour(LyricTheme::elevated);
            g.fillRoundedRectangle(image.getBounds().toFloat(), 6.0f);
            g.setColour(LyricTheme::accent);
            g.drawRoundedRectangle(image.getBounds().toFloat().reduced(0.75f), 6.0f, 1.5f);
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::ui(12.0f, true));
            g.drawText(juce::String(index + 1) + "   " + context.clipName(context.project.findClip(clips[index])),
                       image.getBounds().reduced(12, 0), juce::Justification::centredLeft, true);
        }
        image.multiplyAllAlphas(0.9f);
        return image;
    }

    std::unique_ptr<juce::FileChooser> chooser;

    // A missing file found again (moved, renamed): every clip of it keeps it.
    void findFile(const juce::String& mediaId)
    {
        const auto item = context.project.findMedia(mediaId);
        if (!item.isValid()) return;
        const auto was = TimingProject::mediaFile(item);
        auto start = was.getParentDirectory();
        while (!start.isDirectory() && start != start.getParentDirectory()) start = start.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser>("Find " + was.getFileName(), start, VideoReader::fileWildcard());
        juce::Component::SafePointer<Slots> safe(this);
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

    juce::StringArray selectedHere() const
    {
        juce::StringArray here;
        for (const auto& clipId : context.getSelectedClips())
            if (clips.contains(clipId)) here.add(clipId);
        return here;
    }

    void removeSelected()
    {
        const auto here = selectedHere();
        if (here.isEmpty()) return;
        context.project.beginTransaction(here.size() == 1 ? "Remove a clip" : "Remove clips");
        for (const auto& clipId : here) context.project.removeClip(clipId);
        context.pruneSelection();
        context.notice(here.size() == 1 ? juce::String("Removed the clip from the script (Undo brings it back)")
                                        : "Removed " + juce::String(here.size()) + " clips from the script (Undo brings them back)");
    }

    void showMenu(const juce::String& clipId)
    {
        const auto clip = context.project.findClip(clipId);
        const auto here = selectedHere();
        const bool timed = clipStart(clip) >= 0.0;
        juce::PopupMenu menu;
        menu.addSectionHeader(context.clipName(clip));
        menu.addItem(1, "Go to its start", timed);
        menu.addItem(2, here.size() > 1 ? "Clear their timing" : "Clear its timing", timed || here.size() > 1);
        menu.addSeparator();
        menu.addItem(3, "Subdivide...");
        menu.addItem(4, "Cut out its subject (Masking)...", here.size() <= 1);
        menu.addItem(5, "Edit its effects");
        menu.addSeparator();
        const auto file = TimingProject::mediaFile(context.mediaOf(clip));
        menu.addItem(6, juce::String(
                       #if JUCE_WINDOWS
                        "Show the file in File Explorer"
                       #else
                        "Show the file in Finder"
                       #endif
                        ), file.existsAsFile());
        const auto item = context.mediaOf(clip);
        if (item.isValid() && !file.existsAsFile()) menu.addItem(8, "Find the missing file...");
        menu.addSeparator();
        menu.addItem(7, here.size() > 1 ? "Remove " + juce::String(here.size()) + " clips from the script" : juce::String("Remove from the script"));
        juce::Component::SafePointer<Slots> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe, clipId, file](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            auto& c = safe->context;
            switch (choice)
            {
                case 1: c.seek(clipStart(c.project.findClip(clipId))); break;
                case 2:
                {
                    c.project.beginTransaction("Clear timing");
                    for (const auto& selected : safe->selectedHere()) c.project.setClipTiming(selected, -1.0);
                    break;
                }
                case 3: safe->owner.openSubdivide(); break;
                case 4: if (c.maskClip) c.maskClip(clipId); break;
                case 5: if (c.showClipTab) c.showClipTab(0); break;
                case 6: file.revealToUser(); break;
                case 7: safe->removeSelected(); break;
                case 8: safe->findFile(c.mediaOf(c.project.findClip(clipId))[id].toString()); break;
                default: break;
            }
        });
    }
};

// --- Subdivide Clips ----------------------------------------------------------------------------------------

class MediaScriptEditor::SubdividePanel final : public juce::Component
{
public:
    SubdividePanel(MediaScriptEditor& editor, int clipCount) : owner(editor)
    {
        setTitle("Subdivide clips");
        description = juce::String("Cuts ") + (clipCount == 1 ? "the selected clip" : "the " + juce::String(clipCount) + " selected clips")
                    + " (and no others) into shorter clips, each a slot of its own (timed clips stay where they play).";
        for (auto* button : { &lengthChoice, &autoChoice })
        {
            button->setRadioGroupId(1);
            button->setColour(juce::ToggleButton::textColourId, LyricTheme::text);
            button->setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
            addAndMakeVisible(button);
            button->onClick = [this] { update(); };
        }
        lengthChoice.setToggleState(owner.lastAuto == false, juce::dontSendNotification);
        autoChoice.setToggleState(owner.lastAuto, juce::dontSendNotification);
        lengthChoice.setTooltip("Each new clip plays this long");
        autoChoice.setTooltip("Finds where the video cuts from one shot to another, from how alike each frame is to the next");

        for (auto* slider : { &lengthSlider, &similaritySlider })
        {
            slider->setSliderStyle(juce::Slider::LinearHorizontal);
            slider->setScrollWheelEnabled(false);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 22);
            slider->setColour(juce::Slider::trackColourId, LyricTheme::accent);
            slider->setColour(juce::Slider::thumbColourId, LyricTheme::text);
            slider->setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
            slider->setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::canvas);
            slider->setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
            addAndMakeVisible(slider);
        }
        lengthSlider.setRange(0.2, 30.0, 0.1);
        lengthSlider.setSkewFactorFromMidPoint(3.0);
        lengthSlider.setValue(owner.lastLength, juce::dontSendNotification);
        lengthSlider.textFromValueFunction = [](double value) { return juce::String(value, 1) + " s"; };
        lengthSlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        lengthSlider.setTitle("Length of each new clip");
        similaritySlider.setRange(0.3, 0.95, 0.01);
        similaritySlider.setValue(owner.lastSimilarity, juce::dontSendNotification);
        similaritySlider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        similaritySlider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        similaritySlider.setTitle("Similarity below which frames are a cut");
        similaritySlider.setTooltip("Frames less alike than this to the frame before them (and suddenly so) start a new shot. "
                                    "Lower finds only the clearest cuts; higher finds more.");
        lengthSlider.updateText();
        similaritySlider.updateText();

        LyricTheme::setStyle(goButton, LyricTheme::ButtonStyle::primary, "split");
        goButton.onClick = [this]
        {
            owner.lastAuto = autoChoice.getToggleState();
            owner.lastLength = lengthSlider.getValue();
            owner.lastSimilarity = (float)similaritySlider.getValue();
            auto& editor = owner;
            const bool automatic = autoChoice.getToggleState();
            const double length = lengthSlider.getValue();
            const float similarity = (float)similaritySlider.getValue();
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            if (automatic) editor.findCuts(similarity);
            else editor.subdivideByLength(length);
        };
        addAndMakeVisible(goButton);
        setSize(340, 252);
        update();
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::panelTitle());
        g.drawText("Subdivide clips", 16, 12, getWidth() - 32, 20, juce::Justification::centredLeft);
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        g.drawFittedText(description, 16, 34, getWidth() - 32, 32, juce::Justification::topLeft, 2);
        g.setColour(LyricTheme::subtle);
        g.drawFittedText("Cut where frames are less alike than", 42, similaritySlider.getY() - 18, getWidth() - 58, 16,
                         juce::Justification::centredLeft, 1);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(16, 0);
        area.removeFromTop(72);
        lengthChoice.setBounds(area.removeFromTop(24).removeFromLeft(110));
        lengthSlider.setBounds(lengthChoice.getRight() + 4, lengthChoice.getY(), area.getRight() - lengthChoice.getRight() - 4, 24);
        area.removeFromTop(12);
        autoChoice.setBounds(area.removeFromTop(24));
        area.removeFromTop(20);
        similaritySlider.setBounds(area.removeFromTop(26).withTrimmedLeft(26));
        area.removeFromTop(14);
        goButton.setBounds(area.removeFromTop(32).removeFromRight(140));
    }

private:
    MediaScriptEditor& owner;
    juce::String description;
    juce::ToggleButton lengthChoice { "Pieces of" }, autoChoice { "Auto: at the video's hard cuts" };
    juce::Slider lengthSlider, similaritySlider;
    juce::TextButton goButton { "Subdivide" };

    void update()
    {
        const bool automatic = autoChoice.getToggleState();
        lengthSlider.setEnabled(!automatic);
        similaritySlider.setEnabled(automatic);
        goButton.setButtonText(automatic ? "Find the cuts" : "Subdivide");
    }
};

// The cut finder, on a thread of its own (a long video takes a while).
struct MediaScriptEditor::CutJob final : public juce::Thread
{
    struct Target
    {
        juce::String clipId;
        juce::File file;
        double from = 0.0, to = -1.0;
        std::vector<double> cuts;
        juce::String error;
    };

    CutJob() : juce::Thread("Subdivide: finding cuts") {}
    ~CutJob() override { stopThread(4000); }

    std::vector<Target> targets;
    CutDetection::Options options;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finished { false }, cancelled { false };

    void run() override
    {
        const float count = (float)std::max<size_t>(1, targets.size());
        for (size_t i = 0; i < targets.size() && !threadShouldExit(); ++i)
        {
            auto& target = targets[i];
            auto settings = options;
            settings.from = target.from;
            settings.to = target.to;
            const auto result = CutDetection::findCuts(target.file, settings, [this, i, count](float done)
            {
                progress.store(((float)i + done) / count);
                return !threadShouldExit();
            });
            if (result.cancelled || threadShouldExit())
            {
                cancelled.store(true);
                break;
            }
            target.cuts = result.cuts;
            target.error = result.error;
        }
        progress.store(1.0f);
        finished.store(true);
    }
};

// --- The editor ----------------------------------------------------------------------------------------------

MediaScriptEditor::MediaScriptEditor(TimingContext& c) : context(c)
{
    setTitle("Media script");
    slots = std::make_unique<Slots>(*this);
    viewport.setViewedComponent(slots.get(), false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(6);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible(viewport);

    LyricTheme::setStyle(subdivideButton, LyricTheme::ButtonStyle::secondary, "split");
    subdivideButton.setTooltip("Cut clips into shorter ones: pieces of a set length, or Auto, at the video's own hard cuts. "
                               "Works on the selected clips only: Command-click (Ctrl-click) picks more, Shift-click a range.");
    subdivideButton.onClick = [this] { openSubdivide(); };
    addAndMakeVisible(subdivideButton);
    LyricTheme::setStyle(cancelCutsButton, LyricTheme::ButtonStyle::quiet);
    cancelCutsButton.onClick = [this] { cancelFindingCuts(); };
    addChildComponent(cancelCutsButton);

    context.project.addChangeListener(this);
    context.media.addChangeListener(this);
    context.addChangeListener(this);
    slots->refresh();
}

MediaScriptEditor::~MediaScriptEditor()
{
    cutJob.reset();
    context.removeChangeListener(this);
    context.media.removeChangeListener(this);
    context.project.removeChangeListener(this);
}

void MediaScriptEditor::setToolRow(juce::Component* lead, juce::Component* hint)
{
    toolLead = lead;
    toolHint = hint;
    if (lead != nullptr) addAndMakeVisible(lead);
    if (hint != nullptr) addAndMakeVisible(hint);
    resized();
}

juce::StringArray MediaScriptEditor::getClips() const { return slots->getClips(); }

int MediaScriptEditor::getFirstUntimed() const
{
    const auto& clips = slots->getClips();
    for (int i = 0; i < clips.size(); ++i)
        if (clipStart(context.project.findClip(clips[i])) < 0.0) return i;
    return -1;
}

void MediaScriptEditor::setTimingArmed(bool armed)
{
    if (slots->timingArmed == armed) return;
    slots->timingArmed = armed;
    slots->repaint();
}

void MediaScriptEditor::revealClip(const juce::String& clipId)
{
    const int index = slots->getClips().indexOf(clipId);
    if (index < 0) return;
    const auto area = slots->slotArea(index);
    const int top = viewport.getViewPositionY(), height = viewport.getMaximumVisibleHeight();
    if (area.getY() < top) viewport.setViewPosition(0, juce::jmax(0, area.getY() - listPad));
    else if (area.getBottom() > top + height) viewport.setViewPosition(0, area.getBottom() + listPad - height);
}

void MediaScriptEditor::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &context.project || source == &context) slots->refresh();
    else slots->repaint();
}

void MediaScriptEditor::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);
    if (cutJob != nullptr)
    {
        // Finding cuts: how far it has got, under the tools.
        auto bar = juce::Rectangle<int>(10, toolRowHeight + 4, getWidth() - 20 - cancelCutsButton.getWidth() - 8, 4).toFloat();
        g.setColour(LyricTheme::border);
        g.fillRoundedRectangle(bar, 2.0f);
        g.setColour(LyricTheme::accent);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, shownProgress)), 2.0f);
    }
}

void MediaScriptEditor::resized()
{
    auto bounds = getLocalBounds();
    auto tools = bounds.removeFromTop(toolRowHeight).reduced(10, 4);
    if (toolLead != nullptr) toolLead->setBounds(tools.removeFromLeft(juce::jmin(132, tools.getWidth() / 2)));
    tools.removeFromLeft(8);
    subdivideButton.setBounds(tools.removeFromLeft(juce::jmin(150, tools.getWidth())));
    auto hint = bounds.removeFromTop(hintHeight).withTrimmedLeft(12).withTrimmedRight(10);
    if (cutJob != nullptr) cancelCutsButton.setBounds(hint.removeFromRight(70));
    if (toolHint != nullptr) toolHint->setBounds(hint);
    viewport.setBounds(bounds);
    slots->layOut();
}

// --- Subdividing -------------------------------------------------------------------------------------------

juce::StringArray MediaScriptEditor::layerClips(const juce::String& clipId) const
{
    // The clips of the selected clip's layer (its track), in their order;
    // never another layer's.
    juce::StringArray every;
    const auto clip = context.project.findClip(clipId);
    if (!clip.isValid()) return every;
    for (const auto& other : clip.getParent())
        if (!TimingProject::isCutout(other) || TimingProject::isCutout(clip)) every.add(other[TimingIds::id].toString());
    return every;
}

juce::StringArray MediaScriptEditor::subdivideTargets() const
{
    // Exactly the selected video clips (in the script's order first); never
    // the clips that are not selected.
    const auto& clips = slots->getClips();
    juce::StringArray targets;
    for (const auto& clipId : clips)
        if (context.isSelected(clipId)) targets.add(clipId);
    for (const auto& clipId : context.getSelectedClips())
    {
        const auto clip = context.project.findClip(clipId);
        if (clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::video) targets.addIfNotAlreadyThere(clipId);
    }
    return targets;
}

void MediaScriptEditor::openSubdivide()
{
    if (cutJob != nullptr)
    {
        context.notice("Still finding cuts: wait for it, or Cancel");
        return;
    }
    const auto targets = subdivideTargets();
    if (targets.isEmpty())
    {
        context.notice(slots->getClips().isEmpty() ? "Put clips in the media script first, then subdivide them"
                                                   : "Select the clips to subdivide first (Shift-click for a range, Command-A for all)");
        return;
    }
    // One clip selected of several on its layer: just it, or all of that layer's?
    if (const auto every = layerClips(targets[0]); !scopeChosen && targets.size() == 1 && every.size() > 1)
    {
        juce::Component::SafePointer<MediaScriptEditor> safe(this);
        const auto layerName = context.project.findClip(targets[0]).getParent()[TimingIds::name].toString();
        SplitScope::ask(this, "Subdivide clips", "the selected clip",
                        "all " + juce::String(every.size()) + " clips on " + (layerName.isNotEmpty() ? layerName : juce::String("its layer")),
                        [safe, every](bool all)
                        {
                            if (safe == nullptr) return;
                            if (all) safe->context.selectClips(every);
                            const juce::ScopedValueSetter<bool> chosen(safe->scopeChosen, true);
                            safe->openSubdivide();
                        });
        return;
    }
    auto panel = std::make_unique<SubdividePanel>(*this, targets.size());
    auto* top = getTopLevelComponent();
    const auto anchor = top->getLocalArea(this, subdivideButton.getBounds());
    juce::CallOutBox::launchAsynchronously(std::move(panel), anchor, top);
}

void MediaScriptEditor::subdivideByLength(double seconds)
{
    seconds = juce::jmax(0.1, seconds);
    const auto targets = subdivideTargets();
    if (targets.isEmpty())
    {
        context.notice("Select the clips to subdivide first");
        return;
    }
    context.project.beginTransaction("Subdivide clips");
    int made = 0;
    juce::StringArray pieces;
    for (const auto& clipId : targets)
    {
        const auto clip = context.project.findClip(clipId);
        const auto item = context.mediaOf(clip);
        if (!clip.isValid() || !item.isValid()) continue;
        const auto range = clipRange(clip, TimingProject::mediaInfo(item).duration);
        const double speed = juce::jmax(0.01, (double)clip.getProperty(TimingIds::speed, 1.0));
        const double step = seconds * speed; // Seconds of media a piece plays.
        std::vector<double> cuts;
        for (double at = range.getStart() + step; at < range.getEnd() - 0.05; at += step) cuts.push_back(at);
        const auto result = context.project.subdivideClip(clipId, cuts);
        made += (int)result.size() - 1;
        for (const auto& piece : result) pieces.add(piece);
    }
    if (made == 0)
    {
        context.notice("Nothing to cut: the clips are already " + TimingUI::length(seconds) + " or shorter");
        return;
    }
    context.selectClips(pieces);
    context.notice("Subdivided into pieces of " + TimingUI::length(seconds) + ": " + juce::String(made) + (made == 1 ? " new clip" : " new clips"));
}

void MediaScriptEditor::findCuts(float similarity)
{
    if (cutJob != nullptr) return;
    auto job = std::make_unique<CutJob>();
    job->options.similarity = similarity;
    for (const auto& clipId : subdivideTargets())
    {
        const auto clip = context.project.findClip(clipId);
        const auto item = context.mediaOf(clip);
        const auto file = TimingProject::mediaFile(item);
        if (!clip.isValid() || !file.existsAsFile()) continue;
        const auto range = clipRange(clip, TimingProject::mediaInfo(item).duration);
        CutJob::Target target;
        target.clipId = clipId;
        target.file = file;
        target.from = range.getStart();
        target.to = (double)clip.getProperty(TimingIds::out, -1.0) >= 0.0 ? range.getEnd() : -1.0;
        job->targets.push_back(target);
    }
    if (job->targets.empty())
    {
        if (subdivideTargets().isEmpty())
        {
            context.notice("Select the clips to subdivide first");
            return;
        }
        context.notice("Their files are missing: right-click a slot to find its file");
        return;
    }
    cutJob = std::move(job);
    cutJob->startThread(juce::Thread::Priority::normal);
    shownProgress = 0.0f;
    cancelCutsButton.setVisible(true);
    context.notice("Finding the hard cuts...");
    startTimerHz(15);
    resized();
    repaint();
}

void MediaScriptEditor::cancelFindingCuts()
{
    if (cutJob == nullptr) return;
    cutJob->signalThreadShouldExit();
    cutJob.reset();
    stopTimer();
    cancelCutsButton.setVisible(false);
    context.notice("Stopped finding cuts: nothing was changed");
    resized();
    repaint();
}

void MediaScriptEditor::timerCallback()
{
    if (cutJob == nullptr)
    {
        stopTimer();
        return;
    }
    const float progress = cutJob->progress.load();
    if (std::abs(progress - shownProgress) > 0.004f)
    {
        shownProgress = progress;
        repaint(0, toolRowHeight, getWidth(), 10);
    }
    if (cutJob->finished.load()) applyCuts();
}

void MediaScriptEditor::applyCuts()
{
    stopTimer();
    auto job = std::move(cutJob);
    job->stopThread(2000);
    cancelCutsButton.setVisible(false);
    resized();
    repaint();
    if (job->cancelled.load()) return;
    context.project.beginTransaction("Subdivide clips at their cuts");
    int made = 0, skipped = 0;
    juce::StringArray pieces, errors;
    for (const auto& target : job->targets)
    {
        if (target.error.isNotEmpty()) errors.addIfNotAlreadyThere(target.file.getFileName() + ": " + target.error);
        const auto clip = context.project.findClip(target.clipId);
        // A clip changed while its cuts were found is left as it is now.
        if (!clip.isValid() || std::abs(clipRange(clip, TimingProject::mediaInfo(context.mediaOf(clip)).duration).getStart() - target.from) > 1.0e-6)
        {
            ++skipped;
            continue;
        }
        const auto result = context.project.subdivideClip(target.clipId, target.cuts);
        made += (int)result.size() - 1;
        for (const auto& piece : result) pieces.add(piece);
    }
    if (!pieces.isEmpty()) context.selectClips(pieces);
    juce::String said;
    if (made == 0) said = "No hard cuts found";
    else said = "Found " + juce::String(made) + (made == 1 ? " hard cut: " : " hard cuts: ") + juce::String(made) + (made == 1 ? " new clip" : " new clips");
    if (skipped > 0) said << " (" << skipped << (skipped == 1 ? " clip changed meanwhile was left)" : " clips changed meanwhile were left)");
    if (!errors.isEmpty()) said << ". " << errors[0];
    context.notice(said);
}
