#include "LookLibrary.h"
#include "LookModifiers.h"
#include "PresetManager.h"

namespace LookLibrary
{
namespace
{
float valueOf(const LookParams& look, const char* id)
{
    const auto* control = findControl(id);
    return control != nullptr ? control->get(look) : 0.0f;
}

bool pageActive(const LookParams& look, LookPage page)
{
    const auto& info = pageInfo(page);
    if (info.bypassId != nullptr && valueOf(look, info.bypassId) >= 0.5f) return false;
    for (const auto& id : juce::StringArray::fromTokens(info.activeIds, ",", ""))
        if (id.isNotEmpty() && std::abs(valueOf(look, id.toRawUTF8())) > 0.005f) return true;
    return false;
}

// A factory stage look from "id=value" pairs.
StageLook stageLook(const char* name, LookStage stage, const char* note,
                    std::initializer_list<std::pair<const char*, float>> values)
{
    StageLook result;
    result.name = name;
    result.stage = stage;
    result.isFactory = true;
    result.note = note;
    for (const auto& [id, value] : values)
        result.values[id] = value;
    return result;
}

float beatTarget(const char* id) { return (float)LookModifiers::targetIndex(id); }
}

juce::StringArray tagsFor(const LookParams& look)
{
    juce::StringArray tags;
    const bool crt = valueOf(look, "byp_crt") < 0.5f;
    const bool retro = crt && (look.scanlines > 0.15f || look.warp > 0.2f || look.crtStatic > 0.1f);
    const bool paper = pageActive(look, LookPage::watercolor) && look.effects.inkAmount > 0.3f;
    const bool cut = pageActive(look, LookPage::cutPaper) && look.effects.cutAmount > 0.3f;
    const bool ransom = pageActive(look, LookPage::ransom) && look.effects.ranChaos > 0.3f;
    const bool decode = pageActive(look, LookPage::decode) && look.effects.decAmount > 0.3f;
    const bool prism = pageActive(look, LookPage::prism) && look.effects.prismAmount > 0.15f;
    const bool glitch = ransom || decode || prism || (crt && (look.chromatic > 0.2f || look.noise > 0.12f))
                     || look.shake > 0.2f;
    const bool organic = (pageActive(look, LookPage::living) && look.effects.livAmount > 0.2f)
                      || (paper && look.effects.inkAmount > 0.5f) || look.lightLeak > 0.2f;
    if (retro) tags.add("Retro CRT");
    if (paper || cut) tags.add("Paper & ink");
    if (glitch) tags.add("Glitch");
    if (organic) tags.add("Organic");
    if (!retro && !glitch && !(crt && look.noise > 0.05f))
        tags.add("Clean");
    bool pulses = false;
    if (pageActive(look, LookPage::beat))
        for (const char* id : { "beat1_target", "beat2_target", "beat3_target", "beat4_target" })
            pulses = pulses || valueOf(look, id) >= 0.5f;
    const bool energetic = pulses || look.shake > 0.12f || look.sensitivity > 1.3f || look.glow > 0.9f
                        || (pageActive(look, LookPage::repetition) && look.effects.repAmount > 0.5f);
    tags.add(energetic ? "Energetic" : "Calm");
    return tags;
}

LookParams cleanBase()
{
    LookParams look;
    for (const auto& info : lookPages)
        for (const auto& id : juce::StringArray::fromTokens(info.activeIds, ",", ""))
            if (id.isNotEmpty() && !id.endsWith("_target")) set(look, id, 0.0f);
    look.scanlines = look.warp = look.chromatic = look.noise = look.crtStatic = look.filmGrain = 0.0f;
    look.glow = 0.15f;
    look.bloom = 0.1f;
    look.shadowBrightness = 0.2f;
    look.textSize = 120.0f;
    look.textBrightness = 1.0f;
    look.lineSpacing = 1.3f;
    look.sensitivity = 0.6f;
    return look;
}

void set(LookParams& look, const juce::String& id, float value)
{
    if (const auto* control = findControl(id))
        control->ref(look) = control->circular() ? value : juce::jlimit(control->minimum, control->maximum, value);
}

// --- Stage looks ------------------------------------------------------------------

bool stageCanBeSaved(LookStage stage) { return stage != LookStage::quick; }

const char* stageKey(LookStage stage)
{
    switch (stage)
    {
        case LookStage::quick: return "quick";
        case LookStage::words: return "words";
        case LookStage::colour: return "colour";
        case LookStage::medium: return "medium";
        case LookStage::artwork: return "artwork";
        case LookStage::light: return "light";
        case LookStage::lens: return "lens";
        case LookStage::scene: return "scene";
        case LookStage::movement: return "movement";
    }
    return "words";
}

StageLook capture(const LookParams& look, LookStage stage, const juce::String& name)
{
    StageLook result;
    result.name = name;
    result.stage = stage;
    for (const auto& control : lookControls)
        if (pageInfo(control.page).stage == stage)
            result.values[control.id] = control.get(look);
    return result;
}

void apply(LookParams& look, const StageLook& stageLook)
{
    for (const auto& [id, value] : stageLook.values)
        if (const auto* control = findControl(id); control != nullptr && pageInfo(control->page).stage == stageLook.stage)
            set(look, id, value);
}

std::vector<StageLook> factoryStageLooks()
{
    using S = LookStage;
    return {
        stageLook("Tight & heavy", S::words, "Big type, closed up, rows packed together.",
                  { { "text_size", 175.0f }, { "tracking", -1.5f }, { "line_spacing", 1.0f } }),
        stageLook("Airy", S::words, "Smaller type with open letter spacing and room between rows.",
                  { { "text_size", 96.0f }, { "tracking", 6.0f }, { "line_spacing", 1.6f } }),
        stageLook("Held notes", S::words, "Melisma stretches and smears the held word.",
                  { { "byp_mel", 0.0f }, { "mel_amount", 0.8f }, { "mel_ribbon", 0.5f }, { "mel_vibrato", 0.4f } }),
        stageLook("Split-flap", S::words, "Letters flip into place like a departures board.",
                  { { "byp_dec", 0.0f }, { "dec_amount", 1.0f }, { "dec_flap", 1.0f }, { "dec_time", 0.9f } }),
        stageLook("Ransom note", S::words, "Collage letters cut from different magazines.",
                  { { "byp_ran", 0.0f }, { "ran_chaos", 0.8f } }),
        stageLook("Growing vines", S::words, "Tendrils grow from the letters while the line holds.",
                  { { "byp_liv", 0.0f }, { "liv_amount", 0.8f }, { "liv_hue", 110.0f } }),

        stageLook("White on black", S::colour, "Plain white words on a black ground.",
                  { { "text_saturation", 0.0f }, { "foreground_value", 1.0f }, { "background_saturation", 0.0f },
                    { "background_value", 0.0f }, { "text_brightness", 1.0f } }),
        stageLook("Ink on paper", S::colour, "Near-black words on warm paper.",
                  { { "text_saturation", 0.0f }, { "foreground_value", 0.08f }, { "background_hue", 40.0f },
                    { "background_saturation", 0.08f }, { "background_value", 0.96f }, { "text_brightness", 1.0f } }),
        stageLook("Sunset", S::colour, "Warm orange words on deep violet.",
                  { { "text_hue", 28.0f }, { "text_saturation", 0.7f }, { "foreground_value", 1.0f },
                    { "background_hue", 280.0f }, { "background_saturation", 0.6f }, { "background_value", 0.18f } }),
        stageLook("Ocean", S::colour, "Pale aqua words on dark blue.",
                  { { "text_hue", 185.0f }, { "text_saturation", 0.3f }, { "foreground_value", 1.0f },
                    { "background_hue", 215.0f }, { "background_saturation", 0.8f }, { "background_value", 0.16f } }),
        stageLook("Mint print", S::colour, "Dark words on a light mint ground.",
                  { { "text_saturation", 0.2f }, { "text_hue", 160.0f }, { "foreground_value", 0.12f },
                    { "background_hue", 150.0f }, { "background_saturation", 0.25f }, { "background_value", 0.92f } }),

        stageLook("Light only", S::medium, "No paint and no paper: light on glass.",
                  { { "ink_amount", 0.0f }, { "cut_amount", 0.0f } }),
        stageLook("Watercolor wash", S::medium, "Wet paint soaking into paper, with two-tone blooms.",
                  { { "byp_ink", 0.0f }, { "ink_amount", 1.0f }, { "ink_bleed", 0.55f }, { "ink_separation", 0.6f } }),
        stageLook("Paper cutouts", S::medium, "Posed paper letters with stop-motion arrivals.",
                  { { "byp_cut", 0.0f }, { "cut_amount", 1.0f }, { "ink_amount", 0.0f } }),
        stageLook("Painted paper", S::medium, "Cutouts sitting on a watercolor painting of themselves.",
                  { { "byp_cut", 0.0f }, { "byp_ink", 0.0f }, { "cut_amount", 1.0f }, { "ink_amount", 0.6f } }),

        stageLook("Circle scope", S::artwork, "A round oscilloscope behind the words.",
                  { { "byp_viz", 0.0f }, { "sc_amount", 0.8f }, { "sc_circle", 1.0f }, { "sc_size", 0.7f } }),
        stageLook("Waveform floor", S::artwork, "The song's waveform scrolling along the bottom.",
                  { { "byp_viz", 0.0f }, { "wf_amount", 0.7f }, { "wf_y", 0.75f }, { "wf_height", 0.35f } }),
        stageLook("Loudness dial", S::artwork, "A dial of the song's loudness, turning hot past your target.",
                  { { "byp_dial", 0.0f }, { "lu_amount", 0.8f } }),
        stageLook("Side meters", S::artwork, "Stereo peak meters at the frame's edges, lightening the background.",
                  { { "byp_meter", 0.0f }, { "vm_amount", 0.8f }, { "vm_style", 2.0f } }),
        stageLook("Spectrum rainbow", S::artwork, "A smooth spectrum along the bottom with colour bars inside.",
                  { { "byp_spec", 0.0f }, { "sp_amount", 0.8f }, { "sp_smooth", 0.7f }, { "sp_bars", 1.0f } }),
        stageLook("No artwork", S::artwork, "Removes every visualization.",
                  { { "sc_amount", 0.0f }, { "wf_amount", 0.0f }, { "lu_amount", 0.0f }, { "vm_amount", 0.0f },
                    { "vu_amount", 0.0f }, { "sp_amount", 0.0f }, { "st_amount", 0.0f } }),

        stageLook("No light", S::light, "Flat letters: no glow, bloom or shadow.",
                  { { "glow", 0.0f }, { "bloom", 0.0f }, { "shadow_brightness", 0.0f } }),
        stageLook("Soft halo", S::light, "A gentle glow with a wider bloom.",
                  { { "glow", 0.5f }, { "bloom", 0.35f }, { "shadow_brightness", 0.2f } }),
        stageLook("Neon", S::light, "Hot glow and a strong bloom.",
                  { { "glow", 1.4f }, { "bloom", 0.6f }, { "shadow_brightness", 0.0f } }),
        stageLook("Drop shadow", S::light, "Crisp letters casting a clear shadow.",
                  { { "glow", 0.05f }, { "bloom", 0.0f }, { "shadow_brightness", 0.7f }, { "shadow_offset_x", 6.0f },
                    { "shadow_offset_y", 8.0f }, { "shadow_blur", 6.0f } }),

        stageLook("Clean glass", S::lens, "No screen texture, split or echo.",
                  { { "scanlines", 0.0f }, { "warp", 0.0f }, { "chromatic", 0.0f }, { "noise", 0.0f }, { "crt_static", 0.0f },
                    { "film_grain", 0.0f }, { "prism_amount", 0.0f }, { "echo_amount", 0.0f } }),
        stageLook("Worn VHS", S::lens, "Scanlines, colour bleed, noise and a little static.",
                  { { "byp_crt", 0.0f }, { "scanlines", 0.45f }, { "warp", 0.25f }, { "chromatic", 0.3f }, { "noise", 0.12f },
                    { "crt_static", 0.2f }, { "film_grain", 0.06f } }),
        stageLook("Arcade tube", S::lens, "A deeply curved, sharply scanned screen.",
                  { { "byp_crt", 0.0f }, { "scanlines", 0.6f }, { "warp", 0.7f }, { "chromatic", 0.08f }, { "crt_static", 0.1f } }),
        stageLook("Film", S::lens, "Grain and the faintest colour fringe.",
                  { { "byp_crt", 0.0f }, { "scanlines", 0.0f }, { "warp", 0.0f }, { "chromatic", 0.03f }, { "film_grain", 0.08f } }),
        stageLook("Double vision", S::lens, "Offset echoes and a prism split.",
                  { { "byp_prism", 0.0f }, { "echo_amount", 0.35f }, { "echo_spread", 0.3f }, { "prism_amount", 0.12f } }),

        stageLook("Cinema", S::scene, "Letterbox, vignette and a filmic grade.",
                  { { "letterbox_amount", 0.12f }, { "vignette_amount", 0.6f }, { "grade_contrast", 1.1f },
                    { "grade_saturation", 0.8f } }),
        stageLook("Dream haze", S::scene, "Warm light leak over a soft gradient.",
                  { { "light_leak", 0.45f }, { "light_leak_hue", 30.0f }, { "gradient_amount", 0.4f },
                    { "grade_warmth", 0.2f } }),
        stageLook("Night drive", S::scene, "Cool blue gradient with a dark vignette.",
                  { { "gradient_amount", 0.7f }, { "gradient_hue", 230.0f }, { "gradient_angle", 120.0f },
                    { "vignette_amount", 0.5f }, { "grade_warmth", -0.2f } }),
        stageLook("Handheld", S::scene, "A slightly tilted, gently shaking camera.",
                  { { "shake", 0.15f }, { "camera_rotation", 2.0f }, { "camera_zoom", 1.1f } }),

        stageLook("Still", S::movement, "Barely reacts to the music; no beat pulses.",
                  { { "sensitivity", 0.3f }, { "beat1_target", 0.0f }, { "beat2_target", 0.0f }, { "beat3_target", 0.0f },
                    { "beat4_target", 0.0f } }),
        stageLook("Pulse on the beat", S::movement, "Size punches on every beat.",
                  { { "byp_beat", 0.0f }, { "beat_amount", 1.0f }, { "beat1_target", beatTarget("text_size") },
                    { "beat1_source", 0.0f }, { "beat1_depth", 0.06f }, { "beat1_rate", 3.0f } }),
        stageLook("Bass breathes", S::movement, "Glow rises and falls with the bass.",
                  { { "byp_beat", 0.0f }, { "beat_amount", 1.0f }, { "beat1_target", beatTarget("glow") },
                    { "beat1_source", 1.0f }, { "beat1_depth", 0.25f } }),
        stageLook("Chorus evolves", S::movement, "Each return of a line comes back bigger and in a new colour.",
                  { { "byp_rep", 0.0f }, { "rep_amount", 0.8f }, { "rep_hue", 30.0f } }),
    };
}

juce::File stageDirectory()
{
    return PresetManager::getLibraryDirectory().getChildFile("Stages");
}

std::vector<StageLook> loadStageLooks()
{
    auto result = factoryStageLooks();
    for (const auto& file : stageDirectory().findChildFiles(juce::File::findFiles, false, "*.xml"))
    {
        const auto xml = juce::XmlDocument::parse(file);
        if (xml == nullptr || !xml->hasTagName("StageLook")) continue;
        StageLook look;
        look.name = xml->getStringAttribute("name", file.getFileNameWithoutExtension());
        const auto key = xml->getStringAttribute("stage");
        bool known = false;
        for (const auto& info : lookStages)
            if (key == stageKey(info.stage)) { look.stage = info.stage; known = true; }
        if (!known) continue;
        for (const auto& control : lookControls)
            if (pageInfo(control.page).stage == look.stage && xml->hasAttribute(control.id))
                look.values[control.id] = (float)xml->getDoubleAttribute(control.id);
        result.push_back(std::move(look));
    }
    return result;
}

bool saveStageLook(const StageLook& stageLook)
{
    auto directory = stageDirectory();
    if (!directory.createDirectory()) return false;
    juce::XmlElement xml("StageLook");
    xml.setAttribute("name", stageLook.name);
    xml.setAttribute("stage", stageKey(stageLook.stage));
    for (const auto& [id, value] : stageLook.values)
        xml.setAttribute(id, (double)value);
    return xml.writeTo(directory.getChildFile(juce::File::createLegalFileName(stageLook.name) + ".xml"));
}

bool deleteStageLook(const juce::String& name)
{
    const auto file = stageDirectory().getChildFile(juce::File::createLegalFileName(name) + ".xml");
    return file.existsAsFile() && file.deleteFile();
}

// --- Recipes ------------------------------------------------------------------------

const std::vector<Recipe>& recipes()
{
    static const std::vector<Recipe> list = []
    {
        std::vector<Recipe> result;
        const auto recipe = [&result](const char* name, const char* note,
                                      std::initializer_list<std::pair<const char*, float>> values)
        {
            Recipe r { name, note, cleanBase() };
            for (const auto& [id, value] : values)
                set(r.look, id, value);
            result.push_back(std::move(r));
        };
        const float size = beatTarget("text_size"), glow = beatTarget("glow"), zoom = beatTarget("camera_zoom");
        recipe("Neon graffiti",
               "Ransom cuts the words into collage letters, the CRT films them on a curved tube, Glow sets them alight "
               "and Beat choreography punches Size on every beat.",
               { { "ran_chaos", 0.75f }, { "text_hue", 305.0f }, { "text_saturation", 0.75f }, { "glow", 0.9f },
                 { "bloom", 0.4f }, { "scanlines", 0.35f }, { "warp", 0.25f }, { "chromatic", 0.15f },
                 { "beat1_target", size }, { "beat1_depth", 0.05f }, { "beat1_rate", 3.0f } });
        recipe("Wet ink diary",
               "Watercolor paints each line onto warm paper; Melisma smears held words into ribbons of paint, and a "
               "faint light leak warms the page.",
               { { "ink_amount", 1.0f }, { "ink_bleed", 0.6f }, { "ink_separation", 0.55f }, { "text_hue", 218.0f },
                 { "text_saturation", 0.75f }, { "foreground_value", 0.3f }, { "background_hue", 40.0f },
                 { "background_saturation", 0.07f }, { "background_value", 0.96f }, { "glow", 0.0f }, { "bloom", 0.0f },
                 { "mel_amount", 0.6f }, { "mel_ribbon", 0.45f }, { "light_leak", 0.15f } });
        recipe("Paper theatre",
               "Cut-Paper poses the letters as stop-motion cutouts; Watercolor underneath paints a copy of them on the "
               "page, and the vignette frames the stage.",
               { { "cut_amount", 1.0f }, { "cut_tumble", 0.5f }, { "cut_grain", 0.5f }, { "ink_amount", 0.6f },
                 { "foreground_value", 0.07f }, { "background_hue", 38.0f }, { "background_saturation", 0.12f },
                 { "background_value", 0.95f }, { "vignette_amount", 0.4f }, { "glow", 0.0f }, { "bloom", 0.0f },
                 { "text_size", 140.0f } });
        recipe("Terminal decode",
               "Decode resolves each line through random symbols, like a terminal; green phosphor text, scanlines and "
               "curvature complete the old monitor.",
               { { "dec_amount", 1.0f }, { "dec_symbols", 0.7f }, { "dec_time", 1.0f }, { "text_hue", 125.0f },
                 { "text_saturation", 0.8f }, { "glow", 0.6f }, { "bloom", 0.25f }, { "scanlines", 0.5f },
                 { "warp", 0.3f }, { "film_grain", 0.04f }, { "text_size", 100.0f } });
        recipe("Chorus bloom",
               "Repetition makes every return of a line bigger and shifts its hue; Living Letters grow vines while it "
               "holds, over a soft gradient.",
               { { "rep_amount", 1.0f }, { "rep_hue", 40.0f }, { "liv_amount", 0.7f }, { "liv_hue", 140.0f },
                 { "glow", 0.6f }, { "gradient_amount", 0.5f }, { "gradient_hue", 260.0f } });
        recipe("Late-night broadcast",
               "CRT static and an echo of the words drift over a letterboxed, desaturated picture; the camera sits a "
               "little close and never quite still.",
               { { "crt_static", 0.35f }, { "scanlines", 0.3f }, { "warp", 0.2f }, { "echo_amount", 0.25f },
                 { "echo_spread", 0.25f }, { "letterbox_amount", 0.12f }, { "grade_saturation", 0.6f },
                 { "camera_zoom", 1.15f }, { "shake", 0.1f } });
        recipe("Heartbeat",
               "Clean type that breathes with the song: Glow follows the bass, Zoom punches once a bar and drop markers "
               "flash the frame.",
               { { "text_size", 150.0f }, { "glow", 0.35f }, { "beat1_target", glow }, { "beat1_source", 1.0f },
                 { "beat1_depth", 0.25f }, { "beat2_target", zoom }, { "beat2_rate", 1.0f }, { "beat2_depth", 0.04f },
                 { "drop_amount", 1.0f } });
        recipe("Scope & song",
               "A circle oscilloscope draws the music behind the words and a waveform runs along the floor, both filmed "
               "through a lightly scanned screen.",
               { { "sc_amount", 0.8f }, { "sc_circle", 1.0f }, { "sc_size", 0.75f }, { "wf_amount", 0.5f },
                 { "wf_y", 0.8f }, { "scanlines", 0.3f }, { "glow", 0.5f } });
        return result;
    }();
    return list;
}
}
