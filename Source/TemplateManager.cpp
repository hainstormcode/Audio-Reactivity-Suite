#include "TemplateManager.h"
#include "PluginProcessor.h"
#include "AppEngine.h"

namespace
{
constexpr const char* bankMagic = "LYRICVSTBANK";
constexpr int bankMagicLength = 12;
constexpr int bankVersion = 1;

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
    // The Newcomer Demo is lyricVST's (lyric looks and demo lyrics).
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
    for (const auto& preset : presets.getPresets())
        if (preset.name == wanted)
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
    return { "Welcome to lyricVST", "Your words, your look", "Paste lyrics into Script",
             "Tap Down Arrow on every line", "Blend between snapshots", "Now make it yours" };
}

bool TemplateManager::exportBank(const juce::File& file) const
{
    juce::XmlElement root("LyricVSTBank");
    root.setAttribute("version", bankVersion);
    auto* presetList = root.createNewChildElement("Presets");
    for (const auto& preset : presets.getPresets())
        if (!preset.isFactory)
            presetList->addChildElement(PresetManager::toXml(preset).release());
    auto* templateList = root.createNewChildElement("Templates");
    for (const auto& entry : getTemplates())
        if (!entry.isFactory)
            if (auto tree = findTemplate(entry.name); tree.isValid())
            {
                // The song is a path on this computer (with its user name): a
                // shared bank carries the looks only.
                tree.removeChild(tree.getChildWithName("Session"), nullptr);
                templateList->addChildElement(tree.createXml().release());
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
        return "That file is not a lyricVST preset bank";
    if (in.readInt() > bankVersion) return "That preset bank needs a newer lyricVST";
    juce::GZIPDecompressorInputStream decompressed(&in, false);
    const auto xml = juce::XmlDocument::parse(decompressed.readEntireStreamAsString());
    if (xml == nullptr || !xml->hasTagName("LyricVSTBank")) return "That preset bank is damaged";

    int presetCount = 0, templateCount = 0, renamed = 0;
    std::map<juce::String, juce::String> presetNames; // Bank name -> library name.
    if (const auto* list = xml->getChildByName("Presets"))
        for (const auto* element : list->getChildIterator())
        {
            auto preset = PresetManager::fromXml(*element);
            const auto original = preset.name;
            const VisualPreset* existing = nullptr;
            for (const auto& p : presets.getPresets())
                if (p.name == original) existing = &p;
            if (existing != nullptr && !existing->isFactory
                && PresetManager::toXml(*existing)->isEquivalentTo(PresetManager::toXml(preset).get(), false))
            {
                presetNames[original] = original; // Already in the library.
                continue;
            }
            preset.name = uniqueName(original, [this](const juce::String& n)
            {
                for (const auto& p : presets.getPresets()) if (p.name == n) return true;
                return false;
            });
            renamed += preset.name != original ? 1 : 0;
            presetNames[original] = preset.name;
            presets.savePreset(preset);
            ++presetCount;
        }

    auto directory = getTemplateDirectory();
    directory.createDirectory();
    if (const auto* list = xml->getChildByName("Templates"))
        for (const auto* element : list->getChildIterator())
        {
            auto tree = juce::ValueTree::fromXml(*element);
            if (!tree.hasType("LyricVSTTemplate")) continue;
            // Keep user-preset references pointing at the imported copies.
            auto blendState = tree.getChildWithName("PresetBlend");
            for (int i = 0; i < blendState.getNumChildren(); ++i)
            {
                auto slot = blendState.getChild(i);
                if (slot.hasProperty("preset") && !(bool)slot.getProperty("preset_factory", false))
                    if (const auto found = presetNames.find(slot.getProperty("preset").toString()); found != presetNames.end())
                        slot.setProperty("preset", found->second, nullptr);
            }
            const auto original = juce::File::createLegalFileName(tree.getProperty("name").toString());
            const auto name = uniqueName(original.isNotEmpty() ? original : "Imported template", [&](const juce::String& n)
            {
                return n == newcomerDemoName || directory.getChildFile(n + fileExtension).existsAsFile();
            });
            renamed += name != original ? 1 : 0;
            tree.setProperty("name", name, nullptr);
            if (auto out = tree.createXml(); out != nullptr && out->writeTo(directory.getChildFile(name + fileExtension)))
                ++templateCount;
        }
    juce::String message = "Imported " + juce::String(presetCount) + " preset" + (presetCount == 1 ? "" : "s")
                         + " and " + juce::String(templateCount) + " template" + (templateCount == 1 ? "" : "s");
    if (renamed > 0) message << " (" << renamed << " renamed to avoid clashes)";
    return message;
}
