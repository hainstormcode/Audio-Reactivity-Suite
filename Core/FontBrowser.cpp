#include "FontBrowser.h"
#include "Edition.h"
#include "FontLibrary.h"
#include "LyricLookAndFeel.h"
#include "LyricText.h"
#include <algorithm>

namespace
{
void setUp(juce::Component& parent, juce::TextButton& button, bool primary)
{
    parent.addAndMakeVisible(button);
    LyricTheme::setStyle(button, primary ? LyricTheme::ButtonStyle::primary : LyricTheme::ButtonStyle::secondary);
}

// A pixel's light (premultiplied: a transparent pixel is dark).
float lightOf(juce::PixelARGB p)
{
    return (0.2126f * (float)p.getRed() + 0.7152f * (float)p.getGreen() + 0.0722f * (float)p.getBlue()) / 255.0f;
}
}

FontBrowser::FontBrowser(Setup s) : setup(std::move(s))
{
    setTitle("Fonts");
    setWantsKeyboardFocus(true);
    buildList();

    addAndMakeVisible(list);
    list.setTitle("Fonts");
    list.setModel(this);
    list.setRowHeight(36);
    list.setOutlineThickness(0);
    list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.getViewport()->setScrollBarThickness(5);

    setUp(*this, closeButton, false);
    closeButton.setTooltip("Close the fonts (Escape)");
    closeButton.onClick = [this] { close(); };
    setUp(*this, useButton, true);
    useButton.setTooltip("Use the selected font (Return, or double-click it)");
    useButton.onClick = [this] { chooseSelected(); };
    setUp(*this, fileButton, false);
    fileButton.setTooltip("Load a .ttf or .otf file as the project's custom font, and use it");
    fileButton.onClick = [this] { chooseFile(); };
    if (setup.spamList)
    {
        setTitle("Font spam fonts");
        list.setTitle("Font spam fonts");
        fileButton.setVisible(false); // (The custom font is chosen in Type & layout.)
        // Done: the boxes tick fonts as they are clicked, so there is nothing more to do.
        useButton.setButtonText("Done");
        useButton.setTooltip("Close the list (each font's box puts it in the cycle or leaves it out as you click it; Space ticks the selected font)");
        useButton.onClick = [this] { close(); };
    }
    for (auto* label : { &nameLabel, &sourceLabel, &detailLabel })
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

    // Start on the font in use.
    selectChoice(FontLibrary::clampChoice(setup.current));
    if (selectedChoice() < 0) selectChoice(0);
}

FontBrowser::~FontBrowser() { list.setModel(nullptr); }

void FontBrowser::parentSizeChanged()
{
    if (auto* parent = getParentComponent()) setBounds(parent->getLocalBounds());
}

void FontBrowser::focusInitialControl() { list.grabKeyboardFocus(); }

bool FontBrowser::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    if (key == juce::KeyPress::spaceKey)
    {
        // Space ticks or unticks the selected font (Font spam's list).
        if (!setup.spamList) return juce::Component::keyPressed(key);
        if (const int choice = selectedChoice(); choice >= 0) setInSpam(choice, !inSpam(choice));
        return true;
    }
    return juce::Component::keyPressed(key);
}

void FontBrowser::buildList()
{
    items.clear();
    items.add({ "System  /  " + juce::String(FontLibrary::systemCount), -1 });
    for (int choice = 0; choice < FontLibrary::systemCount; ++choice) items.add({ FontLibrary::menuName(choice), choice });
    items.add({ "Bundled  /  " + juce::String(FontLibrary::bundledCount), -1 });
    for (int choice = FontLibrary::firstBundled; choice <= FontLibrary::lastChoice; ++choice)
        items.add({ FontLibrary::menuName(choice), choice });
    if (setup.customFontName.isNotEmpty() || setup.current == FontLibrary::customChoice)
    {
        items.add({ "Your font file", -1 });
        items.add({ setup.customFontName.isNotEmpty() ? setup.customFontName : FontLibrary::menuName(FontLibrary::customChoice),
                    FontLibrary::customChoice });
    }
}

int FontBrowser::rowOf(int choice) const
{
    for (int row = 0; row < items.size(); ++row)
        if (items.getReference(row).choice == choice) return row;
    return -1;
}

bool FontBrowser::inSpam(int choice) const { return FontLibrary::spamIncludes(setup.spamLeftOut, choice); }

void FontBrowser::sendSpam(std::uint64_t leftOut)
{
    if (leftOut == setup.spamLeftOut) return;
    setup.spamLeftOut = leftOut;
    list.repaint();
    if (setup.onSpamFontsChanged) setup.onSpamFontsChanged(leftOut);
    // (The line under the still says which it is now; the still stays as it is.)
    if (const int choice = selectedChoice(); choice >= 0) showSpamLine(choice);
}

void FontBrowser::setInSpam(int choice, bool included) { sendSpam(FontLibrary::spamWith(setup.spamLeftOut, choice, included)); }

std::vector<int> FontBrowser::sectionChoices(int headingRow) const
{
    std::vector<int> choices;
    for (int row = headingRow + 1; row < items.size() && !isHeading(row); ++row) choices.push_back(items.getReference(row).choice);
    return choices;
}

void FontBrowser::toggleSection(int headingRow)
{
    if (!isHeading(headingRow)) return;
    const auto choices = sectionChoices(headingRow);
    const bool allIn = std::all_of(choices.begin(), choices.end(), [this](int choice) { return inSpam(choice); });
    auto leftOut = setup.spamLeftOut;
    for (const int choice : choices) leftOut = FontLibrary::spamWith(leftOut, choice, !allIn);
    sendSpam(leftOut);
}

int FontBrowser::selectedChoice() const
{
    const int row = list.getSelectedRow();
    return row >= 0 && row < items.size() ? items.getReference(row).choice : -1;
}

void FontBrowser::selectChoice(int choice)
{
    for (int row = 0; row < items.size(); ++row)
        if (items.getReference(row).choice == choice)
        {
            list.selectRow(row);
            return;
        }
}

LookParams FontBrowser::withFont(LookParams look, int choice)
{
    look.fontChoice = FontLibrary::clampChoice(choice);
    look.effects.fspAmount = 0.0f;
    return look;
}

bool FontBrowser::legible(const juce::Image& withWords, const juce::Image& withoutWords)
{
    if (!withWords.isValid() || !withoutWords.isValid() || withWords.getBounds() != withoutWords.getBounds()) return false;
    const juce::Image::BitmapData a(withWords, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData b(withoutWords, juce::Image::BitmapData::readOnly);
    int clear = 0, samples = 0;
    for (int y = 0; y < a.height; y += 2)
        for (int x = 0; x < a.width; x += 2)
        {
            ++samples;
            const auto pa = a.getPixelColour(x, y).getPixelARGB(), pb = b.getPixelColour(x, y).getPixelARGB();
            // Readable against what is behind it: a contrast of 2:1 or more
            // (as contrast ratios are counted), and not only in the noise.
            const float la = lightOf(pa), lb = lightOf(pb);
            const float ratio = (juce::jmax(la, lb) + 0.05f) / (juce::jmin(la, lb) + 0.05f);
            if (ratio >= 2.0f && std::abs(la - lb) > 0.05f) ++clear;
        }
    // About a third of a line of mid-sized words, clearly apart from what is behind them.
    return samples > 0 && (float)clear >= 0.004f * (float)samples;
}

void FontBrowser::renderStill(int choice)
{
    still = {};
    stillInFallback = false;
    if (choice < 0 || !setup.renderStill) return;
    ++stillsDrawn;
    // The look the font is for, if the words can be read in it; otherwise Tuff.
    still = setup.renderStill(withFont(setup.look, choice), true);
    if (!blank.isValid()) blank = setup.renderStill(withFont(setup.look, choice), false);
    if (!legible(still, blank))
    {
        still = setup.renderStill(withFont(setup.fallback, choice), true);
        stillInFallback = true;
    }
}

void FontBrowser::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= items.size()) return;
    const auto& item = items.getReference(row);
    const bool heading = item.choice < 0;
    const auto bounds = juce::Rectangle<int>(width, height).reduced(4, 3);
    if (selected && !heading)
    {
        g.setColour(LyricTheme::accent.withAlpha(0.13f));
        g.fillRoundedRectangle(bounds.toFloat(), 6.0f);
        g.setColour(LyricTheme::accent);
        g.fillRoundedRectangle((float)bounds.getX() + 1.0f, (float)bounds.getY() + 9.0f, 2.5f, (float)bounds.getHeight() - 18.0f, 1.25f);
    }
    // Font spam's checkbox: ticked, unticked, or (a heading's) some of its section.
    if (setup.spamList)
    {
        int ticked = 0, total = 0;
        if (heading)
            for (const int choice : sectionChoices(row))
            {
                ++total;
                ticked += inSpam(choice) ? 1 : 0;
            }
        else
        {
            total = 1;
            ticked = inSpam(item.choice) ? 1 : 0;
        }
        if (total > 0)
        {
            const auto box = checkArea(width, height).toFloat().reduced(heading ? 1.5f : 0.5f);
            if (ticked > 0)
            {
                g.setColour(LyricTheme::accent.withAlpha(ticked == total ? 1.0f : 0.55f));
                g.fillRoundedRectangle(box, 3.5f);
                g.setColour(LyricTheme::canvas);
                juce::Path mark;
                if (ticked == total)
                {
                    mark.startNewSubPath(box.getX() + box.getWidth() * 0.24f, box.getCentreY());
                    mark.lineTo(box.getX() + box.getWidth() * 0.43f, box.getBottom() - box.getHeight() * 0.27f);
                    mark.lineTo(box.getRight() - box.getWidth() * 0.22f, box.getY() + box.getHeight() * 0.28f);
                }
                else
                {
                    mark.startNewSubPath(box.getX() + box.getWidth() * 0.27f, box.getCentreY());
                    mark.lineTo(box.getRight() - box.getWidth() * 0.27f, box.getCentreY());
                }
                g.strokePath(mark, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            else
            {
                g.setColour(LyricTheme::subtle);
                g.drawRoundedRectangle(box.reduced(0.5f), 3.5f, 1.2f);
            }
        }
    }
    g.setColour(heading ? LyricTheme::subtle : selected ? LyricTheme::text : LyricTheme::muted);
    if (heading)
    {
        g.setFont(LyricTheme::ui(10.0f, true));
        g.drawText(item.text.toUpperCase(), 16, 5, width - 56, height - 5, juce::Justification::centredLeft, true);
        return;
    }
    // Each font's name in the font itself.
    LookParams sample;
    sample.fontChoice = item.choice;
    sample.customFont = setup.look.customFont;
    g.setFont(LyricText::createFont(sample, 17.0f));
    g.drawFittedText(item.text, 16, 0, width - 56, height, juce::Justification::centredLeft, 1, 0.8f);
}

void FontBrowser::selectedRowsChanged(int)
{
    // A heading is never selected: the arrow keys (Home, End, Page Up and
    // Down) step over it to the next font the way they were going; a click
    // on one keeps the font that was selected.
    if (const int row = list.getSelectedRow(); isHeading(row))
    {
        int target = -1;
        if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() && lastFontRow >= 0) target = lastFontRow;
        const int way = lastFontRow < 0 || row > lastFontRow ? 1 : -1;
        for (int r = row + way; target < 0 && r >= 0 && r < items.size(); r += way)
            if (!isHeading(r)) target = r;
        for (int r = row - way; target < 0 && r >= 0 && r < items.size(); r -= way)
            if (!isHeading(r)) target = r;
        if (target >= 0)
        {
            list.selectRow(target);
            return;
        }
    }
    if (!isHeading(list.getSelectedRow())) lastFontRow = list.getSelectedRow();
    const int choice = selectedChoice();
    const bool shown = choice >= 0;
    for (auto* component : std::initializer_list<juce::Component*> { &nameLabel, &sourceLabel, &detailLabel, &useButton })
        component->setVisible(shown || (component == &useButton && setup.spamList)); // (Done always shows.)
    if (!shown)
    {
        still = {};
        repaint();
        return;
    }
    nameLabel.setText(choice == FontLibrary::customChoice && setup.customFontName.isNotEmpty() ? setup.customFontName
                                                                                              : FontLibrary::menuName(choice),
                      juce::dontSendNotification);
    sourceLabel.setText(choice < FontLibrary::systemCount ? "SYSTEM FONT"
                        : choice == FontLibrary::customChoice ? "YOUR FONT FILE"
                                                              : juce::String("BUNDLED WITH ") + juce::String(Edition::productName).toUpperCase(),
                        juce::dontSendNotification);
    renderStill(choice);
    if (setup.spamList)
        showSpamLine(choice);
    else
        detailLabel.setText(choice == setup.current ? "The font in use" : "Use font (or double-click) to use it", juce::dontSendNotification);
    repaint();
}

void FontBrowser::showSpamLine(int choice)
{
    detailLabel.setText(inSpam(choice) ? "In Font spam's cycle (Space leaves it out)" : "Left out of Font spam (Space puts it in)",
                        juce::dontSendNotification);
}

bool FontBrowser::onCheckbox(juce::Point<int> position) const
{
    return checkArea(list.getVisibleRowWidth(), list.getRowHeight()).expanded(8, 10).contains(position);
}

// A row of Font spam's list: drawn as the list draws one; a click on its
// checkbox ticks the font (or a heading's section) and leaves the selection,
// and so the still, as it is; a click elsewhere selects it.
class FontBrowser::SpamRow final : public juce::Component
{
public:
    explicit SpamRow(FontBrowser& browser) : owner(browser) {}
    int row = -1;
    bool selected = false;

    void paint(juce::Graphics& g) override { owner.paintListBoxItem(row, g, getWidth(), getHeight(), selected); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (owner.onCheckbox(e.getPosition()))
        {
            owner.listBoxItemClicked(row, e);
            return;
        }
        owner.list.selectRowsBasedOnModifierKeys(row, e.mods, false);
        owner.list.grabKeyboardFocus();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override { owner.listBoxItemDoubleClicked(row, e); }

private:
    FontBrowser& owner;
};

juce::Component* FontBrowser::refreshComponentForRow(int row, bool selected, juce::Component* existing)
{
    if (!setup.spamList)
    {
        delete existing;
        return nullptr;
    }
    auto* spamRow = dynamic_cast<SpamRow*>(existing);
    if (spamRow == nullptr)
    {
        delete existing;
        spamRow = new SpamRow(*this);
    }
    spamRow->row = row;
    spamRow->selected = selected;
    spamRow->repaint();
    return spamRow;
}

void FontBrowser::listBoxItemClicked(int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= items.size() || !setup.spamList) return;
    // The checkbox (with room around it, as it is small).
    if (!onCheckbox(e.getPosition())) return;
    if (isHeading(row)) toggleSection(row);
    else setInSpam(items.getReference(row).choice, !inSpam(items.getReference(row).choice));
}

void FontBrowser::listBoxItemDoubleClicked(int row, const juce::MouseEvent& e)
{
    if (setup.spamList && onCheckbox(e.getPosition())) return;
    if (row >= 0 && row < items.size() && items.getReference(row).choice >= 0) chooseSelected();
}

void FontBrowser::returnKeyPressed(int) { chooseSelected(); }

void FontBrowser::chooseSelected()
{
    if (closing) return;
    const int choice = selectedChoice();
    if (choice < 0) return;
    if (setup.spamList)
    {
        // Font spam's list: the font goes in or out, and the list stays open.
        setInSpam(choice, !inSpam(choice));
        return;
    }
    if (setup.onChoose) setup.onChoose(choice);
    close();
}

void FontBrowser::chooseFile()
{
    if (closing) return;
    chooser = std::make_shared<juce::FileChooser>("Choose a font", juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                                                  "*.ttf;*.otf");
    juce::Component::SafePointer<FontBrowser> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc)
        {
            const auto file = fc.getResult();
            if (safe == nullptr || safe->closing || !file.existsAsFile()) return;
            if (safe->setup.onChooseFile) safe->setup.onChooseFile(file);
            if (safe != nullptr) safe->close();
        });
}

void FontBrowser::close()
{
    if (closing) return;
    closing = true;
    setVisible(false);
    if (onClose) onClose();
}

juce::Rectangle<int> FontBrowser::panelArea() const
{
    const auto available = getLocalBounds().reduced(24, 32);
    return available.withSizeKeepingCentre(juce::jmin(980, available.getWidth()), juce::jmin(640, available.getHeight()));
}

int FontBrowser::listWidth() const { return juce::jlimit(190, 300, (int)(panelArea().getWidth() * 0.32)); }

juce::Rectangle<int> FontBrowser::detailArea() const
{
    const auto panel = panelArea();
    const int left = panel.getX() + 18 + listWidth() + 36;
    return { left, panel.getY() + 107, panel.getRight() - 26 - left, panel.getHeight() - 190 };
}

void FontBrowser::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::canvas.withAlpha(0.84f));
    const auto panel = panelArea();
    g.setColour(LyricTheme::panel);
    g.fillRoundedRectangle(panel.toFloat(), 12.0f);
    g.setColour(LyricTheme::border);
    g.drawRoundedRectangle(panel.toFloat().reduced(0.5f), 12.0f, 1.0f);
    g.setColour(LyricTheme::text);
    g.setFont(LyricTheme::ui(23.0f, true));
    g.drawText(setup.spamList ? "Font spam fonts" : "Fonts", panel.getX() + 26, panel.getY() + 20, panel.getWidth() - 140, 31, juce::Justification::centredLeft);
    g.setColour(LyricTheme::muted);
    g.setFont(LyricTheme::ui(12.5f));
    g.drawText(setup.subtitle.isNotEmpty() ? setup.subtitle
               : juce::String(setup.spamList ? "The typefaces Font spam cycles through." : "The typeface of the words."),
               panel.getX() + 26, panel.getY() + 54, panel.getWidth() - 52, 20, juce::Justification::centredLeft);
    g.setColour(LyricTheme::borderSoft);
    g.drawHorizontalLine(panel.getY() + 88, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
    g.drawHorizontalLine(panel.getBottom() - 66, (float)panel.getX() + 1.0f, (float)panel.getRight() - 1.0f);
    g.drawVerticalLine(list.getRight() + 13, (float)panel.getY() + 106.0f, (float)panel.getBottom() - 83.0f);
    // Over the checkboxes: what they are for.
    if (setup.spamList)
    {
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::ui(9.5f, true));
        g.drawText("IN THE CYCLE", list.getX(), list.getY() - 15, list.getWidth() - 12, 14, juce::Justification::centredRight);
    }
    if (!still.isValid()) return;
    g.setColour(LyricTheme::canvas);
    g.fillRoundedRectangle(stillArea.toFloat(), 7.0f);
    {
        juce::Graphics::ScopedSaveState save(g);
        juce::Path clip;
        clip.addRoundedRectangle(stillArea.toFloat(), 7.0f);
        g.reduceClipRegion(clip);
        g.drawImageWithin(still, stillArea.getX(), stillArea.getY(), stillArea.getWidth(), stillArea.getHeight(),
                          juce::RectanglePlacement::centred);
    }
    g.setColour(LyricTheme::borderSoft);
    g.drawRoundedRectangle(stillArea.toFloat().reduced(0.5f), 7.0f, 1.0f);
    g.setColour(LyricTheme::subtle);
    g.setFont(LyricTheme::ui(9.5f, true));
    g.drawText(stillInFallback ? "IN TUFF: THE WORDS ARE HARD TO READ IN THE CURRENT LOOK" : "IN THE CURRENT LOOK",
               stillArea.withY(stillArea.getBottom() + 10).withHeight(16), juce::Justification::centredLeft);
}

void FontBrowser::resized()
{
    const auto panel = panelArea();
    const auto detail = detailArea();
    list.setBounds(panel.getX() + 18, panel.getY() + 112, listWidth(), panel.getHeight() - 190);
    if (list.getSelectedRow() >= 0) list.scrollToEnsureRowIsOnscreen(list.getSelectedRow()); // (The font in use, once the list has a size.)
    const int stillHeight = juce::jmin(juce::jmax(90, detail.getHeight() - 150), (int)(detail.getWidth() * 9.0 / 16.0));
    stillArea = { detail.getX(), detail.getY() + 92, stillHeight * 16 / 9, stillHeight };
    const int actionY = panel.getBottom() - 50;
    closeButton.setBounds(panel.getRight() - 98, panel.getY() + 24, 72, 32);
    sourceLabel.setBounds(detail.withHeight(16));
    nameLabel.setBounds(detail.getX(), detail.getY() + 25, detail.getWidth(), 54);
    detailLabel.setBounds(detail.getX(), stillArea.getBottom() + 34, detail.getWidth(), 22);
    useButton.setBounds(panel.getRight() - 154, actionY, 128, 34);
    fileButton.setBounds(panel.getX() + 26, actionY, 170, 34);
}

void FontBrowser::mouseUp(const juce::MouseEvent& e)
{
    if (!panelArea().contains(e.getPosition())) close();
}
