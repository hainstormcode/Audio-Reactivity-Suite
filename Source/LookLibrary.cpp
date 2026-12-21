#include "SafeFiles.h"
#include "LookLibrary.h"
#include "PluginProcessor.h"
#include <map>
#include <set>

namespace LookLibrary
{
namespace
{
constexpr const char* bankMagic = "LYRICVSTBANK";
constexpr int bankMagicLength = 12;
constexpr int bankVersion = 2;
// A bank comes from someone else. A few kilobytes of it can unpack to
// gigabytes, so only as much is unpacked as a real bank could hold
// (thousands of looks are a few megabytes).
constexpr juce::int64 maximumBankBytes = 64 * 1024 * 1024;
// One look is a few kilobytes.
constexpr juce::int64 maximumLookFileBytes = 4 * 1024 * 1024;

juce::String counted(int count, const char* noun)
{
    return juce::String(count) + " " + noun + (count == 1 ? "" : "s");
}

// A look saved by Audio Playground has none of Lyric Video Maker's type controls.
bool lookIsAudioLab(const juce::XmlElement& look)
{
    return !look.hasAttribute("text_size") && !look.hasAttribute("textSize");
}

bool sameLook(const VisualPreset& a, const VisualPreset& b)
{
    const auto lookA = PresetBlend::fromPreset(a, 0), lookB = PresetBlend::fromPreset(b, 0);
    for (const auto& control : lookControls)
        if (control.get(lookA) != control.get(lookB)) return false;
    return true;
}

juce::String uniqueName(const juce::String& wanted, const std::function<bool(const juce::String&)>& taken)
{
    if (!taken(wanted)) return wanted;
    for (int n = 2;; ++n)
        if (const auto candidate = wanted + " (" + juce::String(n) + ")"; !taken(candidate))
            return candidate;
}

struct ImportCount
{
    int added = 0, alreadyThere = 0, renamed = 0, leftOut = 0;
    juce::StringArray names; // As added.
};

// The most looks one import adds to one product's library (a bank from
// someone else can hold any number: tens of thousands filled the library,
// which the product then reads at every launch).
constexpr int maximumImportedLooks = 1000;

// A look as compared for "already there": its attributes in any order and its
// children, without its name.
juce::String lookContent(const juce::XmlElement& element, bool withoutName = true)
{
    juce::StringArray attributes;
    for (int i = 0; i < element.getNumAttributes(); ++i)
        if (!(withoutName && element.getAttributeName(i) == "name"))
            attributes.add(element.getAttributeName(i) + "=" + element.getAttributeValue(i));
    attributes.sort(false);
    auto text = element.getTagName() + "{" + attributes.joinIntoString("\x1f");
    for (const auto* child : element.getChildIterator())
        text << "[" << lookContent(*child, false) << "]";
    return text + "}";
}

// Adds looks to one product's library, as files (the other product's
// controls are not known to this one). Looks already there (yours, or this
// product's factory looks) are skipped, and clashing names renamed.
ImportCount importInto(bool audioLabEdition, const std::vector<const juce::XmlElement*>& looks, const PresetManager& presets)
{
    ImportCount count;
    const auto presetDirectory = PresetManager::getLibraryDirectory(audioLabEdition).getChildFile("Presets");
    const auto factoryLooks = PresetManager::getFactoryPresetNames(audioLabEdition);
    // The library as it is, read once: its names (as the file system compares
    // them, without case) and each look's content. Each look of the import
    // used to read the files of its name's copies again, so a bank of many
    // looks of one name took a time growing with the square of their number.
    std::set<juce::String> takenNames;
    std::map<juce::String, juce::StringArray> namesByContent;
    for (const auto& file : presetDirectory.findChildFiles(juce::File::findFiles, false, "*" + juce::String(lookExtension)))
    {
        const auto name = file.getFileNameWithoutExtension();
        takenNames.insert(name.toLowerCase());
        if (const auto existing = SafeFiles::parseXml(file, SafeFiles::maximumLookBytes))
            namesByContent[lookContent(*existing)].add(name);
    }
    for (const auto& factory : factoryLooks) takenNames.insert(factory.toLowerCase());
    // `name` is `clean` or a copy of it under a new name ("Mine (2)").
    const auto copyName = [](const juce::String& name, const juce::String& clean)
    {
        if (name.equalsIgnoreCase(clean)) return true;
        if (!name.startsWithIgnoreCase(clean + " (") || !name.endsWithChar(')')) return false;
        const auto number = name.substring(clean.length() + 2).dropLastCharacters(1);
        return number.isNotEmpty() && number.containsOnly("0123456789");
    };
    for (const auto* element : looks)
    {
        if (count.added >= maximumImportedLooks)
        {
            ++count.leftOut;
            continue;
        }
        auto clean = PresetManager::legalName(element->getStringAttribute("name", "Unnamed"));
        if (clean.isEmpty()) clean = "Imported look";
        juce::XmlElement look(*element);
        look.setAttribute("name", clean);
        const auto content = lookContent(look);
        // Already there: a factory look shared back, or a look of yours under
        // its name or a copy imported before under a new one ("Mine (2)").
        bool there = factoryLooks.contains(clean) && audioLabEdition == Edition::audioLab
                  && presets.getPresetByName(clean).isFactory && sameLook(presets.getPresetByName(clean), PresetManager::fromXml(look));
        if (const auto same = namesByContent.find(content); !there && same != namesByContent.end())
            for (const auto& name : same->second)
                there = there || copyName(name, clean);
        if (there)
        {
            ++count.alreadyThere;
            continue;
        }
        const auto name = uniqueName(clean, [&](const juce::String& n) { return takenNames.count(n.toLowerCase()) > 0; });
        look.setAttribute("name", name);
        presetDirectory.createDirectory();
        if (!SafeFiles::writeXmlAtomically(presetDirectory.getChildFile(name + lookExtension), look)) continue;
        takenNames.insert(name.toLowerCase());
        namesByContent[content].add(name);
        count.renamed += name != clean ? 1 : 0;
        ++count.added;
        count.names.add(name);
    }
    return count;
}
}

bool exportBank(const juce::File& file)
{
    // Both products' looks, each under its product's name, so an import (in
    // either product) puts every look where it does something.
    juce::XmlElement root("LyricVSTBank");
    root.setAttribute("version", bankVersion);
    for (const bool audioLabEdition : { false, true })
    {
        const auto library = PresetManager::getLibraryDirectory(audioLabEdition);
        auto* product = root.createNewChildElement("Product");
        product->setAttribute("name", Edition::productNameOf(audioLabEdition));
        auto* lookList = product->createNewChildElement("Presets");
        auto lookFiles = library.getChildFile("Presets").findChildFiles(juce::File::findFiles, false, juce::String("*") + lookExtension);
        lookFiles.sort();
        for (const auto& lookFile : lookFiles)
            if (auto xml = SafeFiles::parseXml(lookFile, SafeFiles::maximumLookBytes); xml != nullptr && xml->hasTagName("VisualPreset"))
                lookList->addChildElement(xml.release());
    }

    juce::MemoryOutputStream text;
    root.writeTo(text);
    // Written beside the bank and swapped in: a failed write leaves a bank
    // that was already there as it was.
    juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream out(temporary.getFile());
        if (out.failedToOpen()) return false;
        out.write(bankMagic, bankMagicLength);
        out.writeInt(bankVersion);
        {
            juce::GZIPCompressorOutputStream compressed(out, 9);
            compressed.write(text.getData(), text.getDataSize());
            compressed.flush();
        }
        out.flush();
        if (!out.getStatus().wasOk()) return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}

juce::String importBank(const juce::File& file, PresetManager& presets)
{
    juce::FileInputStream in(file);
    if (in.failedToOpen()) return "Could not open that preset bank";
    char magic[bankMagicLength] {};
    if (in.read(magic, bankMagicLength) != bankMagicLength || std::memcmp(magic, bankMagic, bankMagicLength) != 0)
        return "That file is not a preset bank";
    if (in.readInt() > bankVersion) return juce::String("That preset bank needs a newer ") + Edition::productName;
    juce::GZIPDecompressorInputStream decompressed(&in, false);
    juce::MemoryOutputStream text;
    if (text.writeFromInputStream(decompressed, maximumBankBytes + 1) > maximumBankBytes)
        return "That preset bank is too large to be a bank of looks";
    const auto xml = SafeFiles::parseXml(text.toString());
    if (xml == nullptr || !xml->hasTagName("LyricVSTBank")) return "That preset bank is damaged";

    // Each product's looks: [0] Lyric Video Maker, [1] Audio Playground.
    std::vector<const juce::XmlElement*> looks[2];
    int templates = 0; // In banks from before templates were removed: left out.
    const auto take = [&](const juce::XmlElement& parent, std::vector<const juce::XmlElement*>* byProduct)
    {
        if (const auto* list = parent.getChildByName("Presets"))
            for (const auto* element : list->getChildIterator())
                if (element->hasTagName("VisualPreset"))
                    (byProduct != nullptr ? *byProduct : looks[lookIsAudioLab(*element)]).push_back(element);
        if (const auto* list = parent.getChildByName("Templates")) templates += list->getNumChildElements();
    };
    if (xml->getChildByName("Product") != nullptr)
    {
        for (const auto* product : xml->getChildWithTagNameIterator("Product"))
            for (const bool audioLabEdition : { false, true })
                if (const auto name = product->getStringAttribute("name"); name == Edition::productNameOf(audioLabEdition)
                                                                   || name == Edition::formerProductNameOf(audioLabEdition))
                    take(*product, &looks[audioLabEdition]);
    }
    else
        take(*xml, nullptr); // An older bank (one product's library, unnamed): told by the looks.

    const auto mine = importInto(Edition::audioLab, looks[Edition::audioLab], presets);
    const auto theirs = importInto(!Edition::audioLab, looks[!Edition::audioLab], presets);
    presets.loadPresets();

    auto summary = "Imported " + counted(mine.added, "look") + " for " + Edition::productName + " and "
                 + counted(theirs.added, "look") + " for " + Edition::productNameOf(!Edition::audioLab);
    if (const int renamed = mine.renamed + theirs.renamed; renamed > 0)
        summary << " (" << counted(renamed, "renamed look") << ")";
    if (templates > 0)
        summary << "; left out " << counted(templates, "template") << " (templates are now projects)";
    if (const int leftOut = mine.leftOut + theirs.leftOut; leftOut > 0)
        summary << "; left out " << counted(leftOut, "look") << " (one import adds at most " << maximumImportedLooks << ")";
    return summary;
}

juce::String importLookFiles(const juce::Array<juce::File>& files, PresetManager& presets)
{
    std::vector<std::unique_ptr<juce::XmlElement>> parsed;
    std::vector<const juce::XmlElement*> looks[2];
    juce::StringArray notLooks;
    for (const auto& file : files)
    {
        std::unique_ptr<juce::XmlElement> xml;
        if (file.existsAsFile() && file.getSize() <= maximumLookFileBytes) xml = SafeFiles::parseXml(file, maximumLookFileBytes);
        if (xml == nullptr || !xml->hasTagName("VisualPreset"))
        {
            notLooks.add(file.getFileName());
            continue;
        }
        // A look file is named after its look; one without a name inside takes the file's.
        if (xml->getStringAttribute("name").trim().isEmpty()) xml->setAttribute("name", file.getFileNameWithoutExtension());
        looks[lookIsAudioLab(*xml)].push_back(xml.get());
        parsed.push_back(std::move(xml));
    }
    const auto mine = importInto(Edition::audioLab, looks[Edition::audioLab], presets);
    const auto theirs = importInto(!Edition::audioLab, looks[!Edition::audioLab], presets);
    presets.loadPresets();

    juce::StringArray said;
    if (mine.added == 1 && theirs.added == 0) said.add("Imported the look \"" + mine.names[0] + "\"");
    else if (mine.added > 0) said.add("Imported " + counted(mine.added, "look"));
    if (theirs.added > 0)
        said.add("added " + counted(theirs.added, "look") + " to " + Edition::productNameOf(!Edition::audioLab)
                 + " (made there)");
    if (const int there = mine.alreadyThere + theirs.alreadyThere; there > 0)
        said.add(there == 1 && files.size() == 1 ? juce::String("That look is already in your library")
                                                 : counted(there, "look") + " already in your library");
    if (!notLooks.isEmpty())
        said.add((notLooks.size() == 1 ? notLooks[0] + " is not a look file" : counted(notLooks.size(), "file") + " are not look files"));
    if (const int leftOut = mine.leftOut + theirs.leftOut; leftOut > 0)
        said.add("left out " + counted(leftOut, "look") + " (one import adds at most " + juce::String(maximumImportedLooks) + ")");
    if (said.isEmpty()) return "No looks to import";
    auto text = said.joinIntoString("; ");
    return text.substring(0, 1).toUpperCase() + text.substring(1);
}

juce::File fileToShow(const VisualPreset& look, const PresetManager& presets)
{
    if (!look.isFactory) return presets.getPresetFile(look.name);
    // Written each time, so it is the look as this version has it.
    const auto folder = PresetManager::getLibraryDirectory().getChildFile("Factory looks");
    folder.createDirectory();
    const auto file = folder.getChildFile(PresetManager::legalName(look.name) + lookExtension);
    if (auto xml = PresetManager::toXml(look); xml == nullptr || !xml->writeTo(file)) return {};
    return file;
}

juce::String loadNewcomerDemo(LyricVSTAudioProcessor& processor, const PresetManager& presets)
{
    PresetBlendBank bank;
    bank.slots.clear(); // (A new bank starts with two.)
    juce::StringArray missing;
    const struct { const char* look; PresetTransition transition; } snapshots[] {
        { "Tuff", PresetTransition::crt }, { "CRT 1", PresetTransition::blend }, { "Night Signal", PresetTransition::blend } };
    for (const auto& snapshot : snapshots)
    {
        auto preset = presets.getPresetByName(snapshot.look);
        PresetBlendSlot slot;
        slot.name = snapshot.look;
        if (!preset.isFactory)
        {
            // (Every edition with the demo has these looks; a library of
            // yours cannot replace them.)
            missing.add(snapshot.look);
            preset = PresetManager::createDefaultPreset(snapshot.look);
            slot.name << " (missing)";
        }
        slot.look = PresetBlend::fromPreset(preset, 0);
        slot.transition = snapshot.transition;
        slot.transitionAmount = 1.0f;
        slot.pendingDefault = slot.legacyLive = false;
        bank.slots.push_back(std::move(slot));
    }
    bank.activeSlot = 0;
    processor.applySnapshotBank(std::move(bank), 0.0f);
    return missing.isEmpty() ? juce::String("Loaded the Newcomer Demo")
                             : "Loaded the Newcomer Demo; missing looks: " + missing.joinIntoString(", ");
}

juce::StringArray newcomerDemoLyrics()
{
    return { juce::String("Welcome to ") + Edition::titleOf(false), "Your words, your look", "Paste lyrics into Script",
             "Tap Down Arrow on every line", "Blend between snapshots", "Now make it yours" };
}
}
