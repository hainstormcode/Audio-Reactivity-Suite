#include "TemplateManager.h"
#include "PluginProcessor.h"
#include "AppEngine.h"

namespace
{
constexpr const char* bankMagic = "LYRICVSTBANK";
constexpr int bankMagicLength = 12;
constexpr int bankVersion = 2;
constexpr juce::int64 maximumBankBytes = 64 * 1024 * 1024;

bool sameLook(const LookParams& a, const LookParams& b)
{
    if (a.fontChoice != b.fontChoice) return false;
    for (const auto& control : lookControls)
        if (control.get(a) != control.get(b)) return false;
    return true;
}

// Full snapshot properties for one slot (as PresetBlend::toState writes them).
juce::ValueTree slotState(const juce::String& name, const LookParams& look, PresetTransition transition,
                          float transitionAmount = 1.0f)
{
    PresetBlendBank single;
    single.slots.resize(1);
    single.slots[0].name = name;
    single.slots[0].look = look;
    single.slots[0].transition = transition;
    single.slots[0].transitionAmount = transitionAmount;
    single.slots[0].pendingDefault = false;
    return PresetBlend::toState(single).getChild(0).createCopy();
}

// A template's song, tempo and playhead, in the app. Returns what went wrong, if anything.
juce::String applySession(AppHost& host, const juce::ValueTree& session)
{
    const auto path = session.getProperty("audio").toString();
    if (!juce::File::isAbsolutePath(path)) return {};
    const juce::File song(path);
    if (!song.existsAsFile()) return "its song was not found (" + song.getFileName() + ")";
    if (host.getAudioFile() != song && !host.loadAudioFile(song)) return "its song could not be loaded";
    host.setTempo((double)session.getProperty("tempo", 0.0));
    host.setPlayPosition((double)session.getProperty("position", 0.0));
    return {};
}

juce::String uniqueName(const juce::String& wanted, const std::function<bool(const juce::String&)>& taken)
{
    if (!taken(wanted)) return wanted;
    for (int n = 2;; ++n)
        if (const auto candidate = wanted + " (" + juce::String(n) + ")"; !taken(candidate))
            return candidate;
}
}

TemplateManager::TemplateManager(PresetManager& library) : presets(library) {}

juce::File TemplateManager::getTemplateDirectory()
{
    return PresetManager::getLibraryDirectory().getChildFile("Templates");
}

std::vector<TemplateManager::Entry> TemplateManager::getTemplates() const
{
    // The Newcomer Demo is Lyric Video Maker's (lyric looks and demo lyrics).
    std::vector<Entry> result;
    if (Edition::lyrics) result.push_back({ newcomerDemoName, true });
    juce::StringArray names;
    for (const auto& file : getTemplateDirectory().findChildFiles(juce::File::findFiles, false,
                                                                  juce::String("*") + fileExtension))
        names.add(file.getFileNameWithoutExtension());
    names.sortNatural();
    for (const auto& name : names)
        result.push_back({ name, false });
    return result;
}

const VisualPreset* TemplateManager::findPreset(const juce::String& name, bool factory) const
{
    const VisualPreset* fallback = nullptr;
    // The factory "Ink Bloom" preset is now "Watercolor"; old templates link the old name.
    const auto wanted = factory && name == "Ink Bloom" ? juce::String("Watercolor") : name;
    // (A look saved before names were made legal file names is found by the
    // name it has now.)
    const auto legal = PresetManager::legalName(wanted);
    for (const auto& preset : presets.getPresets())
        if (preset.name == wanted || preset.name == legal)
        {
            if (preset.isFactory == factory) return &preset;
            fallback = &preset;
        }
    return fallback;
}

juce::ValueTree TemplateManager::capture(const LyricVSTAudioProcessor& processor, const juce::String& name) const
{
    auto bank = *processor.getBlendBank();
    // The entered snapshot's look is the look layer.
    auto& entered = bank.slots[(size_t)bank.activeSlot].look;
    entered = processor.getRawLook();
    entered.customFont.reset();

    auto blendState = PresetBlend::toState(bank);
    for (int i = 0; i < (int)bank.slots.size(); ++i)
    {
        const auto& slot = bank.slots[(size_t)i];
        // Prefer factory presets: they are always available when loading.
        const VisualPreset* match = nullptr;
        for (const bool factory : { true, false })
            for (const auto& preset : presets.getPresets())
                if (match == nullptr && preset.isFactory == factory
                    && sameLook(slot.look, PresetBlend::fromPreset(preset, slot.look.fontChoice)))
                    match = &preset;
        if (match == nullptr) continue;
        // An unmodified preset is referenced, not stored again.
        juce::ValueTree reference("Slot");
        reference.setProperty("name", slot.name, nullptr);
        reference.setProperty("transition", (int)slot.transition, nullptr);
        reference.setProperty("transition_amount", slot.transitionAmount, nullptr);
        reference.setProperty("font_choice", slot.look.fontChoice, nullptr);
        reference.setProperty("preset", match->name, nullptr);
        reference.setProperty("preset_factory", match->isFactory, nullptr);
        blendState.removeChild(i, nullptr);
        blendState.addChild(reference, i, nullptr);
    }

    juce::ValueTree tree("LyricVSTTemplate");
    tree.setProperty("name", name, nullptr);
    tree.setProperty("version", 1, nullptr);
    tree.setProperty("blend", processor.getAPVTS().getRawParameterValue("preset_blend")->load(), nullptr);
    tree.setProperty("custom_font_path", processor.getAPVTS().state.getProperty("custom_font_path"), nullptr);
    tree.appendChild(blendState, nullptr);
    // In the app: the song (its file, as AppEngine saves it) and where the playhead is.
    if (const auto* host = processor.getAppHost(); host != nullptr && host->hasAudio())
    {
        tree.appendChild(AppEngine::makeSessionState(host->getAudioFile(), host->getTempo(), host->getPlayPosition()), nullptr);
    }
    return tree;
}

bool TemplateManager::saveTemplate(const LyricVSTAudioProcessor& processor, const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName(name.trim());
    if (clean.isEmpty()) return false;
    auto directory = getTemplateDirectory();
    directory.createDirectory();
    const auto xml = capture(processor, clean).createXml();
    return xml != nullptr && xml->writeTo(directory.getChildFile(clean + fileExtension));
}

juce::String TemplateManager::findSavedTemplateName(const juce::String& name) const
{
    const auto clean = juce::File::createLegalFileName(name.trim());
    if (clean.isEmpty()) return {};
    for (const auto& file : getTemplateDirectory().findChildFiles(juce::File::findFiles, false,
                                                                   juce::String("*") + fileExtension))
        if (file.getFileNameWithoutExtension().equalsIgnoreCase(clean))
            return file.getFileNameWithoutExtension();
    return {};
}

bool TemplateManager::deleteTemplate(const juce::String& name)
{
    return getTemplateDirectory().getChildFile(name + fileExtension).deleteFile();
}

juce::ValueTree TemplateManager::findTemplate(const juce::String& name) const
{
    if (Edition::lyrics && name == newcomerDemoName) return newcomerDemo();
    const auto file = getTemplateDirectory().getChildFile(name + fileExtension);
    if (auto xml = juce::XmlDocument::parse(file); xml != nullptr && xml->hasTagName("LyricVSTTemplate"))
        return juce::ValueTree::fromXml(*xml);
    return {};
}

juce::ValueTree TemplateManager::resolveReferences(const juce::ValueTree& blendState, juce::StringArray& missing) const
{
    auto resolved = blendState.createCopy();
    for (int i = 0; i < resolved.getNumChildren(); ++i)
    {
        const auto child = resolved.getChild(i);
        if (!child.hasProperty("preset")) continue;
        const auto presetName = child.getProperty("preset").toString();
        const int font = child.getProperty("font_choice", 0);
        auto name = child.getProperty("name", presetName).toString();
        const auto transition = (PresetTransition)juce::jlimit(0, lastTransition, (int)child.getProperty("transition", 0));
        const float transitionAmount = juce::jlimit(0.0f, 1.0f, (float)child.getProperty("transition_amount", 1.0f));
        LookParams look;
        if (const auto* preset = findPreset(presetName, (bool)child.getProperty("preset_factory", false)))
            look = PresetBlend::fromPreset(*preset, font);
        else
        {
            missing.addIfNotAlreadyThere(presetName);
            look = PresetBlend::fromPreset(PresetManager::createDefaultPreset(presetName), font);
            name += " (missing)";
        }
        resolved.removeChild(i, nullptr);
        resolved.addChild(slotState(name, look, transition, transitionAmount), i, nullptr);
    }
    return resolved;
}

juce::String TemplateManager::applyTemplate(LyricVSTAudioProcessor& processor, const juce::ValueTree& tree)
{
    if (!tree.hasType("LyricVSTTemplate")) return "That template could not be read";
    juce::StringArray missing;
    const auto blendState = resolveReferences(tree.getChildWithName("PresetBlend"), missing);
    auto bank = PresetBlend::fromState(blendState, processor.getAPVTS());
    for (auto& slot : bank.slots) slot.pendingDefault = slot.legacyLive = false;
    processor.applyTemplateBank(std::move(bank), (float)tree.getProperty("blend", 0.0f));
    const auto fontPath = tree.getProperty("custom_font_path").toString();
    if (juce::File::isAbsolutePath(fontPath) && juce::File(fontPath).existsAsFile())
        processor.setCustomFontPath(fontPath);
    const auto session = tree.getChildWithName("Session");
    juce::String songProblem;
    if (auto* host = processor.getAppHost(); host != nullptr && session.isValid())
        songProblem = applySession(*host, session);
    const auto name = tree.getProperty("name").toString();
    juce::StringArray problems;
    if (!missing.isEmpty())
        problems.add("missing preset" + juce::String(missing.size() > 1 ? "s: " : ": ") + missing.joinIntoString(", "));
    if (songProblem.isNotEmpty()) problems.add(songProblem);
    if (problems.isEmpty())
        return "Loaded template \"" + name + "\"" + (processor.getAppHost() != nullptr && session.isValid() ? " with its song" : "");
    return "Loaded \"" + name + "\"; " + problems.joinIntoString("; ");
}

juce::String TemplateManager::loadTemplate(LyricVSTAudioProcessor& processor, const juce::String& name)
{
    return applyTemplate(processor, findTemplate(name));
}

juce::ValueTree TemplateManager::newcomerDemo()
{
    juce::ValueTree blendState("PresetBlend");
    blendState.setProperty("active", 0, nullptr);
    const struct { const char* preset; PresetTransition transition; } looks[] {
        { "Tuff", PresetTransition::crt }, { "Minimalist CRT", PresetTransition::blend }, { "Night Signal", PresetTransition::blend } };
    for (const auto& look : looks)
    {
        juce::ValueTree reference("Slot");
        reference.setProperty("name", look.preset, nullptr);
        reference.setProperty("transition", (int)look.transition, nullptr);
        reference.setProperty("font_choice", 0, nullptr);
        reference.setProperty("preset", look.preset, nullptr);
        reference.setProperty("preset_factory", true, nullptr);
        blendState.appendChild(reference, nullptr);
    }
    juce::ValueTree tree("LyricVSTTemplate");
    tree.setProperty("name", newcomerDemoName, nullptr);
    tree.setProperty("version", 1, nullptr);
    tree.setProperty("blend", 0.0f, nullptr);
    tree.appendChild(blendState, nullptr);
    return tree;
}

juce::StringArray TemplateManager::newcomerDemoLyrics()
{
    return { juce::String("Welcome to ") + Edition::titleOf(false), "Your words, your look", "Paste lyrics into Script",
             "Tap Down Arrow on every line", "Blend between snapshots", "Now make it yours" };
}

namespace
{
juce::String counted(int count, const char* noun)
{
    return juce::String(count) + " " + noun + (count == 1 ? "" : "s");
}

// A look saved by Audio Playground has none of Lyric Video Maker's type controls.
bool presetIsAudioLab(const juce::XmlElement& preset)
{
    return !preset.hasAttribute("text_size") && !preset.hasAttribute("textSize");
}

// Which product an older bank's template was made in (newer banks say):
// from its stored snapshots, else from the looks it refers to.
bool templateIsAudioLab(const juce::XmlElement& tree, const std::map<juce::String, bool>& bankPresets)
{
    const auto* blend = tree.getChildByName("PresetBlend");
    if (blend == nullptr) return Edition::audioLab;
    for (const auto* slot : blend->getChildIterator())
        if (!slot->hasAttribute("preset")) return !slot->hasAttribute("text_size");
    const auto lyricLooks = PresetManager::getFactoryPresetNames(false);
    const auto audioLabLooks = PresetManager::getFactoryPresetNames(true);
    for (const auto* slot : blend->getChildIterator())
    {
        const auto look = slot->getStringAttribute("preset");
        if (slot->getBoolAttribute("preset_factory", false))
        {
            if (lyricLooks.contains(look) != audioLabLooks.contains(look)) return audioLabLooks.contains(look);
        }
        else if (const auto found = bankPresets.find(look); found != bankPresets.end())
            return found->second;
    }
    return Edition::audioLab;
}

struct BankContents
{
    std::vector<const juce::XmlElement*> presets, templates;
};

struct ImportCount
{
    int presets = 0, templates = 0, renamed = 0;
};

// Adds a bank's looks and templates to one product's library, as files (the
// other product's controls are not known to this one). Identical looks are
// skipped, clashing names renamed, and templates follow renamed looks.
ImportCount importInto(bool audioLabEdition, const BankContents& contents)
{
    ImportCount count;
    const auto library = PresetManager::getLibraryDirectory(audioLabEdition);
    const auto presetDirectory = library.getChildFile("Presets");
    const auto templateDirectory = library.getChildFile("Templates");
    const auto factoryLooks = PresetManager::getFactoryPresetNames(audioLabEdition);
    std::map<juce::String, juce::String> presetNames; // Bank name -> library name.
    for (const auto* element : contents.presets)
    {
        const auto original = element->getStringAttribute("name", "Unnamed");
        auto clean = juce::File::createLegalFileName(original.trim());
        if (clean.isEmpty()) clean = "Imported look";
        juce::XmlElement preset(*element);
        preset.setAttribute("name", clean);
        if (!factoryLooks.contains(clean))
            if (const auto existing = juce::XmlDocument::parse(presetDirectory.getChildFile(clean + ".xml"));
                existing != nullptr && existing->isEquivalentTo(&preset, true))
            {
                presetNames[original] = clean; // Already in the library.
                continue;
            }
        const auto name = uniqueName(clean, [&](const juce::String& n)
        {
            return factoryLooks.contains(n) || presetDirectory.getChildFile(n + ".xml").existsAsFile();
        });
        preset.setAttribute("name", name);
        presetNames[original] = name;
        presetDirectory.createDirectory();
        if (!preset.writeTo(presetDirectory.getChildFile(name + ".xml"))) continue;
        count.renamed += name != clean ? 1 : 0;
        ++count.presets;
    }

    for (const auto* element : contents.templates)
    {
        auto tree = juce::ValueTree::fromXml(*element);
        // Keep user-preset references pointing at the imported copies.
        auto blendState = tree.getChildWithName("PresetBlend");
        for (int i = 0; i < blendState.getNumChildren(); ++i)
        {
            auto slot = blendState.getChild(i);
            if (slot.hasProperty("preset") && !(bool)slot.getProperty("preset_factory", false))
                if (const auto found = presetNames.find(slot.getProperty("preset").toString()); found != presetNames.end())
                    slot.setProperty("preset", found->second, nullptr);
        }
        // The song and the custom font are paths on the exporter's computer:
        // a bank from somewhere else never says which files this one opens.
        tree.removeChild(tree.getChildWithName("Session"), nullptr);
        tree.removeProperty("custom_font_path", nullptr);
        const auto original = juce::File::createLegalFileName(tree.getProperty("name").toString());
        const auto name = uniqueName(original.isNotEmpty() ? original : "Imported template", [&](const juce::String& n)
        {
            return n == TemplateManager::newcomerDemoName
                || templateDirectory.getChildFile(n + TemplateManager::fileExtension).existsAsFile();
        });
        tree.setProperty("name", name, nullptr);
        templateDirectory.createDirectory();
        if (auto out = tree.createXml();
            out == nullptr || !out->writeTo(templateDirectory.getChildFile(name + TemplateManager::fileExtension)))
            continue;
        count.renamed += name != original ? 1 : 0;
        ++count.templates;
    }
    return count;
}
}

bool TemplateManager::exportBank(const juce::File& file) const
{
    // Both products' libraries, each under its own name, so an import (in
    // either product) puts every look where it does something.
    juce::XmlElement root("LyricVSTBank");
    root.setAttribute("version", bankVersion);
    for (const bool audioLabEdition : { false, true })
    {
        const auto library = PresetManager::getLibraryDirectory(audioLabEdition);
        auto* product = root.createNewChildElement("Product");
        product->setAttribute("name", Edition::productNameOf(audioLabEdition));
        auto* presetList = product->createNewChildElement("Presets");
        auto presetFiles = library.getChildFile("Presets").findChildFiles(juce::File::findFiles, false, "*.xml");
        presetFiles.sort();
        for (const auto& presetFile : presetFiles)
            if (auto xml = juce::XmlDocument::parse(presetFile); xml != nullptr && xml->hasTagName("VisualPreset"))
                presetList->addChildElement(xml.release());
        auto* templateList = product->createNewChildElement("Templates");
        auto templateFiles = library.getChildFile("Templates").findChildFiles(juce::File::findFiles, false,
                                                                                juce::String("*") + fileExtension);
        templateFiles.sort();
        for (const auto& templateFile : templateFiles)
            if (auto xml = juce::XmlDocument::parse(templateFile); xml != nullptr && xml->hasTagName("LyricVSTTemplate"))
            {
                xml->setAttribute("name", templateFile.getFileNameWithoutExtension());
                // The song and the custom font are paths on this computer
                // (with its user name): a shared bank carries the looks only.
                while (auto* session = xml->getChildByName("Session")) xml->removeChildElement(session, true);
                xml->removeAttribute("custom_font_path");
                templateList->addChildElement(xml.release());
            }
    }

    juce::MemoryOutputStream text;
    root.writeTo(text);
    file.deleteFile();
    juce::FileOutputStream out(file);
    if (out.failedToOpen()) return false;
    out.write(bankMagic, bankMagicLength);
    out.writeInt(bankVersion);
    {
        juce::GZIPCompressorOutputStream compressed(out, 9);
        compressed.write(text.getData(), text.getDataSize());
        compressed.flush();
    }
    out.flush();
    return out.getStatus().wasOk();
}

juce::String TemplateManager::importBank(const juce::File& file)
{
    juce::FileInputStream in(file);
    if (in.failedToOpen()) return "Could not open that preset bank";
    char magic[bankMagicLength] {};
    if (in.read(magic, bankMagicLength) != bankMagicLength || std::memcmp(magic, bankMagic, bankMagicLength) != 0)
        return "That file is not a preset bank";
    if (in.readInt() > bankVersion) return juce::String("That preset bank needs a newer ") + Edition::productName;
    // A bank comes from someone else. A few kilobytes of it can unpack to
    // gigabytes, so only as much is unpacked as a real bank could hold
    // (thousands of looks are a few megabytes).
    juce::GZIPDecompressorInputStream decompressed(&in, false);
    juce::MemoryOutputStream text;
    if (text.writeFromInputStream(decompressed, maximumBankBytes + 1) > maximumBankBytes)
        return "That preset bank is too large to be a bank of looks";
    const auto xml = juce::XmlDocument::parse(text.toString());
    if (xml == nullptr || !xml->hasTagName("LyricVSTBank")) return "That preset bank is damaged";

    // Sort the bank by product: [0] Lyric Video Maker, [1] Audio Playground.
    BankContents contents[2];
    const auto take = [](const juce::XmlElement& parent, const char* list, const char* tag, std::vector<const juce::XmlElement*>& into)
    {
        if (const auto* elements = parent.getChildByName(list))
            for (const auto* element : elements->getChildIterator())
                if (element->hasTagName(tag)) into.push_back(element);
    };
    if (xml->getChildByName("Product") != nullptr)
    {
        for (const auto* product : xml->getChildWithTagNameIterator("Product"))
            for (const bool audioLabEdition : { false, true })
                if (const auto name = product->getStringAttribute("name"); name == Edition::productNameOf(audioLabEdition)
                                                                   || name == Edition::formerProductNameOf(audioLabEdition))
                {
                    take(*product, "Presets", "VisualPreset", contents[audioLabEdition].presets);
                    take(*product, "Templates", "LyricVSTTemplate", contents[audioLabEdition].templates);
                }
    }
    else
    {
        // An older bank (one product's library, unnamed): tell by the looks.
        BankContents all;
        take(*xml, "Presets", "VisualPreset", all.presets);
        take(*xml, "Templates", "LyricVSTTemplate", all.templates);
        std::map<juce::String, bool> bankPresets;
        for (const auto* preset : all.presets)
        {
            const bool audioLabEdition = presetIsAudioLab(*preset);
            bankPresets[preset->getStringAttribute("name")] = audioLabEdition;
            contents[audioLabEdition].presets.push_back(preset);
        }
        for (const auto* tree : all.templates)
            contents[templateIsAudioLab(*tree, bankPresets)].templates.push_back(tree);
    }

    const auto mine = importInto(Edition::audioLab, contents[Edition::audioLab]);
    const auto theirs = importInto(!Edition::audioLab, contents[!Edition::audioLab]);
    presets.loadPresets();

    const auto summary = [](const ImportCount& count)
    {
        return counted(count.presets, "preset") + " and " + counted(count.templates, "template");
    };
    juce::String message = "Imported " + summary(mine);
    if (theirs.presets + theirs.templates > 0)
        message << " for " << Edition::productName << ", and " << summary(theirs) << " for "
                << Edition::productNameOf(!Edition::audioLab);
    if (const int renamed = mine.renamed + theirs.renamed; renamed > 0)
        message << " (" << renamed << " renamed to avoid clashes)";
    return message;
}
