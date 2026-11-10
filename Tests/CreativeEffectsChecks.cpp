#include "../Source/PluginProcessor.h"
#include "../Core/StartupDefaults.h"
#include "../Source/FrameRenderer.h"
#include "../Core/ColourGrade.h"
#include "../Core/Transitions.h"
#include "../Core/FontBrowser.h"
#include "../Core/FontLibrary.h"
#include "../Core/LookRenderer.h"
#include "../Source/LyricPreview.h"
#include "../Core/LyricText.h"
#include "../Core/PresetBlend.h"
#include "../Core/MaterialGlyphField.h"
#include "../Core/LookModifiers.h"
#include "../Core/LookAdvice.h"
#include "../Core/RenderCost.h"
#include "../Core/RenderKit.h"
#include "../Core/PaletteTools.h"
#include "../Core/FrameFormats.h"
#include "../Core/AudioVisual.h"
#include "../Core/Watercolor.h"
#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <string>

namespace
{
constexpr int frameWidth = 320;
constexpr int frameHeight = 180;
int failures = 0;

void require(bool condition, const std::string& description)
{
    if (!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

bool closeEnough(float actual, float expected)
{
    return std::isfinite(actual) && std::abs(actual - expected) < 0.0001f;
}

LookParams cleanParams()
{
    LookParams params;
    params.textSize = 180.0f;
    params.textBrightness = 0.68f;
    params.textHue = 24.0f;
    params.textSaturation = 0.78f;
    params.glow = 0.0f;
    params.bloom = 0.0f;
    params.scanlines = 0.0f;
    params.warp = 0.0f;
    params.noise = 0.0f;
    params.chromatic = 0.0f;
    params.shake = 0.0f;
    params.sensitivity = 0.0f;
    params.crtStatic = 0.0f;
    params.shadowBrightness = 0.0f;
    params.shadowBlur = 0.0f;
    params.filmGrain = 0.0f;
    params.lightLeak = 0.0f;
    params.colorTint = 0.0f;
    return params;
}

juce::Image render(const LookParams& params, bool useCache = false, int threads = 1)
{
    juce::Image image(juce::Image::ARGB, frameWidth, frameHeight, true);
    juce::Graphics graphics(image);
    FrameRenderer::render(graphics, frameWidth, frameHeight, 1.25,
                                    "LYRIC", params, 0.0f, 0.0f, 0.0f,
                                    1.0f, threads, useCache);
    return image;
}

int differentPixels(const juce::Image& first, const juce::Image& second)
{
    if (first.getBounds() != second.getBounds())
        return frameWidth * frameHeight;
    int different = 0;
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            if (first.getPixelAt(x, y) != second.getPixelAt(x, y))
                ++different;
    return different;
}

bool isBlack(juce::Colour colour)
{
    return colour.getRed() == 0 && colour.getGreen() == 0 && colour.getBlue() == 0;
}

void checkNeutralDefaults()
{
    const CreativeEffects defaults;
    std::set<std::string> ids;
    const LookParams look;
    for (const auto& control : lookControls)
    {
        const std::string id = control.id;
        require(ids.insert(id).second, "unique control ID: " + id);
        require((control.field == nullptr) != (control.effect == nullptr), "control has one home: " + id);
        require(closeEnough(control.get(look), control.defaultValue),
                "struct and registry defaults agree: " + id);
        require(control.defaultValue >= control.minimum
                    && control.defaultValue <= control.maximum,
                "default is inside its parameter range: " + id);
        require(control.unit != ControlUnit::choice || control.choices != nullptr, "menu has labels: " + id);
    }
    // Every page's bypass and activity ids are real controls, and the
    // registry is grouped by page in stack order.
    for (const auto& page : lookPages)
    {
        if (page.bypassId != nullptr)
            require(findControl(page.bypassId) != nullptr, std::string("bypass exists: ") + page.bypassId);
        for (const auto& id : LookAdvice::activeIdsOf(page))
            require(findControl(id) != nullptr, "activity control exists: " + id.toStdString());
    }
    for (size_t i = 1; i < lookControls.size(); ++i)
        require((int)lookControls[i].page >= (int)lookControls[i - 1].page,
                std::string("controls are in stack order: ") + lookControls[i].id);
    require(defaults.gradeExposure == 0.0f && defaults.gradeContrast == 1.0f
                && defaults.gradeSaturation == 1.0f && defaults.gradeWarmth == 0.0f,
            "grading defaults are neutral");
    require(defaults.prismAmount == 0.0f && defaults.echoAmount == 0.0f
                && defaults.gradientAmount == 0.0f && defaults.vignetteAmount == 0.0f
                && defaults.letterboxAmount == 0.0f,
            "creative additions are disabled by default");

    const auto baseline = cleanParams();
    auto secondaryOnly = baseline;
    secondaryOnly.effects.prismAngle = 147.0f;
    secondaryOnly.effects.echoSpread = 0.91f;
    secondaryOnly.effects.gradientHue = 16.0f;
    secondaryOnly.effects.gradientAngle = 191.0f;
    secondaryOnly.effects.inkAbsorb = 2.2f;
    secondaryOnly.effects.inkBleed = 1.0f;
    secondaryOnly.effects.inkHue = 44.0f;
    secondaryOnly.effects.inkPaper = 1.0f;
    require(differentPixels(render(baseline), render(secondaryOnly)) == 0,
            "secondary controls are neutral while their amount is zero");
}

void checkVisibleEffects()
{
    const auto baseline = cleanParams();
    const auto original = render(baseline);

    struct EffectCase
    {
        const char* name;
        float CreativeEffects::* member;
        float value;
    };
    constexpr std::array<EffectCase, 9> primaryEffects {{
        { "exposure", &CreativeEffects::gradeExposure, 0.8f },
        { "contrast", &CreativeEffects::gradeContrast, 1.5f },
        { "saturation", &CreativeEffects::gradeSaturation, 0.0f },
        { "warmth", &CreativeEffects::gradeWarmth, 0.7f },
        { "colour split", &CreativeEffects::prismAmount, 0.65f },
        { "offset echo", &CreativeEffects::echoAmount, 0.7f },
        { "gradient", &CreativeEffects::gradientAmount, 0.7f },
        { "vignette", &CreativeEffects::vignetteAmount, 0.75f },
        { "letterbox", &CreativeEffects::letterboxAmount, 0.12f }
    }};
    for (const auto& effect : primaryEffects)
    {
        // Letterbox bars are the background colour, so give it a visible
        // backdrop to cover.
        auto reference = baseline;
        if (effect.member == &CreativeEffects::letterboxAmount)
            reference.effects.gradientAmount = 0.7f;
        auto changed = reference;
        changed.effects.*(effect.member) = effect.value;
        require(differentPixels(render(reference), render(changed)) > 8,
                std::string("visible primary effect: ") + effect.name);
    }

    auto first = baseline;
    first.effects.prismAmount = 0.7f;
    auto second = first;
    second.effects.prismAngle = 90.0f;
    require(differentPixels(render(first), render(second)) > 8,
            "split direction changes active colour separation");

    first = baseline;
    first.effects.echoAmount = 0.7f;
    second = first;
    second.effects.echoSpread = 0.85f;
    require(differentPixels(render(first), render(second)) > 8,
            "echo spread changes active spatial duplicates");

    first = baseline;
    first.effects.gradientAmount = 0.7f;
    second = first;
    second.effects.gradientHue = 30.0f;
    require(differentPixels(render(first), render(second)) > 8,
            "gradient hue changes active backdrop colour");
    second = first;
    second.effects.gradientAngle = 150.0f;
    require(differentPixels(render(first), render(second)) > 8,
            "gradient direction changes active backdrop orientation");

    auto monochrome = baseline;
    monochrome.effects.gradeSaturation = 0.0f;
    const auto gray = render(monochrome);
    bool everyPixelIsGray = true;
    bool originalHasColour = false;
    for (int y = 0; y < frameHeight; ++y)
        for (int x = 0; x < frameWidth; ++x)
        {
            const auto pixel = gray.getPixelAt(x, y);
            everyPixelIsGray &= pixel.getRed() == pixel.getGreen()
                            && pixel.getGreen() == pixel.getBlue();
            const auto source = original.getPixelAt(x, y);
            originalHasColour |= source.getRed() != source.getGreen()
                              || source.getGreen() != source.getBlue();
        }
    require(originalHasColour, "grayscale test begins with a coloured frame");
    require(everyPixelIsGray, "zero saturation produces equal RGB channels everywhere");

    auto letterboxed = baseline;
    letterboxed.effects.letterboxAmount = 0.12f;
    const auto framed = render(letterboxed);
    const int barHeight = juce::roundToInt(frameHeight * letterboxed.effects.letterboxAmount);
    bool barsAreBlack = true;
    bool interiorIsVisible = false;
    for (int y = 0; y < frameHeight; ++y)
        for (int x = 0; x < frameWidth; ++x)
            if (y < barHeight || y >= frameHeight - barHeight)
                barsAreBlack &= isBlack(framed.getPixelAt(x, y));
            else
                interiorIsVisible |= !isBlack(framed.getPixelAt(x, y));
    require(barsAreBlack, "letterbox is black across the full top and bottom edges");
    require(interiorIsVisible, "letterbox preserves visible image between its bars");
}

void checkMaterialCompatibility()
{
    // At 100% Watercolor or Cut-Paper replaces the CRT surface, but every
    // letter effect, Living Letters and the visualizations still show up.
    AudioVisualFeed feed;
    feed.prepare(48000.0);
    std::vector<float> tone(48000 * 2);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.4f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * (double)i / 48000.0);
    feed.process(tone.data(), tone.data(), (int)tone.size());
    LyricRenderContext cue;
    cue.timed = true;
    cue.cueIndex = 2;
    cue.elapsed = 1.6;
    cue.timelineTime = 11.6;
    cue.duration = 3.0;
    cue.audio = feed.snapshot();
    const auto frame = [&](const LookParams& p, double elapsed)
    {
        auto context = cue;
        context.elapsed = elapsed;
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 10.0 + elapsed, "hold the night", p,
                                         0.3f, 0.3f, 0.3f, 1.0f, 2, false, context);
        return image;
    };
    for (const bool paper : { false, true })
    {
        auto material = cleanParams();
        (paper ? material.effects.cutAmount : material.effects.inkAmount) = 1.0f;
        const std::string name = paper ? "Cut-Paper" : "Watercolor";
        const auto plain = frame(material, 1.6);
        const std::array<std::pair<const char*, float CreativeEffects::*>, 6> effects {{
            { "Melisma", &CreativeEffects::melAmount }, { "Decode", &CreativeEffects::decAmount },
            { "Ransom", &CreativeEffects::ranChaos }, { "Living Letters", &CreativeEffects::livAmount },
            { "Oscilloscope", &CreativeEffects::scAmount }, { "Colour split", &CreativeEffects::prismAmount } }};
        for (const auto& [effectName, member] : effects)
        {
            auto look = material;
            look.effects.*member = 1.0f;
            if (member == &CreativeEffects::decAmount) look.effects.decTime = 3.0f; // Still resolving.
            if (member == &CreativeEffects::melAmount) look.effects.melOnset = 0.1f;
            // Melisma waits until the last word is reached (late in the line).
            const double at = member == &CreativeEffects::melAmount ? 2.6 : 1.6;
            require(differentPixels(at == 1.6 ? plain : frame(material, at), frame(look, at)) > 40,
                    name + " at 100% shows " + effectName);
        }
        // Vines grow from where this material puts the letters: they change
        // as they grow and never appear before the lyric has arrived.
        auto living = material;
        living.effects.livAmount = 1.0f;
        require(differentPixels(frame(living, 0.8), frame(living, 1.8)) > 40,
                name + " vines grow while the line holds");
    }

    for (const bool paper : { false, true })
    {
        auto material = cleanParams();
        (paper ? material.effects.cutAmount : material.effects.inkAmount) = 1.0f;
        material.effects.backgroundValue = 0.95f; material.effects.foregroundValue = 0.1f;
        auto tinted = material;
        tinted.effects.gradientAmount = 0.8f;
        require(differentPixels(frame(material, 1.6), frame(tinted, 1.6)) > 1000,
                std::string(paper ? "Cut-Paper" : "Watercolor") + " paper takes the Atmosphere gradient");
    }

    // Both materials: the cutouts sit on a watercolor painting of themselves.
    auto both = cleanParams();
    both.effects.cutAmount = 1.0f;
    auto paperOnly = both;
    both.effects.inkAmount = 1.0f;
    require(differentPixels(frame(paperOnly, 1.6), frame(both, 1.6)) > 40,
            "Watercolor paints under Cut-Paper at 100%");
}

void checkNoTubeOutlineOnMaterials()
{
    // Blend from a watercolor look to a curved CRT look: part way, the paper
    // is partly faded and the tube partly curved. The paper must curve with
    // the tube, not show the tube's outline.
    auto paper = cleanParams();
    paper.effects.inkAmount = 1.0f;
    paper.effects.backgroundValue = 0.96f;
    paper.effects.foregroundValue = 0.3f;
    paper.effects.backgroundHue = 40.0f;
    paper.effects.backgroundSaturation = 0.065f;
    paper.effects.inkPaper = 1.0f;
    paper.effects.inkStain = 2.0f;
    auto tube = cleanParams();
    tube.warp = 0.36f;
    tube.scanlines = 0.62f;
    tube.bgScale = 1.54f;
    tube.effects.backgroundValue = 0.0f;
    tube.effects.foregroundValue = 1.0f;
    const auto look = PresetBlend::interpolate(paper, tube, 0.64f);
    const auto image = render(look);
    // Beyond the curve (the corner) the paper continues with its texture,
    // instead of being replaced by flat background (which drew the outline).
    const int patch = frameHeight / 16;
    double sum = 0.0, squares = 0.0;
    for (int y = 0; y < patch; ++y)
        for (int x = 0; x < patch; ++x)
        {
            const auto c = image.getPixelAt(x, y);
            const double v = (c.getRed() + c.getGreen() + c.getBlue()) / 3.0;
            sum += v;
            squares += v * v;
        }
    const double mean = sum / (patch * patch);
    const double spread = std::sqrt(juce::jmax(0.0, squares / (patch * patch) - mean * mean));
    require(spread > 0.05, "No tube outline on materials while Blend curves the tube: the paper continues past the curve ("
                              + std::to_string(spread) + ")");
}

void checkBlendOutOfMaterialsIsContinuous()
{
    // Blend nearly all the way out of a paper look into a textured CRT look must look
    // like the CRT look, not carry a doubled scanline/noise haze that
    // vanishes at 100%.
    auto paper = cleanParams();
    paper.effects.inkAmount = 1.0f;
    paper.effects.backgroundValue = 0.96f;
    paper.effects.foregroundValue = 0.3f;
    auto tube = cleanParams();
    tube.warp = 0.36f;
    tube.scanlines = 0.62f;
    tube.noise = 0.43f;
    tube.crtStatic = 0.39f;
    tube.effects.backgroundValue = 0.0f;
    tube.effects.foregroundValue = 1.0f;
    const auto mean = [](const juce::Image& image)
    {
        double total = 0.0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto c = image.getPixelAt(x, y);
                total += (c.getRed() + c.getGreen() + c.getBlue()) / 3.0;
            }
        return total / (image.getWidth() * image.getHeight());
    };
    // (Blend eases its ends, so this is what 99% on the slider renders.)
    const double almost = mean(render(PresetBlend::interpolate(paper, tube, 0.999f)));
    const double there = mean(render(tube));
    require(std::abs(almost - there) < 1.0, "Blend out of a paper look has no jump at the end ("
                                               + std::to_string(almost) + " vs " + std::to_string(there) + ")");
}

void checkMelismaTiming()
{
    // The held (last) word only stretches once the singer is estimated to
    // reach it: words arrive evenly, the last one taking the longest share.
    LyricRenderContext cue;
    cue.timed = true; cue.cueIndex = 1; cue.duration = 4.0;
    const auto frame = [&](const LookParams& p, double elapsed, const char* text = "we could hold the night")
    {
        auto context = cue;
        context.elapsed = elapsed; context.timelineTime = 10.0 + elapsed;
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 10.0 + elapsed, text, p,
                                         0.2f, 0.2f, 0.2f, 1.0f, 2, false, context);
        return image;
    };
    auto plain = cleanParams();
    plain.textSize = 90.0f;
    auto melisma = plain;
    melisma.effects.melAmount = 1.0f; melisma.effects.melOnset = 0.1f; melisma.effects.melVibrato = 0.0f;
    require(differentPixels(frame(plain, 1.2), frame(melisma, 1.2)) == 0,
            "Melisma does not stretch the last word before it is sung");
    // Letter by letter, ligatures ("fl") keep both of their letters.
    {
        // A dropped letter shows as missing ink ("fesh", "foor").
        const auto ink = [](const juce::Image& image)
        {
            double total = 0.0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                {
                    const auto c = image.getPixelAt(x, y);
                    total += juce::jmax(c.getRed(), c.getGreen(), c.getBlue());
                }
            return total;
        };
        const double written = ink(frame(plain, 1.2, "flesh on the floor"));
        const double lettered = ink(frame(melisma, 1.2, "flesh on the floor"));
        require(std::abs(lettered - written) < written * 0.02,
                "Melisma keeps both letters of a ligature (flesh, floor): ink " + std::to_string(lettered / written));
    }
    require(differentPixels(frame(plain, 3.6), frame(melisma, 3.6)) > 20,
            "Melisma stretches the last word once it is reached");
}

void checkBypass()
{
    // A bypassed effect renders as if it were off, while its settings stay.
    LyricRenderContext cue;
    cue.timed = true; cue.cueIndex = 1; cue.elapsed = 1.0; cue.timelineTime = 11.0; cue.duration = 3.0;
    const auto frame = [&](const LookParams& p)
    {
        juce::Image image(juce::Image::ARGB, 240, 135, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 240, 135, 11.0, "hold the night", p, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, cue);
        return image;
    };
    const auto base = cleanParams();
    struct Case { const char* name; void (*on)(LookParams&); float CreativeEffects::* bypass; };
    const Case cases[] {
        { "Watercolor", [](LookParams& p) { p.effects.inkAmount = 1.0f; }, &CreativeEffects::bypInk },
        { "Cut-Paper", [](LookParams& p) { p.effects.cutAmount = 1.0f; }, &CreativeEffects::bypCut },
        { "Ransom", [](LookParams& p) { p.effects.ranChaos = 1.0f; }, &CreativeEffects::bypRan },
        // (15 fonts a second: frame 330 of 30 fps is step 165, a bundled font, not the look's own Default Sans.)
        { "Font spam", [](LookParams& p) { p.effects.fspAmount = 1.0f; }, &CreativeEffects::bypFsp },
        { "CRT texture", [](LookParams& p) { p.scanlines = 0.8f; p.warp = 0.6f; }, &CreativeEffects::bypCrt },
        { "Prism & echo", [](LookParams& p) { p.effects.prismAmount = 0.6f; p.effects.echoAmount = 0.5f; }, &CreativeEffects::bypPrism },
    };
    for (const auto& c : cases)
    {
        auto on = base;
        c.on(on);
        auto bypassed = on;
        bypassed.effects.*(c.bypass) = 1.0f;
        require(differentPixels(frame(on), frame(base)) > 20, std::string(c.name) + " shows when on");
        require(differentPixels(frame(bypassed), frame(base)) == 0, std::string(c.name) + " is silent when bypassed");
    }
}

void checkBackgroundControls()
{
    // Background Rotation / Scale / Blur shape the backdrop: the lyric shadow
    // and the light leak. Without either, they have nothing to move.
    auto bare = cleanParams();
    const auto bareFrame = render(bare);
    const std::array<std::pair<const char*, float LookParams::*>, 3> controls {{
        { "rotation", &LookParams::bgRotation }, { "scale", &LookParams::bgScale }, { "blur", &LookParams::bgBlur } }};
    const std::array<float, 3> values { 40.0f, 1.6f, 0.8f };
    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto changed = bare;
        changed.*(controls[i].second) = values[i];
        require(differentPixels(bareFrame, render(changed)) == 0,
                std::string("background ") + controls[i].first + " is inert without shadow or light leak");
    }

    auto shadow = bare;
    shadow.shadowBrightness = 0.6f;
    shadow.shadowOffsetY = 12.0f;
    shadow.shadowBlur = 4.0f;
    auto leak = bare;
    leak.lightLeak = 0.8f;
    for (const auto* base : { &shadow, &leak })
    {
        const auto before = render(*base);
        for (size_t i = 0; i < controls.size(); ++i)
        {
            auto changed = *base;
            changed.*(controls[i].second) = values[i];
            require(differentPixels(before, render(changed)) > 8,
                    std::string("background ") + controls[i].first + " moves the "
                        + (base == &shadow ? "shadow" : "light leak"));
        }
    }
}

void checkDeterministicRendering()
{
    auto combined = cleanParams();
    combined.effects.gradeExposure = 0.35f;
    combined.effects.gradeContrast = 1.17f;
    combined.effects.gradeSaturation = 0.82f;
    combined.effects.gradeWarmth = -0.23f;
    combined.effects.prismAmount = 0.37f;
    combined.effects.prismAngle = 127.0f;
    combined.effects.echoAmount = 0.42f;
    combined.effects.echoSpread = 0.61f;
    combined.effects.gradientAmount = 0.28f;
    combined.effects.gradientHue = 187.0f;
    combined.effects.gradientAngle = 76.0f;
    combined.effects.vignetteAmount = 0.32f;
    combined.effects.letterboxAmount = 0.065f;

    const auto uncached = render(combined, false, 1);
    require(differentPixels(uncached, render(combined, true, 1)) == 0,
            "cached and uncached combined effects are pixel-identical");
    require(differentPixels(uncached, render(combined, true, 1)) == 0,
            "reused text cache preserves the combined result");
    require(differentPixels(uncached, render(combined, false, 2)) == 0,
            "one and two render threads are pixel-identical");
    require(differentPixels(uncached, render(combined, true, 2)) == 0,
            "cache and two-thread rendering preserve the combined result");

    // An already populated text cache must not freeze an effect adjustment.
    combined.effects.gradeExposure = -0.65f;
    require(differentPixels(render(combined, false, 1), render(combined, true, 2)) == 0,
            "effect edits remain correct after the text cache has been populated");
}

juce::Image renderPreview(const LookParams& params, float quality, bool reduceSize = true,
                          bool useCache = false, const juce::String& text = "test")
{
    constexpr int displayWidth = 640;
    constexpr int displayHeight = 360;
    const int width = juce::roundToInt(displayWidth * (reduceSize ? quality : 1.0f));
    const int height = juce::roundToInt(displayHeight * (reduceSize ? quality : 1.0f));
    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Graphics graphics(image);
    FrameRenderer::render(graphics, width, height, 1.25, text, params,
                                    0.0f, 0.0f, 0.0f, quality, 2, useCache);
    return image;
}

struct AddedLight
{
    double energy = 0.0;
    double x = 0.0, y = 0.0;
    double spreadX = 0.0, spreadY = 0.0;
};

AddedLight measureAddedLight(const juce::Image& withEffect, const juce::Image& withoutEffect)
{
    AddedLight result;
    double sumX = 0.0, sumY = 0.0, sumXX = 0.0, sumYY = 0.0;
    const int width = withEffect.getWidth(), height = withEffect.getHeight();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const double light = juce::jmax(0, static_cast<int>(withEffect.getPixelAt(x, y).getRed())
                - static_cast<int>(withoutEffect.getPixelAt(x, y).getRed()));
            const double px = (x + 0.5) * 640.0 / width;
            const double py = (y + 0.5) * 360.0 / height;
            result.energy += light;
            sumX += light * px;
            sumY += light * py;
            sumXX += light * px * px;
            sumYY += light * py * py;
        }
    if (result.energy > 0.0)
    {
        result.x = sumX / result.energy;
        result.y = sumY / result.energy;
        result.spreadX = std::sqrt(juce::jmax(0.0, sumXX / result.energy - result.x * result.x));
        result.spreadY = std::sqrt(juce::jmax(0.0, sumYY / result.energy - result.y * result.y));
    }
    result.energy /= width * height;
    return result;
}

void checkPreviewQualityConsistency()
{
    auto clean = cleanParams();
    clean.textSize = 220.0f;
    clean.textSaturation = 0.0f;
    clean.textBrightness = 0.5f;
    clean.warp = 0.86f;

    auto shadow = clean;
    shadow.shadowBrightness = 0.59f;
    shadow.shadowOffsetX = 16.0f;
    shadow.shadowOffsetY = 24.0f;
    const auto fullShadow = measureAddedLight(renderPreview(shadow, 1.0f), renderPreview(clean, 1.0f));
    require(fullShadow.energy > 0.01, "shadow regression has measurable added light");
    for (const float quality : { 0.75f, 0.5f, 0.25f, 0.2f })
    {
        const auto reduced = measureAddedLight(renderPreview(shadow, quality), renderPreview(clean, quality));
        require(std::abs(reduced.x - fullShadow.x) < 5.0 && std::abs(reduced.y - fullShadow.y) < 5.0,
                "shadow stays in the same position at preview quality " + std::to_string(quality)
                    + " (dx=" + std::to_string(reduced.x - fullShadow.x)
                    + ", dy=" + std::to_string(reduced.y - fullShadow.y) + ")");
    }

    // At a fixed raster size only the approximation budget changes. It must
    // never turn a deliberately soft shadow into a crisp duplicate of the text.
    shadow.shadowOffsetX = shadow.shadowOffsetY = 0.0f;
    shadow.shadowBlur = 20.0f;
    const auto fullSoftShadow = measureAddedLight(renderPreview(shadow, 1.0f, false),
                                                 renderPreview(clean, 1.0f, false));
    const auto previewSoftShadow = measureAddedLight(renderPreview(shadow, 0.5f, false),
                                                    renderPreview(clean, 0.5f, false));
    require(std::abs(previewSoftShadow.spreadY - fullSoftShadow.spreadY) < 4.0,
            "low preview quality preserves the soft shadow footprint");

    for (const bool bloom : { false, true })
    {
        auto effect = clean;
        if (bloom) effect.bloom = 0.9f;
        else effect.glow = 0.9f;
        const auto full = measureAddedLight(renderPreview(effect, 1.0f, false),
                                            renderPreview(clean, 1.0f, false));
        const auto reduced = measureAddedLight(renderPreview(effect, 0.25f, false),
                                               renderPreview(clean, 0.25f, false));
        require(std::abs(full.spreadY - reduced.spreadY) < 3.0,
                std::string(bloom ? "bloom" : "glow") + " keeps its radius at reduced preview quality");
    }

    // Quality participates in text-layer caching because pixel offsets are
    // scaled before the reduced preview is expanded to its display size.
    renderPreview(shadow, 1.0f, false, true);
    shadow.shadowOffsetY = 24.0f;
    renderPreview(shadow, 1.0f, false, true);
    require(differentPixels(renderPreview(shadow, 0.25f, false, true),
                            renderPreview(shadow, 0.25f, false, false)) == 0,
            "cached shadow updates correctly when only preview quality changes");
}

void checkParameterState()
{
    LyricVSTAudioProcessor processor;
    const auto initial = processor.getCurrentLook();
    LookParams expected = initial;
    int index = 0;
    int parameterIndex = 1; // Blend comes first.
    for (const auto& control : lookControls)
    {
        const std::string id = control.id;
        if (id == "text_size") ++parameterIndex; // The typeface sits just before Size.
        auto* parameter = processor.getAPVTS().getParameter(control.id);
        require(parameter != nullptr, "processor publishes control: " + id);
        require(closeEnough(control.get(initial), startupDefaultValue(control.id, control.defaultValue)),
                "processor default matches startup default: " + id);
        if (parameter == nullptr)
            continue;
        require(parameter->getParameterIndex() == parameterIndex++,
                "parameters follow the look stack order: " + id);

        // Distinct, interior fractional values catch swapped fields as well as
        // accidental integer truncation, clamping, and normalized/raw mixups.
        const float fraction = 0.17f + 0.6f * static_cast<float>(index++) / (lookControls.size() - 1);
        float raw = control.minimum + (control.maximum - control.minimum) * fraction;
        if (control.stepped()) raw = std::round(raw); // Menus, checkboxes, counts.
        control.ref(expected) = raw;
        parameter->setValueNotifyingHost(parameter->convertTo0to1(raw));
    }
    const auto changed = processor.getCurrentLook();
    for (const auto& control : lookControls)
        require(closeEnough(control.get(changed), control.get(expected)),
                std::string("parameter reaches renderer: ") + control.id);

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    require(state.getSize() > 0, "processor serializes the look");
    LyricVSTAudioProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto restoredLook = restored.getCurrentLook();
    for (const auto& control : lookControls)
    {
        const std::string id = control.id;
        require(closeEnough(control.get(restoredLook), control.get(expected)),
                "project state restores control: " + id);
        if (const auto* raw = restored.getAPVTS().getRawParameterValue(control.id))
            require(closeEnough(raw->load(), control.get(expected)),
                    "restored APVTS value matches renderer: " + id);
        else
            require(false, "restored control has a raw parameter: " + id);
    }

    // A project saved before a control existed loads it at its default.
    auto oldTree = processor.getAPVTS().copyState();
    for (const auto& control : lookControls)
        if (control.page == LookPage::quick)
            oldTree.removeChild(oldTree.getChildWithProperty("id", control.id), nullptr);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    auto oldXml = oldTree.createXml();
    juce::MemoryBlock older;
    juce::AudioProcessor::copyXmlToBinary(*oldXml, older);
    restored.setStateInformation(older.getData(), static_cast<int>(older.getSize()));
    for (const auto& control : lookControls)
        if (control.page == LookPage::quick)
            require(closeEnough(control.get(restored.getCurrentLook()), startupDefaultValue(control.id, control.defaultValue)),
                    std::string("older project loads a new control at its default: ") + control.id);
}

void checkScriptHelpers()
{
    std::vector<LyricEvent> events;
    for (const auto* line : { "we turn the static", "into something golden", "city lights", "fade away",
                              "we turn the static", "into something golden", "a new part here",
                              "we turn the static!", "into something golden", "goodbye" })
        events.push_back({ line, -1.0, 0.0, (int)events.size() });
    const auto sections = suggestSections(events);
    require(sections.size() == (int)events.size(), "a section per line");
    require(sections[0] == "Chorus" && sections[1] == "Chorus" && sections[2] == "Verse 1" && sections[4] == "Chorus"
                && sections[6] == "Bridge" && sections[7] == "Chorus" && sections[9] == "Outro",
            "repeated lines are the chorus, the rest verses, bridge and outro: " + sections.joinIntoString(",").toStdString());
    events.pop_back();
    std::vector<LyricEvent> noRepeats { { "one", -1.0, 0.0, 0 }, { "two", -1.0, 0.0, 1 } };
    require(suggestSections(noRepeats).isEmpty(), "nothing is suggested without repeats");

    require(balancedSplit("we turn the static into something golden") == 4, "split in the middle by length");
    require(balancedSplit("single") == 0, "one word cannot split");
    LyricEvent quick { "a line with far too many characters for its time", 10.0, 1.0, 0 };
    LyricEvent easy { "slow line", 10.0, 3.0, 0 };
    LyricEvent untimed { "untimed", -1.0, 0.0, 0 };
    require(isHardToRead(quick) && !isHardToRead(easy) && !isHardToRead(untimed), "reading speed warnings");

    LyricManager manager;
    manager.addEvent(-1, "we turn the static into something golden");
    manager.updateTiming(0, 10.0);
    manager.addEvent(0, "next");
    manager.updateTiming(1, 14.0);
    manager.setMarks(0, withWordMark({}, 5, 'h'));
    require(manager.splitLine(0, balancedSplit(manager.getEvents()[0].text)), "split a timed line");
    const auto& split = manager.getEvents();
    require(split.size() == 3 && split[0].text == "we turn the static" && split[1].text == "into something golden"
                && split[1].startTime > 10.0 && split[1].startTime < 14.0 && wordMark(split[1].marks, 1) == 'h',
            "a split shares its time by length and marks follow their words");
}

void checkPaletteToolsAndFormats()
{
    // Album art: mostly navy, an orange patch and a little white.
    juce::Image art(juce::Image::RGB, 100, 100, true);
    {
        juce::Graphics g(art);
        g.fillAll(juce::Colour(0xff14204a));
        g.setColour(juce::Colour(0xfff08a24));
        g.fillRect(10, 10, 45, 45);
        g.setColour(juce::Colours::white);
        g.fillRect(70, 70, 22, 22);
    }
    const auto fromArt = PaletteTools::fromImage(art);
    require(fromArt.backgroundValue < 0.4f && std::abs(fromArt.backgroundHue - 228.0f) < 20.0f,
            "the image's main colour becomes the background");
    require(fromArt.contrast() >= 4.5f, "a palette from an image keeps the words readable");
    for (int f = 0; f < FrameFormats::count; ++f)
    {
        const auto format = FrameFormats::fromIndex(f);
        const auto fitted = FrameFormats::fit({ 0, 0, 1000, 700 }, format);
        require(std::abs((double)fitted.getWidth() / fitted.getHeight() - FrameFormats::aspect(format)) < 0.02,
                std::string("the preview takes the frame's shape: ") + FrameFormats::shortName(format));
        for (const auto& size : FrameFormats::exportSizes(format))
            require(std::abs((double)size.width / size.height - FrameFormats::aspect(format)) < 0.01 && size.width % 2 == 0
                        && size.height % 2 == 0,
                    std::string("export sizes match the frame: ") + size.label);
    }

    // Vertical frames size type to their width, like a widescreen frame of that width.
    auto look = cleanParams();
    look.textSize = 120.0f;
    look.effects.autoWrap = 0.0f;
    const auto inkHeight = [&](int width, int height)
    {
        juce::Image image(juce::Image::ARGB, width, height, true);
        {
            juce::Graphics g(image);
            FrameRenderer::render(g, width, height, 1.25, "Hi", look, 0.0f, 0.0f, 0.0f, 1.0f, 1, false);
        }
        int top = height, bottom = -1;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (image.getPixelAt(x, y).getBrightness() > 0.5f) { top = juce::jmin(top, y); bottom = juce::jmax(bottom, y); }
        return bottom - top;
    };
    const int landscape = inkHeight(640, 360), portrait = inkHeight(360, 640);
    require(landscape > 10 && std::abs(portrait - landscape) <= juce::jmax(3, landscape / 10),
            "type in a vertical frame matches a widescreen frame of the same width");
}

void checkAutoWrapKeepsShortLines()
{
    // A short line or single word stays on one row: Auto wrap leaves it at the
    // size that was chosen, up to the control's maximum (the default line
    // spacing used to cap it below 400).
    for (const float size : { 120.0f, 400.0f })
    {
        auto look = cleanParams();
        look.effects.autoWrap = 1.0f;
        look.lineSpacing = 1.2f;
        look.textSize = size;
        const auto shown = LyricText::wrapToFrame("Hi", look, 1280, 720);
        require(shown == "Hi" && std::abs(look.textSize - size) < 1.0e-4f,
                "Auto wrap leaves a one-row line at its size: " + std::to_string(look.textSize));
    }
    // A long line still breaks onto rows and shrinks to fit the frame.
    auto look = cleanParams();
    look.effects.autoWrap = 1.0f;
    look.textSize = 200.0f;
    const auto wrapped = LyricText::wrapToFrame("we turn the static into something golden tonight", look, 1280, 720);
    require(wrapped.containsChar('\n') && look.textSize < 200.0f, "Auto wrap still wraps and fits a long line");
}

void checkPreviewFrameRate()
{
    // A light look at a small size renders in well under a frame: the preview
    // steps up from 15 to 60 frames a second, and asks for its inputs before
    // every frame.
    LyricPreview preview;
    preview.setSize(160, 90);
    preview.setVisible(true);
    preview.addToDesktop(0);
    preview.setParams(cleanParams());
    preview.setRenderScale(0.2f);
    preview.setLyricText("Hi");
    preview.setAnimationActive(true);
    int fed = 0;
    preview.onFrame = [&fed] { ++fed; };
    require(preview.getFrameRate() == 15, "the preview starts at 15 frames a second");
    for (int tick = 0; tick < 200 && preview.getFrameRate() < 60; ++tick)
    {
        preview.timerCallback();
        juce::Thread::sleep(10);
    }
    require(preview.getFrameRate() == 60, "a light look previews at 60 frames a second: " + std::to_string(preview.getFrameRate()));
    require(fed > 0, "the preview asks for fresh inputs before its frames");
    preview.removeFromDesktop();
}

// Curvature looks beyond the frame's edges (at 100% the frame fills only the
// middle two thirds of the screen): what it finds there must be more of the
// picture, not the edge column smeared sideways.
void checkCurvatureOverscan(const juce::String& galleryDirectory)
{
    // Several seconds of music-like audio: bursts of a chord, so the skyline
    // has towers and the aurora has light.
    AudioVisualFeed feed;
    feed.prepare(48000.0);
    std::vector<float> music(48000 * 24);
    for (size_t i = 0; i < music.size(); ++i)
    {
        const double time = (double)i / 48000.0;
        const double beat = std::fmod(time, 0.5) < 0.3 ? 1.0 : 0.25;
        music[i] = (float)(beat * (0.25 * std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * time)
                                   + 0.15 * std::sin(2.0 * juce::MathConstants<double>::pi * 880.0 * time)
                                   + 0.1 * std::sin(2.0 * juce::MathConstants<double>::pi * 3520.0 * time))
                           * (0.6 + 0.4 * std::sin(time * 0.9)));
    }
    feed.process(music.data(), music.data(), (int)music.size());
    LyricRenderContext context;
    context.audio = feed.snapshot();

    // A night city: skyline and aurora (both span the frame's width) behind
    // the lyric, at full curvature.
    auto look = cleanParams();
    look.warp = 1.0f;
    look.glow = 0.3f;
    look.textSize = 60.0f;
    look.effects.skAmount = 1.0f;
    look.effects.skHeight = 0.8f;
    look.effects.skSeconds = 20.0f;
    look.effects.auAmount = 0.8f;
    look.effects.auHeight = 1.0f;
    look.effects.auGlow = 1.0f;
    juce::Image image(juce::Image::ARGB, 960, 540, true);
    {
        juce::Graphics g(image);
        FrameRenderer::render(g, 960, 540, 3.0, "im finding trash and\nmy pride on this\nfloor", look, 0.5f, 0.4f, 0.3f, 1.0f, 4, false, context);
    }
    if (galleryDirectory.isNotEmpty())
    {
        const auto file = juce::File(galleryDirectory).getChildFile("curvature-night-city.png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(image, out);
        // Every other visualization at full curvature, for a look at their edges.
        {
            auto all = cleanParams();
            all.warp = 1.0f;
            all.glow = 0.3f;
            all.effects.wfAmount = 1.0f; all.effects.wfHeight = 1.0f; all.effects.wfY = 0.6f; all.effects.wfMirror = 1.0f;
            all.effects.scAmount = 1.0f; all.effects.scSize = 1.0f; all.effects.scY = -0.5f;
            all.effects.vmAmount = 1.0f; all.effects.vmLength = 1.0f;
            all.effects.spAmount = 1.0f;
            all.effects.luAmount = 1.0f;
            all.effects.stAmount = 1.0f;
            juce::Image picture(juce::Image::ARGB, 960, 540, true);
            {
                juce::Graphics g(picture);
                FrameRenderer::render(g, 960, 540, 3.0, "", all, 0.5f, 0.4f, 0.3f, 1.0f, 4, false, context);
            }
            const auto other = juce::File(galleryDirectory).getChildFile("curvature-visualizers.png");
            other.deleteFile();
            juce::FileOutputStream stream(other);
            juce::PNGImageFormat().writeImageToStream(picture, stream);
        }
        // What the wider layers cost, at Full HD.
        for (const float warp : { 0.0f, 1.0f })
        {
            look.warp = warp;
            double best = 1.0e9;
            for (int run = 0; run < 3; ++run)
            {
                juce::Image frame(juce::Image::ARGB, 1920, 1080, true);
                juce::Graphics g(frame);
                const double start = juce::Time::getMillisecondCounterHiRes();
                FrameRenderer::render(g, 1920, 1080, 3.0, "curvature", look, 0.5f, 0.4f, 0.3f, 1.0f, 0, false, context);
                best = juce::jmin(best, juce::Time::getMillisecondCounterHiRes() - start);
            }
            std::cout << "Curvature " << warp << ": " << best << " ms a Full HD frame";
            {
                RenderCost cost;
                RenderCost::sink() = &cost;
                juce::Image frame(juce::Image::ARGB, 1920, 1080, true);
                juce::Graphics g(frame);
                FrameRenderer::render(g, 1920, 1080, 3.0, "curvature", look, 0.5f, 0.4f, 0.3f, 1.0f, 0, false, context);
                RenderCost::sink() = nullptr;
                for (int i = 0; i < RenderCost::partCount; ++i)
                    std::cout << "  " << RenderCost::partName(i) << " " << cost.ms[(size_t)i];
            }
            std::cout << '\n';
        }
    }

    // A layer with extra columns gives the same picture inside the frame, the
    // extra picture just outside it, and nothing (not its last column) beyond.
    {
        RenderKit::FloatRgb plain, wide;
        plain.resize(8, 2);
        wide.resize(16, 2);
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 16; ++x)
            {
                if (x < 8) plain.r[(size_t)(y * 8 + x)] = (float)(x + 10);
                wide.r[(size_t)(y * 16 + x)] = (float)(x - 4 + 10);
            }
        wide.setOverscan(4);
        float a = 0.0f, b = 0.0f;
        for (const float u : { 0.0f, 0.3f, 0.77f, 1.0f })
        {
            plain.sampleBilinearR(u, 0.5f, a);
            wide.sampleBilinearR(u, 0.5f, b);
            require(std::abs(a - b) < 1.0e-3f, "an overscanned layer shows the same picture inside the frame");
        }
        wide.sampleBilinearR(-0.3f, 0.5f, b);
        require(std::abs(b - (10.0f - 0.3f * 7.0f)) < 1.0e-3f, "an overscanned layer has more picture past the frame's edge");
        plain.sampleBilinearR(-2.0f, 0.5f, a);
        wide.sampleBilinearR(-2.0f, 0.5f, b);
        require(std::abs(a - 10.0f) < 1.0e-3f && b == 0.0f, "past its extra columns an overscanned layer is empty, not smeared");
    }

    // The skyline and the aurora carry on past the frame's left and right
    // edges when asked to, and the skyline's towers under its bottom edge,
    // with their windows (not as the bottom row repeated: plain stripes).
    const auto litBeyond = [&](float overscan, float below)
    {
        constexpr int width = 320, height = 180, pad = 120;
        juce::Image canvas(juce::Image::ARGB, width + pad * 2, height + pad, true);
        {
            juce::Graphics g(canvas);
            g.fillAll(juce::Colours::black);
            g.setOrigin(pad, 0);
            AudioVisual::draw(g, width, height, look.effects, *context.audio, 1.0f, 3.0, AudioVisual::Layer::all, overscan, below);
        }
        std::array<int, 4> lit {}; // Left of the frame, right of it, under it, and rows under it that are not plain.
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < pad; ++x)
            {
                lit[0] += canvas.getPixelAt(x, y).getBrightness() > 0.03f;
                lit[1] += canvas.getPixelAt(width + pad + x, y).getBrightness() > 0.03f;
            }
        for (int y = height + 8; y < height + pad - 8; ++y)
        {
            bool differs = false;
            for (int x = pad; x < pad + width; ++x)
            {
                lit[2] += canvas.getPixelAt(x, y).getBrightness() > 0.03f;
                differs = differs || canvas.getPixelAt(x, y) != canvas.getPixelAt(x, y + 1);
            }
            lit[3] += differs;
        }
        return lit;
    };
    const auto none = litBeyond(0.0f, 0.0f), extended = litBeyond(120.0f, 120.0f);
    require(extended[0] > 2000 && extended[1] > 2000,
            "with overscan the skyline and aurora carry on past both edges: " + std::to_string(extended[0]) + ", " + std::to_string(extended[1]));
    require(none[2] == 0 && extended[2] > 2000 && extended[3] > 20,
            "with overscan the towers go on under the frame, with their windows: " + std::to_string(extended[2]) + " lit, "
                + std::to_string(extended[3]) + " rows with detail");
}

void checkGradeAndLut()
{
    // An inverting 2-point .cube, with comments and a title.
    juce::String error;
    const auto invert = ColourLut::parse("# invert\nTITLE \"invert\"\nLUT_3D_SIZE 2\n"
                                         "1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n", error);
    require(invert != nullptr && error.isEmpty(), "a 3D .cube parses");
    const auto mapped = invert->apply(0.25f, 0.5f, 1.0f);
    require(std::abs(mapped[0] - 0.75f) < 1.0e-4f && std::abs(mapped[1] - 0.5f) < 1.0e-4f && std::abs(mapped[2]) < 1.0e-4f,
            "a 3D LUT interpolates trilinearly");
    const auto curve = ColourLut::parse("LUT_1D_SIZE 3\n0 0 0\n0.25 0.25 0.25\n1 1 1\n", error);
    require(curve != nullptr && std::abs(curve->apply(0.5f, 0.5f, 0.5f)[0] - 0.25f) < 1.0e-4f, "a 1D .cube applies per channel");
    require(ColourLut::parse("LUT_3D_SIZE 2\n0 0 0\n", error) == nullptr && error.isNotEmpty(), "a short table is rejected");

    auto look = cleanParams();
    look.textBrightness = 1.0f;
    const auto plain = render(look);
    auto withLut = look;
    withLut.lut = invert;
    require(differentPixels(plain, render(withLut)) > 1000, "a loaded LUT changes the picture");
    withLut.effects.gradeLutAmount = 0.0f;
    require(differentPixels(plain, render(withLut)) == 0, "LUT strength 0 leaves the picture alone");
    for (auto member : { &CreativeEffects::gradeTint, &CreativeEffects::gradeShadows, &CreativeEffects::gradeMidtones,
                         &CreativeEffects::gradeHighlights, &CreativeEffects::gradeFade, &CreativeEffects::gradeShadowAmount,
                         &CreativeEffects::gradeHighlightAmount })
    {
        auto graded = look;
        graded.effects.*member = 0.8f;
        require(differentPixels(plain, render(graded)) > 100, "each grade control changes the picture");
    }
}

// What a damaged project, a file from somewhere else or a host can hand over:
// values that are not numbers, and files that are not what their path says.
void checkHostileInput()
{
    juce::String error;
    // A LUT whose numbers are not numbers is refused: its table is indexed
    // from them.
    for (const auto* text : { "LUT_1D_SIZE 2\nDOMAIN_MIN nan nan nan\n0 0 0\n1 1 1\n",
                              "LUT_1D_SIZE 2\nDOMAIN_MAX inf inf inf\n0 0 0\n1 1 1\n",
                              "LUT_1D_SIZE 2\nDOMAIN_MIN -inf 0 0\n0 0 0\n1 1 1\n",
                              "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1e999 1 1\n",
                              "LUT_1D_SIZE 2\n0 0 0\n1 inf 1\n" })
    {
        error.clear();
        require(ColourLut::parse(text, error) == nullptr && error.isNotEmpty(),
                std::string("a LUT with a value that is not a number is rejected: ") + text);
    }
    // A colour that is not a number reads inside the table.
    const auto curve = ColourLut::parse("LUT_1D_SIZE 3\n0 0 0\n0.25 0.25 0.25\n1 1 1\n", error);
    const auto cube = ColourLut::parse("LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n", error);
    require(curve != nullptr && cube != nullptr, "the test LUTs parse");
    const float nan = std::numeric_limits<float>::quiet_NaN(), infinity = std::numeric_limits<float>::infinity();
    if (curve != nullptr && cube != nullptr)
        for (const auto* lut : { curve.get(), cube.get() })
            for (const float bad : { nan, infinity, -infinity })
            {
                const auto out = lut->apply(bad, 0.5f, bad);
                require(std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]),
                        "a colour that is not a number reads inside the LUT");
            }

    // A project names its font and its LUT by path. A file there that is far
    // larger than either is not read into memory (here 300 MB, sparse).
    const auto huge = juce::File::createTempFile(".cube");
    {
        juce::FileOutputStream out(huge);
        out.setPosition((juce::int64)300 * 1024 * 1024);
        out.writeByte(0);
    }
    require(huge.getSize() > ColourLut::maximumFileBytes, "the oversized test file was made");
    error.clear();
    require(ColourLut::load(huge, error) == nullptr && error.contains("too large"), "an oversized file is not read as a LUT");
    const auto font = LyricText::loadCustomFont(huge);
    require(font != nullptr && font->typeface == nullptr, "an oversized file is not read as a font");
    huge.deleteFile();

    // Levels, times and positions that are not numbers draw the frame that
    // zeros draw, instead of positions computed from NaN.
    auto params = cleanParams();
    params.glow = 0.4f;
    params.warp = 0.3f;
    params.effects.scAmount = 1.0f;
    const auto frame = [&](float level, double time, double beat, double elapsed)
    {
        LyricRenderContext context;
        context.timed = true;
        context.elapsed = elapsed;
        context.timelineTime = time;
        context.duration = elapsed;
        context.previousDuration = elapsed;
        context.beat = beat;
        context.beatValid = true;
        context.sinceDrop = std::isfinite(elapsed) ? -1.0 : elapsed;
        context.audio = AudioVisual::demoFrame();
        juce::Image image(juce::Image::ARGB, frameWidth, frameHeight, true);
        juce::Graphics graphics(image);
        FrameRenderer::render(graphics, frameWidth, frameHeight, time, "LYRIC", params, level, level, level,
                              std::isfinite(level) ? 1.0f : level, 2, false, context);
        return image;
    };
    // (The beat is not known when it is not a number: as with no beat at all.)
    LyricRenderContext zeros;
    zeros.timed = true;
    zeros.audio = AudioVisual::demoFrame();
    juce::Image expected(juce::Image::ARGB, frameWidth, frameHeight, true);
    {
        juce::Graphics graphics(expected);
        FrameRenderer::render(graphics, frameWidth, frameHeight, 0.0, "LYRIC", params, 0.0f, 0.0f, 0.0f, 1.0f, 2, false, zeros);
    }
    const double nanTime = std::numeric_limits<double>::quiet_NaN(), endless = std::numeric_limits<double>::infinity();
    require(differentPixels(frame(nan, nanTime, nanTime, nanTime), expected) == 0, "NaN levels and times draw the frame of zeros");
    require(differentPixels(frame(infinity, endless, -endless, endless), expected) == 0,
            "infinite levels and times draw the frame of zeros");

    // The render workers stop with the last thing that renders (a plug-in
    // instance) and start again for the next: the same frame either side.
    const auto before = render(params, false, 4);
    {
        const RenderKit::RowThreadPool::User first;
        const RenderKit::RowThreadPool::User second;
        require(differentPixels(render(params, false, 4), before) == 0, "rendering with the workers held");
    }
    require(differentPixels(render(params, false, 4), before) == 0, "the render workers start again after they were stopped");
    {
        const RenderKit::RowThreadPool::User again;
        require(differentPixels(render(params, false, 4), before) == 0, "and stop and start any number of times");
    }
    require(differentPixels(render(params, false, 4), before) == 0, "the render workers start again a second time");

    // A script from a damaged project: times that are not numbers are no
    // times, and a Blend key is a Blend position.
    LyricManager script;
    juce::ValueTree state(LyricManager::StateId);
    const auto add = [&](const char* type, std::initializer_list<std::pair<const char*, juce::var>> properties)
    {
        juce::ValueTree child(type);
        for (const auto& [name, value] : properties) child.setProperty(name, value, nullptr);
        state.appendChild(child, nullptr);
    };
    add("LyricEvent", { { "text", "one" }, { "startTime", "nan" }, { "duration", "inf" } });
    add("LyricEvent", { { "text", "two" } });
    add("LyricEvent", { { "text", "three" }, { "startTime", 2.5 }, { "duration", 1.0 } });
    add("Drop", { { "time", "inf" }, { "kind", 1 } });
    add("BlendKey", { { "time", "nan" }, { "blend", "nan" } });
    add("BlendKey", { { "time", 4.0 }, { "blend", 7.0 } });
    // Times beyond any song: brought within one (the timeline draws at them).
    add("LyricEvent", { { "text", "far" }, { "startTime", 1.0e308 }, { "duration", -1.0e9 } });
    add("LyricEvent", { { "text", "before" }, { "startTime", -1.0e9 } });
    add("BlendKey", { { "time", -1.0e9 }, { "blend", 0.5 } });
    add("Drop", { { "time", 1.0e300 }, { "kind", 0 } });
    script.state = state;
    script.syncFromState();
    const auto& events = script.getEvents();
    require(events.size() == 5 && events[0].startTime == -1.0 && events[0].duration == 0.0
                && events[1].startTime == -1.0 && events[2].startTime == 2.5,
            "script times that are not numbers are untimed lines");
    require(events[3].startTime == 1.0e6 && events[3].duration == 0.0 && events[4].startTime == -1.0,
            "a line's time beyond any song is brought within one; a negative one is untimed");
    for (const auto& key : script.getBlendLane())
        require(key.time >= 0.0 && key.time <= 1.0e6, ("a Blend key's time is within a song (" + juce::String(key.time) + ")").toStdString());
    for (const auto& drop : script.getDrops())
        require(drop.time >= 0.0 && drop.time <= 1.0e6, ("a drop's time is within a song (" + juce::String(drop.time) + ")").toStdString());
    require(script.getDrops().size() == 2 && std::isfinite(script.getDrops()[0].time), "a drop's time is a number");
    require(script.getBlendLane().size() == 3 && script.getBlendLane()[0].blend == 0.0f
                && std::isfinite(script.getBlendLane()[0].time) && script.getBlendLane()[1].blend == 1.0f,
            "Blend keys are Blend positions at times that are numbers");
}

// Watercolor's soak with a halo (Typography Glow and Bloom): the water and the
// halo round the letters come on gradually and spread out softly. They used
// to stop at the edge of the seep's narrow ring round each letter (a hard
// "bubble") until everything past it appeared at once.
void checkWatercolorSoakIsSoft()
{
    LookParams params;
    params.textSize = 183.0f;
    params.tracking = 50.0f;
    params.fontChoice = 1;
    params.glow = 0.6f;
    params.bloom = 0.4f;
    params.effects.inkAmount = 1.0f;
    params.effects.inkAbsorb = 1.5f;
    params.effects.inkBleed = 0.93f;
    params.effects.inkSeparation = 0.65f;
    const juce::String text = "oo Lord";
    constexpr int width = 1000, height = 500;
    const MaterialGlyphField field(text, params, WatercolorFrame::referenceWidth(width, height), {}, 512);
    float hardest = 0.0f, hardestAt = 0.0f;
    for (const float share : { 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.75f, 0.9f })
    {
        LyricRenderContext context;
        context.timed = true;
        context.cueIndex = 1;
        context.elapsed = share * params.effects.inkAbsorb;
        context.duration = 4.0;
        const WatercolorFrame ink(text, params, context, width, height, 0.4f, 0.2f, {});
        // Across the line of words, a field pixel at a time: outside the
        // letters, neighbouring points differ by a little.
        for (float v = 0.40f; v <= 0.60f; v += 0.02f)
        {
            float previous = -1.0f;
            for (float u = 0.02f; u < 0.98f; u += 1.0f / (float)field.width)
            {
                const float distance = field.sample(u, v);
                const auto colour = ink.sample(u, v, u, v);
                const float brightness = (colour[0] + colour[1] + colour[2]) / 3.0f;
                if (distance > 12.0f && distance < 150.0f && previous >= 0.0f
                    && std::abs(brightness - previous) > hardest)
                {
                    hardest = std::abs(brightness - previous);
                    hardestAt = share;
                }
                previous = distance > 12.0f ? brightness : -1.0f;
            }
        }
    }
    std::cout << "Watercolor soak: hardest step outside the letters " << hardest << " (at " << hardestAt << " of the absorb time)\n";
    require(hardest < 0.05f, "the soak's water and halo spread softly round the letters, with no hard edge");
}

// Watercolor and Cut-Paper paint the visualizations into their own layers.
// Seen through the tube's curvature, those carry on past the frame's edges
// as the CRT's do, instead of their edge columns being drawn out sideways
// into flat lines.
void checkMaterialsCurveAtEdges()
{
    constexpr int width = 500, height = 250;
    for (const bool paper : { false, true })
    {
        LookParams params;
        params.warp = 0.45f;
        params.glow = params.bloom = 0.0f;
        (paper ? params.effects.cutAmount : params.effects.inkAmount) = 1.0f;
        params.effects.scAmount = 0.8f;
        params.effects.scSize = 1.0f;
        params.effects.wfAmount = 0.7f;
        params.effects.spAmount = 0.6f;
        LyricRenderContext context;
        context.audio = AudioVisual::demoFrame();
        juce::Image image(juce::Image::ARGB, width, height, true);
        {
            juce::Graphics g(image);
            FrameRenderer::render(g, width, height, 1.0, "", params, 0.4f, 0.3f, 0.2f, 1.0f, 2, false, context);
        }
        // A smear: bright pixels that repeat their neighbour, along the left
        // and right edges.
        int flat = 0, total = 0;
        for (int y = height * 3 / 10; y < height * 95 / 100; ++y)
            for (const int start : { 0, width - width / 25 - 1 })
                for (int x = start; x < start + width / 25; ++x)
                {
                    const float a = image.getPixelAt(x, y).getBrightness(), b = image.getPixelAt(x + 1, y).getBrightness();
                    ++total;
                    if (a > 0.16f && std::abs(a - b) <= 0.008f) ++flat;
                }
        const float share = (float)flat / (float)total;
        std::cout << (paper ? "Cut-Paper" : "Watercolor") << " edges under curvature: " << share << " smeared\n";
        require(share < 0.03f, std::string(paper ? "Cut-Paper" : "Watercolor")
                                   + "'s visualizations carry on past the curved frame's edges, not drawn out into lines");
    }
}

void checkRenderCost()
{
    auto look = cleanParams();
    look.effects.inkAmount = 1.0f;
    RenderCost cost;
    RenderCost::sink() = &cost;
    render(look);
    RenderCost::sink() = nullptr;
    require(cost.looks == 1 && cost.totalMs() > 0.0 && cost.ms[RenderCost::medium] > 0.0,
            "the render cost is measured by stage");
    RenderCost unmeasured;
    render(look);
    require(unmeasured.looks == 0, "renders are only measured when asked");
}

juce::Image renderInk(const LookParams& p, const LyricRenderContext& context = {},
                       int width = 640, int height = 360, int threads = 1,
                       float bass = 0.0f, float treble = 0.0f,
                       double wallTime = 1.25, const juce::String& text = "Ink bloom")
{
    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Graphics g(image);
    FrameRenderer::render(g, width, height, wallTime, text, p, bass, 0.0f, treble,
                                    (float)width / 640.0f, threads, true, context);
    return image;
}

void checkWatercolor(const juce::String& galleryDirectory)
{
    auto p = cleanParams();
    p.effects.inkAmount = 1.0f;
    p.textBrightness = 1.0f;
    p.sensitivity = 1.0f;
    p.effects.inkAudio = 1.0f;
    p.effects.backgroundValue = 1.0f;
    p.effects.foregroundValue = 0.25f;
    const auto dry = renderInk(p);
    require(dry.getPixelAt(5, 5).getBrightness() > 0.85f, "Watercolor provides a paper surface");
    require(differentPixels(dry, renderInk(p, {}, 640, 360, 3, 0, 0, 72.5)) == 0,
            "paper and untimed ink are stationary across wall time and render threads");

    LyricRenderContext cue;
    cue.timed = true;
    cue.cueIndex = 2;
    const auto blank = renderInk(p, cue);
    require(differentPixels(blank, dry) > 100, "a timed cue starts without the new word");
    require(differentPixels(blank, renderInk(p, {}, 640, 360, 1, 0, 0, 0, "")) == 0,
            "cue start contains only paper, not a ghost of the unrevealed text");
    {
        // Ink seeps into every letter from its own point, not in one sweep:
        // half way through the soak, the line's last letters already have ink.
        auto partway = cue;
        partway.elapsed = p.effects.inkAbsorb * 0.55;
        const auto seeping = renderInk(p, partway), settled = renderInk(p);
        int lastLetters = 0, inkAtEnd = 0;
        for (int y = 0; y < 360; ++y)
            for (int x = 400; x < 640; ++x)
            {
                const bool inked = settled.getPixelAt(x, y).getBrightness() < 0.6f;
                inkAtEnd += inked ? 1 : 0;
                lastLetters += inked && seeping.getPixelAt(x, y).getBrightness() < 0.6f ? 1 : 0;
            }
        require(inkAtEnd > 100 && lastLetters > inkAtEnd / 20 && lastLetters < inkAtEnd,
                "Watercolor seeps into the last letters before the line has finished soaking in ("
                    + std::to_string(lastLetters) + " of " + std::to_string(inkAtEnd) + ")");
        // One seed per piece of ink, inside it; ink reaches the far edge last.
        auto fieldLook = p;
        const MaterialGlyphField field("lo", fieldLook, 1244, {}, 48);
        const auto& seep = field.seep();
        require(seep.seeds.size() == 2, "one seep point per letter");
        for (const auto& seed : seep.seeds)
            require(field.sample(seed.x, seed.y) < 0.0f && field.seepAt(seed.x, seed.y) < 0.05f,
                    "seep points lie inside their letters and start there");
    }
    cue.elapsed = 0.3;
    const auto arrival = renderInk(p, cue);
    require(differentPixels(arrival, blank) > 100 && differentPixels(arrival, dry) > 100,
            "cue-relative ink arrival is distinct from both clear paper and settled type");
    require(differentPixels(arrival, renderInk(p, cue, 640, 360, 3, 0, 0, 999.0)) == 0,
            "seeking/parallel export reproduces the exact ink frame without frame history");
    auto soakedCue = cue;
    soakedCue.elapsed = p.effects.inkAbsorb;
    auto crisp = p;
    crisp.effects.inkBleed = 0.0f;
    const auto earlyWash = measureAddedLight(renderInk(crisp, soakedCue), renderInk(p, soakedCue));
    soakedCue.elapsed = 4.0;
    const auto lateWash = measureAddedLight(renderInk(crisp, soakedCue), renderInk(p, soakedCue));
    require(lateWash.spreadY > earlyWash.spreadY + 0.3,
            "watercolor wash spreads outward as the cue soaks instead of shrinking to a crisp outline");
    auto changed = p;
    changed.effects.inkDirection = 180.0f;
    require(differentPixels(arrival, renderInk(changed, cue)) > 100, "arrival direction changes the reveal");
    changed = p;
    changed.effects.inkAbsorb = 2.5f;
    require(differentPixels(arrival, renderInk(changed, cue)) > 100, "absorb time changes cue-relative progress");

    cue.elapsed = 0.12;
    cue.duration = 0.15;
    require(differentPixels(blank, renderInk(p, cue)) > 100, "short cues still resolve into readable ink");
    cue.duration = 0.0;
    cue.elapsed = 0.3;
    cue.previousText = "a fading memory";
    const auto stained = renderInk(p, cue);
    auto noStain = p;
    noStain.effects.inkStain = 0.0f;
    require(differentPixels(stained, renderInk(noStain, cue)) > 100, "previous cue leaves a faint stain");
    cue.elapsed = 6.0;
    require(differentPixels(renderInk(p, cue), renderInk(noStain, cue)) == 0,
            "previous stain disappears after its hold time");

    for (auto member : { &CreativeEffects::inkBleed, &CreativeEffects::inkPaper,
                         &CreativeEffects::inkSeparation, &CreativeEffects::inkHue,
                         &CreativeEffects::inkAccentHue })
    {
        changed = p;
        changed.effects.*member = 0.0f;
        require(differentPixels(dry, renderInk(changed)) > 100,
                "each ink material control visibly changes its output");
    }
    require(differentPixels(dry, renderInk(p, {}, 640, 360, 1, 1, 0)) > 100,
            "bass expands wet pigment");
    require(differentPixels(dry, renderInk(p, {}, 640, 360, 1, 0, 1)) > 100,
            "treble roughens ink edges");
    changed = p;
    changed.effects.inkAudio = 0.0f;
    require(differentPixels(renderInk(changed), renderInk(changed, {}, 640, 360, 2, 1, 1)) == 0,
            "zero Audio bloom disables the ink's audio modulation");
    changed = p;
    changed.opacity = 0.0f;
    require(differentPixels(blank, renderInk(changed)) == 0, "opacity can hide ink without hiding the paper");

    const auto fullWeight = measureAddedLight(blank, dry);
    for (const float quality : { 0.5f, 0.25f, 0.2f })
    {
        const int w = juce::roundToInt(640 * quality), h = juce::roundToInt(360 * quality);
        LyricRenderContext start; start.timed = true;
        const auto lowWeight = measureAddedLight(renderInk(p, start, w, h), renderInk(p, {}, w, h));
        require(std::abs(fullWeight.x - lowWeight.x) < 5.0
                    && std::abs(fullWeight.y - lowWeight.y) < 5.0,
                "ink stays centred at reduced preview quality");
        require(std::abs(fullWeight.spreadY - lowWeight.spreadY) < 3.0,
                "ink footprint stays consistent at reduced preview quality");
    }

    const std::vector<LyricEvent> events { { "one", 0.0, 0.0, 0 },
                                         { "one", 1.0, 0.0, 1 }, { "next", 1.2, 0.0, 2 } };
    auto first = LyricRenderContext::atTime(events, 0.3, 0);
    auto repeat = LyricRenderContext::atTime(events, 1.0, 1);
    require(first.timed && first.elapsed == 0.3 && first.duration == 1.0,
            "preview/export context contains cue-relative time and duration");
    require(repeat.cueIndex == 1 && repeat.elapsed == 0.0 && repeat.previousText == "one",
            "consecutive identical words start separate cue animations");
    require(!LyricRenderContext::atTime(events, -1.0, -1).timed,
            "before the first cue there is no timed arrival");
    require(!LyricRenderContext::atTime({ { "untimed", -1.0, 0.0, 0 } }, 1.0, 0).timed,
            "untimed text is fully settled");

    if (galleryDirectory.isNotEmpty())
    {
        const juce::File directory(galleryDirectory);
        directory.createDirectory();
        const auto save = [&](const char* name, const juce::Image& image)
        {
            auto stream = directory.getChildFile(name).createOutputStream();
            require(stream != nullptr, "create ink review image");
            if (stream)
            {
                stream->setPosition(0); stream->truncate();
                require(juce::PNGImageFormat().writeImageToStream(image, *stream), "write ink review image");
            }
        };
        save("ink-settled.png", dry);
        save("ink-arriving.png", arrival);
        save("ink-stain.png", stained);
        save("ink-low-quality.png", renderInk(p, {}, 128, 72));
    }
}

void checkPaletteAndPaper(const juce::String& galleryDirectory)
{
    auto p = cleanParams();
    p.textHue = p.textSaturation = 0.0f;
    p.textBrightness = 1.0f;
    p.sensitivity = 1.0f;
    p.effects.inkPaper = p.effects.cutGrain = 0.0f;
    p.effects.cutAudio = 1.0f;
    LyricRenderContext cue;
    cue.timed = true; cue.cueIndex = 3; cue.elapsed = 0.32; cue.timelineTime = 4.32;

    const auto save = [&](const juce::String& name, const juce::Image& image)
    {
        if (galleryDirectory.isEmpty()) return;
        const juce::File directory(galleryDirectory);
        directory.createDirectory();
        auto stream = directory.getChildFile(name).createOutputStream();
        require(stream != nullptr, "create palette review image");
        if (stream)
        {
            stream->setPosition(0); stream->truncate();
            require(juce::PNGImageFormat().writeImageToStream(image, *stream), "write palette review image");
        }
    };

    // The RGB split shows red and blue fringes on a light background too,
    // not their complements (cyan and yellow).
    {
        auto dark = p;
        dark.chromatic = 0.8f;
        auto light = dark;
        light.effects.foregroundValue = 0.45f;
        light.effects.backgroundValue = 1.0f;
        const auto darkImage = renderInk(dark, cue), lightImage = renderInk(light, cue);
        int fringes = 0, keptHue = 0;
        for (int y = 0; y < darkImage.getHeight(); ++y)
            for (int x = 0; x < darkImage.getWidth(); ++x)
            {
                const auto a = darkImage.getPixelAt(x, y), b = lightImage.getPixelAt(x, y);
                const bool red = a.getRed() - juce::jmax(a.getGreen(), a.getBlue()) > 50;
                const bool blue = a.getBlue() - juce::jmax(a.getRed(), a.getGreen()) > 50;
                if (!red && !blue) continue;
                ++fringes;
                if (red ? b.getRed() > b.getGreen() + 10 && b.getRed() > b.getBlue() + 10
                        : b.getBlue() > b.getRed() + 10 && b.getBlue() > b.getGreen() + 10)
                    ++keptHue;
            }
        save("palette-split-light.png", lightImage);
        require(fringes > 50 && keptHue > fringes * 9 / 10, "RGB split fringes keep their hue on a light background ("
                                                                + std::to_string(keptHue) + "/" + std::to_string(fringes) + ")");
    }

    // Verify the whole pipeline in both directions, not just hard-coded black
    // or white end frames. Negative-space halos and material layers must invert
    // their contrast rather than disappear on a light background.
    for (int material = 0; material < 3; ++material)
        for (float blend : { 0.0f, 0.5f, 1.0f })
        {
            auto dark = p;
            dark.glow = 0.15f; dark.bloom = 0.06f; dark.scanlines = 0.5f;
            // (The RGB split keeps its fringe colours instead of inverting:
            // checked below.)
            dark.warp = 0.2f; dark.noise = 0.12f; dark.chromatic = 0.0f;
            dark.shadowBrightness = 0.25f; dark.filmGrain = 0.1f;
            dark.effects.echoAmount = 0.15f;
            dark.effects.gradientAmount = 0.1f; dark.lightLeak = 0.1f;
            dark.effects.vignetteAmount = 0.4f;
            if (material == 1) dark.effects.inkAmount = blend;
            if (material == 2) dark.effects.cutAmount = blend;
            // Paper glow is the exception: light paper lifts its cutouts
            // (a soft shadow) instead of glowing darker. Checked below.
            if (material == 2) dark.glow = dark.bloom = 0.0f;
            // The gradient tints light paper rather than inverting (checked
            // in checkMaterialCompatibility).
            if (material != 0) dark.effects.gradientAmount = 0.0f;
            auto light = dark;
            light.effects.foregroundValue = 0.0f;
            light.effects.backgroundValue = 1.0f;
            const auto darkImage = renderInk(dark, cue);
            const auto lightImage = renderInk(light, cue);
            int largestError = 0;
            for (int y = 0; y < darkImage.getHeight(); ++y)
                for (int x = 0; x < darkImage.getWidth(); ++x)
                {
                    const auto a = darkImage.getPixelAt(x, y), b = lightImage.getPixelAt(x, y);
                    largestError = juce::jmax(largestError, std::abs(a.getRed() + b.getRed() - 255),
                                             std::abs(a.getGreen() + b.getGreen() - 255),
                                             std::abs(a.getBlue() + b.getBlue() - 255));
                }
            require(largestError <= 2, "CRT/material effects preserve their contrast with an inverted palette ("
                                           + std::to_string(material) + ", " + std::to_string(blend) + ")");
            if (material == 2 && blend == 1.0f)
            {
                auto lifted = light;
                lifted.glow = 0.6f;
                require(differentPixels(lightImage, renderInk(lifted, cue)) > 50,
                        "Glow lifts cutouts off light paper");
            }
            if (blend == 1.0f)
            {
                save("palette-dark-" + juce::String(material) + ".png", darkImage);
                save("palette-light-" + juce::String(material) + ".png", lightImage);
            }
        }

    // Material amount may change the surface, never the base colour. Check
    // arbitrary chromatic colours as well as the required white-on-black case.
    for (float background : { 0.0f, 1.0f, 0.48f })
        for (float blend : { 0.0f, 0.25f, 0.75f, 1.0f })
            for (bool paper : { false, true })
            {
                auto material = p;
                material.effects.backgroundValue = background;
                material.effects.backgroundHue = 195.0f;
                material.effects.backgroundSaturation = background == 0.48f ? 0.6f : 0.0f;
                if (paper) material.effects.cutAmount = blend;
                else material.effects.inkAmount = blend;
                const auto noWords = renderInk(material, {}, 160, 90, 1, 0, 0, 0, "");
                const auto expected = juce::Colour::fromHSV(material.effects.backgroundHue / 360.0f,
                    material.effects.backgroundSaturation, background, 1.0f);
                const auto actual = noWords.getPixelAt(80, 45);
                require(std::abs(actual.getFloatRed() - expected.getFloatRed()) < 0.008f
                            && std::abs(actual.getFloatGreen() - expected.getFloatGreen()) < 0.008f
                            && std::abs(actual.getFloatBlue() - expected.getFloatBlue()) < 0.008f,
                        "material blends leave the chosen background colour intact");
            }

    p.effects.cutAmount = 1.0f;
    p.effects.foregroundValue = 0.0f;
    p.effects.backgroundValue = 1.0f;
    p.effects.cutGrain = 0.5f;
    const auto dry = renderInk(p, {}, 640, 360, 1, 0, 0, 1, "Cut paper stage");
    save("paper-settled.png", dry);
    const auto arriving = renderInk(p, cue, 640, 360, 1, 0, 0, 1, "Cut paper stage");
    save("paper-arriving.png", arriving);
    require(differentPixels(dry, arriving) > 100, "cut-paper cue arrival moves the words into position");
    require(differentPixels(arriving, renderInk(p, cue, 640, 360, 3, 0, 0, 999, "Cut paper stage")) == 0,
            "cut-paper seeking/export/thread count does not change the cue pose");
    // Pose length depends on how far each word travels (3 to 24 poses over
    // the arrival). 0.153 s and 0.159 s share a pose for every count.
    auto timing = p;
    timing.effects.cutArrival = 0.48f;
    timing.effects.cutPose = 1.0f;
    auto poseStart = cue, held = cue;
    poseStart.elapsed = 0.153; held.elapsed = 0.159;
    require(differentPixels(renderInk(timing, poseStart, 640, 360, 1, 0, 0, 1, "Cut paper stage"),
                            renderInk(timing, held, 640, 360, 1, 0, 0, 1, "Cut paper stage")) == 0,
            "cut-paper pose holds between stop-motion steps");
    for (auto member : { &CreativeEffects::cutRoughness, &CreativeEffects::cutLayers,
                         &CreativeEffects::cutPrint, &CreativeEffects::cutScatter, &CreativeEffects::cutGrain })
    {
        auto changed = p; changed.effects.*member = 0.0f;
        require(differentPixels(dry, renderInk(changed, {}, 640, 360, 1, 0, 0, 1, "Cut paper stage")) > 25,
                "each cut-paper surface/layout control changes the rendered stage");
    }
    for (auto member : { &CreativeEffects::cutArrival, &CreativeEffects::cutDirection,
                         &CreativeEffects::cutTumble, &CreativeEffects::cutPose })
    {
        auto changed = p;
        changed.effects.*member = member == &CreativeEffects::cutArrival ? 1.2f
                               : member == &CreativeEffects::cutPose ? 0.07f : 0.0f;
        require(differentPixels(arriving, renderInk(changed, cue, 640, 360, 1, 0, 0, 1, "Cut paper stage")) > 25,
                "each cut-paper motion control changes the timed arrival");
    }
    require(differentPixels(dry, renderInk(p, {}, 640, 360, 1, 1, 1, 1, "Cut paper stage")) > 100,
            "cut-paper audio nudge responds to the audio bands");
    auto silent = p; silent.effects.cutAudio = 0.0f;
    require(differentPixels(renderInk(silent), renderInk(silent, {}, 640, 360, 1, 1, 1)) == 0,
            "zero Audio nudge disables paper audio movement");

    auto clear = p; clear.opacity = 0;
    const auto fullWeight = measureAddedLight(renderInk(clear), renderInk(p));
    for (float quality : { 0.5f, 0.25f, 0.2f })
    {
        const int w = juce::roundToInt(640 * quality), h = juce::roundToInt(360 * quality);
        const auto lowWeight = measureAddedLight(renderInk(clear, {}, w, h), renderInk(p, {}, w, h));
        require(std::abs(fullWeight.x - lowWeight.x) < 5.0 && std::abs(fullWeight.y - lowWeight.y) < 5.0,
                "cut-paper layout remains fixed at low preview quality");
    }
    save("paper-low-quality.png", renderInk(p, {}, 128, 72));
    auto graded = p;
    graded.effects.backgroundHue = 125.0f; graded.effects.backgroundSaturation = 0.65f;
    graded.effects.vignetteAmount = 0.65f;
    graded.effects.gradeSaturation = 0;
    const auto gray = renderInk(graded);
    require(gray.getPixelAt(12, 12).getRed() == gray.getPixelAt(12, 12).getGreen(),
            "final grayscale grading also grades a coloured paper background/vignette");

    auto shortCue = cue; shortCue.duration = 0.12; shortCue.elapsed = 0.11;
    require(differentPixels(renderInk(clear), renderInk(p, shortCue)) > 100,
            "short one-word cues still show the cutout before the next cue");

    // The outgoing cue carries on in the arrival direction and is gone once
    // the incoming words settle.
    LyricRenderContext advancing;
    advancing.timed = true; advancing.cueIndex = 1; advancing.duration = 4.0;
    advancing.previousCueIndex = 0; advancing.previousDuration = 3.0;
    advancing.previousText = "Leaving words";
    auto fresh = advancing; fresh.previousText = {}; fresh.previousCueIndex = -1;
    advancing.elapsed = fresh.elapsed = 0.06;
    const auto leaving = renderInk(p, advancing, 640, 360, 1, 0, 0, 1, "Cut paper stage");
    save("paper-leaving.png", leaving);
    require(differentPixels(leaving, renderInk(p, fresh, 640, 360, 1, 0, 0, 1, "Cut paper stage")) > 100,
            "the previous cut-paper cue flies off while the next cue arrives");
    // ...and has left before the new words settle, so the two never pile up.
    advancing.elapsed = fresh.elapsed = 0.3;
    require(differentPixels(renderInk(p, advancing, 640, 360, 1, 0, 0, 1, "Cut paper stage"),
                            renderInk(p, fresh, 640, 360, 1, 0, 0, 1, "Cut paper stage")) == 0,
            "the previous cut-paper cue is gone before the next cue settles");
    advancing.elapsed = fresh.elapsed = 0.6;
    require(differentPixels(renderInk(p, advancing, 640, 360, 1, 0, 0, 1, "Cut paper stage"),
                            renderInk(p, fresh, 640, 360, 1, 0, 0, 1, "Cut paper stage")) == 0,
            "the previous cut-paper cue has left once the next cue settles");
}
}


// Each plugin instance renders with its own custom font, loaded once from
// the project's font path; stored snapshots use that font too, and undo of
// the font choice restores the previous one.
void checkCustomFontsPerInstance()
{
    const juce::File georgia("/System/Library/Fonts/Supplemental/Georgia.ttf");
    const juce::File impact("/System/Library/Fonts/Supplemental/Arial Black.ttf");
    if (!georgia.existsAsFile() || !impact.existsAsFile())
    {
        std::cout << "Skipped custom font checks: system font files not found\n";
        return;
    }
    LyricVSTAudioProcessor first, second;
    first.setCustomFontPath(georgia.getFullPathName());
    second.setCustomFontPath(impact.getFullPathName());
    auto a = first.getRawLook(), b = second.getRawLook();
    a.fontChoice = b.fontChoice = 6;
    a.textSize = b.textSize = 160.0f;
    const auto frame = [](const LookParams& p)
    {
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 1.0, "Custom type", p, 0, 0, 0, 1.0f, 1, true);
        return image;
    };
    require(a.customFont != nullptr && a.customFont->typeface != nullptr, "custom font file loads into its processor");
    require(differentPixels(frame(a), frame(b)) > 100, "two plugin instances keep their own custom fonts");
    auto plain = b; plain.customFont.reset(); // Falls back to built-in Georgia.
    require(differentPixels(frame(b), frame(plain)) > 100, "the custom font slot renders the loaded typeface");

    PresetBlendBank bank;
    bank.slots.resize(2);
    bank.activeSlot = 5; // Neither endpoint is the live look.
    bank.slots[0].look = bank.slots[1].look = a;
    bank.slots[0].look.customFont = bank.slots[1].look.customFont = nullptr;
    auto recipe = a;
    recipe.blendBank = std::make_shared<const PresetBlendBank>(bank);
    require(differentPixels(frame(recipe), frame(a)) == 0, "stored snapshots use the project's custom font");

    const auto* revision = first.getAPVTS().getParameter("content_revision");
    const float loaded = revision->getValue();
    first.setCustomFontPath(impact.getFullPathName());
    require(first.getCustomFont()->file == impact, "choosing a new font file reloads it");
    first.getAPVTS().getParameter("content_revision")->setValueNotifyingHost(loaded);
    first.applyPendingContentEdit();
    require(first.getCustomFont() != nullptr && first.getCustomFont()->file == georgia,
            "undoing a font choice restores the previous custom font");
}


// Effects combine automatically (no Style mix controls): Cut-Paper poses the
// CRT lyric in step with its paper, the CRT texture reaches the materials,
// and glow stains Watercolor. The retired controls change nothing.
void checkStyleCombiner()
{
    LyricVSTAudioProcessor processor;
    auto base = processor.getRawLook();
    base.textBrightness = 0.8f; base.textSize = 110.0f; base.glow = 0.6f;
    LyricRenderContext cue;
    cue.timed = true; cue.cueIndex = 2; cue.elapsed = 0.3; cue.timelineTime = 4.0; cue.duration = 3.0;
    const auto frame = [&](const LookParams& p)
    {
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 4.0, "turn it gold", p, 0.2f, 0.2f, 0.2f, 1.0f, 2, true, cue);
        return image;
    };
    const auto plain = frame(base);
    auto retired = base;
    retired.effects.layoutPose = 1.0f; retired.effects.signalOverMaterials = 1.0f;
    require(differentPixels(plain, frame(retired)) == 0, "retired Style mix controls change nothing");

    // A little Cut-Paper already moves the CRT lyric toward the paper poses.
    auto lightPaper = base; lightPaper.effects.cutAmount = 0.02f;
    auto noPaperCrt = base; noPaperCrt.effects.cutAmount = 0.0f;
    require(differentPixels(frame(noPaperCrt), frame(lightPaper)) > 100,
            "Cut-Paper poses the CRT lyric in step with its paper");
    require(differentPixels(frame(lightPaper), frame(lightPaper)) == 0, "posed CRT lyrics are deterministic");

    auto paper = base;
    paper.effects.cutAmount = 1.0f; paper.warp = 0.0f; paper.scanlines = 0.0f;
    paper.noise = 0.0f; paper.crtStatic = 0.0f;
    auto tube = paper; tube.warp = 0.8f; tube.scanlines = 0.8f;
    require(differentPixels(frame(paper), frame(tube)) > 200, "CRT texture shows on Cut-Paper");

    auto ink = base;
    ink.effects.inkAmount = 1.0f; ink.glow = 0.0f;
    ink.effects.backgroundValue = 1.0f; ink.effects.foregroundValue = 0.0f;
    auto glowing = ink; glowing.glow = 1.0f;
    require(differentPixels(frame(ink), frame(glowing)) > 200, "Glow stains Watercolor");
}


// Repetition awareness: the k-th return of a line changes it; ad-lib single
// words only count when enabled; the first occurrence is untouched.
void checkRepetition()
{
    std::vector<LyricEvent> events;
    for (const auto* line : { "hold on to me", "yeah", "the night is young", "Hold on, to me!", "yeah", "hold on to me" })
        events.push_back({ line, 2.0 * (double)events.size(), 2.0, (int)events.size() });
    const auto first = LyricRenderContext::atTime(events, 0.5, 0);
    const auto second = LyricRenderContext::atTime(events, 6.5, 3);
    const auto third = LyricRenderContext::atTime(events, 10.5, 5);
    const auto adLib = LyricRenderContext::atTime(events, 8.5, 4);
    require(first.repeatIndex == 0 && second.repeatIndex == 1 && third.repeatIndex == 2,
            "repeated lines are counted ignoring case and punctuation");
    require(adLib.repeatIndex == 1 && adLib.wordCount == 1, "single-word repeats are counted with their word count");

    LyricVSTAudioProcessor processor;
    auto base = processor.getRawLook();
    base.textBrightness = 0.8f; base.textSize = 90.0f;
    auto on = base;
    on.effects.repAmount = 1.0f; on.effects.repBuild = 2.0f;
    const auto frame = [&](const LookParams& p, const LyricRenderContext& c, const juce::String& text)
    {
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 1.0, text, p, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, c);
        return image;
    };
    require(differentPixels(frame(base, first, "hold on to me"), frame(on, first, "hold on to me")) == 0,
            "the first time a line is sung is unchanged");
    const auto intensified = frame(on, third, "hold on to me");
    require(differentPixels(frame(base, third, "hold on to me"), intensified) > 200, "a repeated line intensifies");
    auto degrade = on; degrade.effects.repDirection = -1.0f;
    require(differentPixels(frame(degrade, third, "hold on to me"), intensified) > 200, "negative direction degrades instead");
    require(differentPixels(frame(base, adLib, "yeah"), frame(on, adLib, "yeah")) == 0,
            "repeated single words are ignored by default");
    auto singles = on; singles.effects.repSingle = 1.0f;
    require(differentPixels(frame(base, adLib, "yeah"), frame(singles, adLib, "yeah")) > 50,
            "the Single words checkbox includes one-word repeats");
}


// Beat choreography: pulses follow the tempo grid, bind to any target, and
// never touch host parameters.
void checkBeatChoreography()
{
    require(LookModifiers::pulseEnvelope(0.0f, 0.1f, 0.5f) < 0.01f
                && LookModifiers::pulseEnvelope(0.06f, 0.1f, 0.5f) > 0.95f
                && LookModifiers::pulseEnvelope(0.99f, 0.1f, 0.5f) < 0.05f,
            "a pulse rises over its attack and falls back by the end of the step");
    require(std::abs(LookModifiers::stepBeats(3, false) - 1.0) < 1e-9 && std::abs(LookModifiers::stepBeats(2, false) - 2.0) < 1e-9
                && std::abs(LookModifiers::stepBeats(4, true) - 1.0 / 3.0) < 1e-9,
            "1/4 is every beat, 1/2 every other beat, 1/8 triplets three per beat");

    LyricVSTAudioProcessor processor;
    auto look = processor.getRawLook();
    int sizeTarget = -1;
    for (size_t i = 0; i < LookModifiers::targets().size(); ++i)
        if (LookModifiers::targets()[i].id == "text_size") sizeTarget = (int)i;
    require(sizeTarget > 0, "Text size is a beat target");
    look.effects.beat1Target = (float)sizeTarget;
    look.effects.beat1Depth = 0.5f;
    LyricRenderContext context;
    context.beatValid = true;
    const auto sizeAt = [&](double beat)
    {
        auto p = look;
        context.beat = beat;
        LookModifiers::apply(p, context);
        return p.textSize;
    };
    const float base = look.textSize;
    require(std::abs(sizeAt(0.0) - base) < 0.5f && sizeAt(1.03) > base + 100.0f && sizeAt(1.95) < base + 20.0f,
            "a 1/4 pulse peaks just after each beat and falls away before the next");
    look.effects.beat1Depth = -0.1f;
    require(sizeAt(2.03) < base, "negative depth pulls the target down");
    look.effects.beat1Depth = 0.5f; look.effects.beat1Rate = 2.0f; // 1/2
    require(sizeAt(2.08) > sizeAt(1.08) + 80.0f && sizeAt(2.08) > base + 100.0f, "a 1/2 pulse lands every other beat");
    look.effects.beatAmount = 0.0f;
    require(std::abs(sizeAt(2.03) - base) < 0.001f, "Amount 0 switches every pulse off");

    auto blended = PresetBlend::interpolate(look, processor.getRawLook(), 0.4f);
    require(blended.effects.beat1Target == look.effects.beat1Target, "snapshot blends never pass through other targets");
}


// Letter effects: Melisma, Decode, Ransom & Chaos, Living Letters.
void checkLetterEffects()
{
    LyricVSTAudioProcessor processor;
    auto base = processor.getRawLook();
    base.textBrightness = 0.8f; base.textSize = 110.0f;
    LyricRenderContext cue;
    cue.timed = true; cue.cueIndex = 3; cue.duration = 4.0; cue.timelineTime = 9.0;
    const auto frame = [&](const LookParams& p, double elapsed, double beat = 0.0, float bass = 0.3f)
    {
        auto c = cue; c.elapsed = elapsed; c.beat = beat; c.beatValid = true;
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 9.0, "hold the night", p, bass, 0.2f, 0.2f, 1.0f, 2, true, c);
        return image;
    };

    auto melisma = base; melisma.effects.melAmount = 1.0f; melisma.effects.melVibrato = 0.0f;
    require(differentPixels(frame(melisma, 0.2), frame(melisma, 3.0)) > 100, "Melisma stretches the held word over the line");
    require(differentPixels(frame(melisma, 3.0), frame(melisma, 3.0)) == 0, "Melisma is deterministic");

    auto decode = base; decode.effects.decAmount = 1.0f; decode.effects.decTime = 0.8f;
    require(differentPixels(frame(decode, 0.10), frame(decode, 0.20)) > 50, "Decode cycles characters before landing");
    require(differentPixels(frame(decode, 2.0), frame(decode, 2.5)) == 0, "Decoded letters stay landed");
    auto flap = decode; flap.effects.decFlap = 1.0f;
    require(differentPixels(frame(decode, 0.1), frame(flap, 0.1)) > 50, "Split-flap draws tiles behind the letters");

    auto ransom = base; ransom.effects.ranChaos = 0.9f;
    require(differentPixels(frame(base, 1.0), frame(ransom, 1.0)) > 200, "Ransom & Chaos cuts letters into collage type");
    require(differentPixels(frame(ransom, 1.0, 0.5), frame(ransom, 2.0, 1.5)) == 0, "Per-line ransom stays put through the line");
    auto shuffled = ransom; shuffled.effects.ranShuffle = 2.0f; // Every beat
    require(differentPixels(frame(shuffled, 1.0, 0.5), frame(shuffled, 1.0, 1.5)) > 100, "Ransom reshuffles on the beat");

    auto living = base; living.effects.livAmount = 1.0f;
    require(differentPixels(frame(living, 0.05), frame(living, 1.8)) > 100, "Living Letters grow while the line holds");
    require(differentPixels(frame(base, 1.8), frame(living, 1.8)) > 100, "Living Letters draw tendrils from the letters");
    // Tiny flowers open only once the tendrils have finished growing.
    auto bare = living; bare.effects.livFlowers = 0.0f;
    require(differentPixels(frame(bare, 0.4), frame(living, 0.4)) == 0, "No flowers on growing tendrils");
    require(differentPixels(frame(bare, 3.0), frame(living, 3.0)) > 5, "Flowers open at grown tendril tips");
    auto big = living; big.effects.livFlowerSize = 3.0f;
    require(differentPixels(frame(bare, 3.0), frame(big, 3.0)) > 2 * differentPixels(frame(bare, 3.0), frame(living, 3.0)),
            "Flower size makes the flowers bigger");
    // Blending out of Living Letters, the flowers lose their petals one by
    // one while the vines shrink: fewer petal-coloured pixels at each step,
    // and none left well before the end.
    {
        auto blooming = living; blooming.effects.livFlowers = 1.0f; blooming.effects.livFlowerSize = 3.0f;
        blooming.effects.livTremble = 0.0f;
        const auto petals = [&](const juce::Image& image)
        {
            int count = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                {
                    const auto c = image.getPixelAt(x, y);
                    const float hue = c.getHue();
                    // Petals are never green (the vines are).
                    count += c.getSaturation() > 0.35f && c.getBrightness() > 0.35f && (hue < 0.17f || hue > 0.45f) ? 1 : 0;
                }
            return count;
        };
        std::vector<int> counts;
        const auto directory = juce::SystemStats::getEnvironmentVariable("LYRIC_PETAL_DUMP", {});
        for (const float t : { 0.0f, 0.2f, 0.4f, 0.6f, 0.85f })
        {
            const auto image = frame(PresetBlend::interpolate(blooming, base, t), 3.0);
            // Minus the same blend without flowers (the look's RGB split
            // colours the words' edges too).
            auto bare = blooming; bare.effects.livFlowers = 0.0f;
            counts.push_back(juce::jmax(0, petals(image) - petals(frame(PresetBlend::interpolate(bare, base, t), 3.0))));
            if (directory.isNotEmpty())
            {
                juce::File file(directory + "/petals-" + juce::String(t, 2) + ".png");
                file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(image, out);
            }
        }
        require(counts[0] > 30, "flowers bloom before the blend");
        for (size_t k = 1; k < counts.size(); ++k)
            require(counts[k] <= counts[k - 1], "petals only fall during the blend (" + std::to_string(counts[k - 1]) + " -> "
                                                    + std::to_string(counts[k]) + ")");
        require(counts[2] < counts[0] && counts[2] > 0, "petals fall one by one, not all at once");
        require(counts[4] == 0, "no petals are left near the end of the blend");
    }
    // Swipe, tear and CRT show each look as it is: Living Letters on one side
    // shrink away over the transition there too (they were cut off in full).
    {
        const auto vines = [&](const LookParams& look) { return differentPixels(frame(look, 3.0), frame(base, 3.0)); };
        std::vector<int> sizes;
        for (const float t : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            auto leaving = living, entering = base;
            PresetBlend::fadeLivingLetters(leaving, entering, t);
            require(entering == base, "the look without Living Letters is left as it is");
            sizes.push_back(vines(leaving));
        }
        require(sizes[0] == vines(living) && sizes[4] == 0, "Living Letters are whole before a transition and gone after it");
        for (size_t k = 1; k < sizes.size(); ++k)
            require(sizes[k] < sizes[k - 1], "Living Letters shrink through a swipe, tear or CRT transition");
        auto first = base, second = living;
        PresetBlend::fadeLivingLetters(first, second, 0.5f);
        require(first == base && vines(second) > 0 && vines(second) < vines(living), "entering, they grow in with the transition");
    }
    // The vines tremble with the bass.
    auto still = living; still.effects.livTremble = 0.0f;
    require(differentPixels(frame(still, 3.0, 0.0, 0.0f), frame(living, 3.0, 0.0, 0.0f)) == 0,
            "Without bass the vines keep still");
    require(differentPixels(frame(still, 3.0, 0.0, 1.0f), frame(living, 3.0, 0.0, 1.0f)) > 20,
            "Living Letters tremble with the bass");
}


// Audio visualization: calibrated loudness and visible scope/waveform/meter art.
void checkAudioVisualization()
{
    AudioVisualFeed feed;
    feed.prepare(48000.0);
    std::vector<float> sine(48000 * 4);
    for (size_t i = 0; i < sine.size(); ++i)
        sine[i] = 0.1f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * (double)i / 48000.0);
    feed.process(sine.data(), sine.data(), (int)sine.size());
    const auto frame = feed.snapshot();
    // BS.1770: K-weighting adds about +0.69 dB at 1 kHz, cancelling the -0.691
    // offset, so a stereo 1 kHz sine at -20 dBFS peak reads -20.0 LUFS.
    require(std::abs(frame->momentary + 20.0f) < 0.2f && std::abs(frame->shortTerm + 20.0f) < 0.2f
                && std::abs(frame->integrated + 20.0f) < 0.2f,
            "loudness meter is calibrated to ITU-R BS.1770");
    require((int)frame->left.size() == AudioVisualFeed::scopeSamples && frame->columns.size() >= 390,
            "the feed keeps recent samples and 100 waveform columns per second");

    LyricVSTAudioProcessor processor;
    auto look = processor.getRawLook();
    LyricRenderContext context;
    context.audio = frame;
    const auto render = [&](const LookParams& p)
    {
        juce::Image image(juce::Image::ARGB, 320, 180, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 1.0, "sound", p, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, context);
        return image;
    };
    const auto plain = render(look);
    for (auto member : { &CreativeEffects::scAmount, &CreativeEffects::wfAmount, &CreativeEffects::luAmount,
                         &CreativeEffects::vmAmount, &CreativeEffects::spAmount,
                         &CreativeEffects::skAmount, &CreativeEffects::auAmount,
                         &CreativeEffects::stAmount })
    {
        auto shown = look;
        shown.effects.*member = 1.0f;
        require(differentPixels(plain, render(shown)) > 100, "each audio visualization draws into the scene");
    }
    {
        // The skyline's windows flicker with the music (and the song so far
        // shows as buildings).
        auto city = cleanParams(); // No animated noise: only the windows move.
        city.effects.skAmount = 1.0f;
        city.effects.skSeconds = 10.0f;
        city.effects.luTarget = -26.0f;
        const auto renderAt = [&](double time)
        {
            juce::Image image(juce::Image::ARGB, 320, 180, true);
            juce::Graphics g(image);
            FrameRenderer::render(g, 320, 180, time, "sound", city, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, context);
            return image;
        };
        require(differentPixels(renderAt(1.0), renderAt(1.2)) > 10, "skyline windows flicker over time");
        city.effects.skWindows = 0.0f;
        require(differentPixels(renderAt(1.0), renderAt(1.2)) == 0, "without windows the skyline holds still");
        require(frame->history.size() >= 30 && std::abs(frame->history.back() + 20.0f) < 0.5f,
                "the loudness history keeps each moment's LUFS");
    }
    for (const float style : { 1.0f, 2.0f })
    {
        auto meters = look;
        meters.effects.vmAmount = 1.0f;
        meters.effects.vmStyle = style;
        require(differentPixels(plain, render(meters)) > 100, "every level meter style draws");
    }

    // Meters: a stereo sine at -20 dBFS peak reads -20 dB peak.
    const auto left = AudioVisual::levels(*frame, false), right = AudioVisual::levels(*frame, true);
    require(std::abs(left.peak + 20.0f) < 0.5f && std::abs(right.hold + 20.0f) < 0.5f, "peak meters read dBFS");
    // Spectrum: the 1 kHz sine peaks at 1 kHz, at its level, for every FFT size.
    for (const int order : { 10, 11, 12 })
    {
        constexpr int points = 301; // 20 Hz .. 20 kHz on a log axis: 1 kHz sits at index 170.
        const auto db = AudioVisual::spectrum(*frame, order, 0.5f, 0.0f, points);
        const auto peak = (int)(std::max_element(db.begin(), db.end()) - db.begin());
        require(std::abs(peak - 170) <= 2, "the spectrum is logarithmic and finds 1 kHz");
        require(std::abs(db[(size_t)peak] + 20.0f) < 1.5f, "the spectrum reads the sine's level");
        require(db[100] < -60.0f, "the spectrum is quiet away from the tone");
    }
    auto noAudio = look; noAudio.effects.scAmount = 1.0f;
    context.audio = nullptr;
    require(differentPixels(plain, render(noAudio)) == 0, "visualizations need audio and are otherwise invisible");
    context.audio = frame;
    {
        // Loudness art is weighted towards loud audio: a song around -12 LUFS
        // (at the default -14 target) leaves the skyline room to grow, so
        // -6 LUFS still looks different (both used to be at full height).
        const auto feedAt = [&](float peak)
        {
            AudioVisualFeed loud;
            loud.prepare(48000.0);
            std::vector<float> tone(sine.size());
            for (size_t i = 0; i < tone.size(); ++i) tone[i] = sine[i] / 0.1f * peak;
            loud.process(tone.data(), tone.data(), (int)tone.size());
            return loud.snapshot();
        };
        auto city = cleanParams();
        city.effects.skAmount = 1.0f;
        city.effects.skWindows = 0.0f;
        const auto skyline = [&](const std::shared_ptr<const AudioVisualFrame>& audio)
        {
            auto withAudio = context;
            withAudio.audio = audio;
            juce::Image image(juce::Image::ARGB, 320, 180, true);
            juce::Graphics g(image);
            FrameRenderer::render(g, 320, 180, 1.0, "", city, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, withAudio);
            return image;
        };
        require(differentPixels(skyline(feedAt(0.251f)), skyline(feedAt(0.501f))) > 1000,
                "The skyline still grows past -12 LUFS");
    }
    {
        // Sun turns into moon; the stereometer's labels toggle; the spectrum
        // sits on the bottom edge; the RGB split reaches the visualizers.
        auto sun = look; sun.effects.luAmount = 1.0f;
        auto moon = sun; moon.effects.luStyle = 1.0f;
        require(differentPixels(render(sun), render(moon)) > 100, "Style turns the sun into the moon");
        auto meter = look; meter.effects.stAmount = 1.0f; meter.effects.stSize = 0.5f;
        auto unlabelled = meter; unlabelled.effects.stLabels = 0.0f;
        require(differentPixels(render(meter), render(unlabelled)) > 5, "the stereometer's L / R labels toggle");
        auto big = meter; big.effects.stSize = 1.0f;
        require(differentPixels(render(meter), render(big)) > 200, "the stereometer grows far larger");
        auto spec = cleanParams(); spec.effects.spAmount = 1.0f;
        const auto bottom = render(spec);
        auto noSpec = spec; noSpec.effects.spAmount = 0.0f;
        const auto without = render(noSpec);
        int onBottom = 0;
        for (int x = 0; x < 320; ++x) onBottom += bottom.getPixelAt(x, 179) != without.getPixelAt(x, 179) ? 1 : 0;
        require(onBottom > 100, "the spectrum sits on the bottom of the frame");
        auto split = spec; split.chromatic = 0.8f; split.effects.bypCrt = 0.0f;
        int fringe = 0;
        const auto splitImage = render(split);
        for (int y = 100; y < 180; ++y)
            for (int x = 0; x < 320; ++x)
                fringe += splitImage.getPixelAt(x, y) != bottom.getPixelAt(x, y) ? 1 : 0;
        require(fringe > 100, "the RGB split reaches the visualizers");
    }
    {
        // The CRT page reaches every visualizer, also those fixed to the
        // frame (meters, spectrum, stereometer, skyline, aurora): scanlines
        // darken them, curvature moves them and noise covers them.
        struct Visualizer { std::string name; float CreativeEffects::* amount; };
        for (const auto& visualizer : { Visualizer { "scope", &CreativeEffects::scAmount },
                                        Visualizer { "waveform", &CreativeEffects::wfAmount },
                                        Visualizer { "loudness sun", &CreativeEffects::luAmount },
                                        Visualizer { "level meters", &CreativeEffects::vmAmount },
                                        Visualizer { "spectrum", &CreativeEffects::spAmount },
                                        Visualizer { "skyline", &CreativeEffects::skAmount },
                                        Visualizer { "aurora", &CreativeEffects::auAmount },
                                        Visualizer { "stereometer", &CreativeEffects::stAmount } })
        {
            // What the visualizer adds to the frame, with the same CRT
            // settings on both sides, so the CRT's own texture cancels out.
            const auto added = [&](const std::function<void(LookParams&)>& crt)
            {
                auto off = cleanParams();
                off.effects.luTarget = -26.0f; // The -20 LUFS test tone is loud: skyline and aurora stand tall.
                off.effects.stSize = 0.5f;
                crt(off);
                auto on = off;
                on.effects.*(visualizer.amount) = 1.0f;
                return std::pair { juce::Image(render(off)), juce::Image(render(on)) };
            };
            const auto light = [](const std::pair<juce::Image, juce::Image>& images)
            {
                double sum = 0.0;
                for (int y = 0; y < 180; ++y)
                    for (int x = 0; x < 320; ++x)
                        sum += std::abs(images.second.getPixelAt(x, y).getBrightness() - images.first.getPixelAt(x, y).getBrightness());
                return sum;
            };
            const auto flat = added([](LookParams&) {});
            const double flatLight = light(flat);
            require(flatLight > 20.0, visualizer.name + " draws");
            const double scanned = light(added([](LookParams& p) { p.scanlines = 1.0f; }));
            require(scanned < flatLight * 0.85, "scanlines darken the " + visualizer.name);
            const double noisy = light(added([](LookParams& p) { p.noise = 1.0f; }));
            require(noisy < flatLight * 0.75, "noise covers the " + visualizer.name);
            const auto curved = added([](LookParams& p) { p.warp = 1.0f; });
            require(differentPixels(curved.second, flat.second) > 100, "curvature bends the " + visualizer.name);
        }
    }
    {
        // A full Circle scope closes into one loop: the window's two ends
        // (here a slow wave at opposite extremes) meet at the top instead of
        // joining with a radial jump.
        auto wave = std::make_shared<AudioVisualFrame>();
        wave->left.resize(AudioVisualFeed::scopeSamples);
        const int first = AudioVisualFeed::scopeSamples - 1024; // the newest window: 512 points, every second sample
        for (int i = 0; i < AudioVisualFeed::scopeSamples; ++i)
            wave->left[(size_t)i] = 0.9f * (float)std::cos(juce::MathConstants<double>::twoPi * (i - first) / 2048.0);
        wave->right = wave->left;
        auto withWave = context;
        withWave.audio = wave;
        const auto draw = [&](const LookParams& p)
        {
            juce::Image image(juce::Image::ARGB, 320, 180, true);
            juce::Graphics g(image);
            FrameRenderer::render(g, 320, 180, 1.0, "", p, 0.2f, 0.2f, 0.2f, 1.0f, 2, false, withWave);
            return image;
        };
        auto ring = cleanParams();
        ring.effects.scAmount = 1.0f; ring.effects.scCircle = 1.0f; ring.effects.scTrails = 0.0f;
        auto none = ring; none.effects.scAmount = 0.0f;
        const auto shown = draw(ring), hidden = draw(none);
        // Where the trace crosses the vertical through the centre, above it.
        int highest = 90, lowest = -1;
        for (int y = 0; y < 90; ++y)
            for (int x = 158; x <= 162; ++x)
                if (shown.getPixelAt(x, y) != hidden.getPixelAt(x, y)) { highest = juce::jmin(highest, y); lowest = juce::jmax(lowest, y); }
        require(lowest >= 0 && lowest - highest < 8,
                "a full Circle scope joins seamlessly at the top (ends " + std::to_string(lowest - highest) + " px apart)");

        // Window colour diversity: a 1 kHz tone is all mids, so only orange
        // (mid) buildings light; all-yellow (bass) buildings stay dark.
        auto city = cleanParams();
        city.effects.skAmount = 1.0f; city.effects.skSeconds = 10.0f; city.effects.luTarget = -26.0f;
        city.effects.skDiverse = 1.0f;
        auto yellow = city; yellow.effects.skYellow = 1.0f;
        auto orange = city; orange.effects.skYellow = 0.0f;
        city.textSaturation = 0.0f; // Grey words: only lit windows are coloured and bright.
        yellow.textSaturation = orange.textSaturation = 0.0f;
        auto plainWindows = city; plainWindows.effects.skDiverse = 0.0f;
        const auto litWindows = [&](const LookParams& p)
        {
            const auto image = render(p);
            int lit = 0;
            for (int y = 0; y < 180; ++y)
                for (int x = 0; x < 320; ++x)
                {
                    const auto c = image.getPixelAt(x, y);
                    lit += c.getSaturation() > 0.3f && c.getBrightness() > 0.45f ? 1 : 0;
                }
            return lit;
        };
        require(litWindows(orange) > 10, "orange buildings light with the mids");
        require(litWindows(yellow) == 0, "yellow buildings wait for the bass");
        require(differentPixels(render(orange), render(plainWindows)) > 20, "diverse windows take their own colours");
        // Bypassed visualizers never show as a ghost during a Blend: a
        // snapshot whose scope is bypassed blends like one with no scope.
        {
            auto withScope = cleanParams();
            withScope.effects.scAmount = 1.0f; withScope.effects.wfAmount = 1.0f;
            auto bypassed = withScope; bypassed.effects.bypViz = 1.0f;
            auto off = withScope; off.effects.scAmount = 0.0f; off.effects.wfAmount = 0.0f;
            auto otherOff = cleanParams(); otherOff.textSize = 140.0f;
            auto otherBypassed = otherOff;
            otherBypassed.effects.scAmount = 0.7f; otherBypassed.effects.bypViz = 1.0f;
            for (const float t : { 0.1f, 0.3f, 0.49f, 0.51f, 0.8f, 0.97f })
            {
                require(differentPixels(render(PresetBlend::interpolate(otherOff, bypassed, t)),
                                        render(PresetBlend::interpolate(otherOff, off, t))) == 0,
                        "a bypassed visualizer never shows during a blend (" + std::to_string(t) + ")");
                require(differentPixels(render(PresetBlend::interpolate(otherBypassed, bypassed, t)),
                                        render(PresetBlend::interpolate(otherOff, off, t))) == 0,
                        "between two snapshots that bypass it, a visualizer stays hidden (" + std::to_string(t) + ")");
            }
            // Leaving a snapshot where it shows, it fades out rather than snapping.
            const int early = differentPixels(render(PresetBlend::interpolate(withScope, bypassed, 0.2f)), render(off));
            const int late = differentPixels(render(PresetBlend::interpolate(withScope, bypassed, 0.8f)), render(off));
            require(early > late && late >= 0, "a visualizer fades out towards a snapshot that bypasses it");
            require(!PresetBlend::showsVisualizers(bypassed) && PresetBlend::showsVisualizers(withScope),
                    "bypassed visualizers need no audio analysis");
        }
        // A drop hit or beat pulse never revives a bypassed effect.
        {
            auto crt = cleanParams(); crt.chromatic = 0.3f; crt.effects.bypCrt = 1.0f; crt.effects.bypPrism = 1.0f;
            const auto quiet = render(crt);
            const auto previous = context;
            context.dropKind = 2; context.sinceDrop = 0.05;
            auto withDrop = crt; withDrop.effects.dropAmount = 1.0f;
            require(differentPixels(quiet, render(withDrop)) == 0, "a Glitch drop cannot bring back a bypassed CRT texture");
            context = previous;
        }
        // The aurora glows brighter with the music.
        auto aurora = cleanParams(); aurora.effects.auAmount = 1.0f; aurora.effects.auGlow = 0.0f;
        auto glowing = aurora; glowing.effects.auGlow = 1.0f;
        require(differentPixels(render(aurora), render(glowing)) > 500, "Reactive glow brightens the aurora");
    }
}

// --- Transparent background ----------------------------------------------------

juce::Image renderTransparencyCase(const LookParams& look, bool opaqueContext = false)
{
    juce::Image image(juce::Image::ARGB, frameWidth, frameHeight, true);
    juce::Graphics graphics(image);
    LyricRenderContext context;
    context.timed = true;
    context.elapsed = 1.0;
    context.duration = 3.0;
    context.timelineTime = 11.0;
    context.wordCount = 3;
    context.audio = AudioVisual::demoFrame();
    context.opaque = opaqueContext;
    FrameRenderer::render(graphics, frameWidth, frameHeight, 11.0, "hold the night", look,
                          0.45f, 0.3f, 0.2f, 1.0f, 2, false, context);
    return image;
}

struct AlphaStats
{
    int clear = 0, solid = 0, partial = 0;
    double meanAlpha = 0.0;
    int worstError = 0; // Keyed frame laid back over the background vs the opaque frame.
};

// The keyed frame over the background colour must give back the opaque
// frame: nothing an effect draws may be lost or changed, only made see-through.
AlphaStats compareKeyed(const juce::Image& opaque, const juce::Image& keyed)
{
    AlphaStats stats;
    // The key: the opaque colour wherever the keyed frame is fully clear.
    std::optional<juce::PixelARGB> key;
    for (int y = 0; y < frameHeight && !key; ++y)
        for (int x = 0; x < frameWidth && !key; ++x)
            if (keyed.getPixelAt(x, y).getAlpha() == 0) key = opaque.getPixelAt(x, y).getPixelARGB();
    for (int y = 0; y < frameHeight; ++y)
        for (int x = 0; x < frameWidth; ++x)
        {
            const auto k = keyed.getPixelAt(x, y).getPixelARGB(); // Premultiplied.
            const auto o = opaque.getPixelAt(x, y);
            const int a = k.getAlpha();
            stats.clear += a == 0;
            stats.solid += a == 255;
            stats.partial += a > 0 && a < 255;
            stats.meanAlpha += a / 255.0;
            const auto over = [&](int premultiplied, int keyChannel)
            {
                return premultiplied + juce::roundToInt(keyChannel * (255 - a) / 255.0);
            };
            if (key || a == 255)
            {
                const int kr = key ? key->getRed() : 0, kg = key ? key->getGreen() : 0, kb = key ? key->getBlue() : 0;
                stats.worstError = juce::jmax(stats.worstError, std::abs(over(k.getRed(), kr) - o.getRed()),
                                              std::abs(over(k.getGreen(), kg) - o.getGreen()),
                                              std::abs(over(k.getBlue(), kb) - o.getBlue()));
            }
        }
    stats.meanAlpha /= frameWidth * frameHeight;
    return stats;
}

void checkTransparentBackground()
{
    const auto* control = findControl("bg_transparent");
    require(control != nullptr && control->unit == ControlUnit::toggle && control->page == LookPage::colour
                && control->defaultValue == 0.0f,
            "Transparent background is a Colour page checkbox, off by default");
    require(control != nullptr && !LookAdvice::randomisable(*control), "randomise leaves Transparent background alone");

    // Every effect page switched on over a plain look, then every factory look.
    std::vector<std::pair<std::string, LookParams>> looks;
    {
        auto plain = cleanParams();
        plain.textSize = 90.0f;
        plain.textBrightness = 0.8f;
        looks.push_back({ "plain", plain });
        auto grey = plain;
        grey.textSaturation = 0.0f;
        grey.effects.foregroundValue = 0.7f;
        looks.push_back({ "grey words", grey });
        auto lit = plain;
        lit.glow = 0.8f; lit.bloom = 0.6f; lit.shadowBrightness = 0.6f; lit.shadowOffsetY = 8.0f;
        looks.push_back({ "glow, bloom, shadow", lit });
        auto tube = plain;
        tube.scanlines = 0.6f; tube.warp = 0.4f; tube.noise = 0.4f; tube.crtStatic = 0.3f;
        tube.chromatic = 0.5f; tube.filmGrain = 0.4f;
        looks.push_back({ "CRT texture", tube });
        auto scene = plain;
        scene.lightLeak = 0.7f; scene.colorTint = 0.6f; scene.effects.gradientAmount = 0.8f;
        scene.effects.vignetteAmount = 0.7f; scene.effects.gradeExposure = 0.5f; scene.effects.gradeFade = 0.5f;
        scene.effects.gradeContrast = 1.3f; scene.effects.gradeShadowAmount = 0.6f;
        looks.push_back({ "backdrop, frame and grade", scene });
        auto light = plain;
        light.effects.backgroundValue = 0.95f; light.effects.foregroundValue = 0.05f;
        light.effects.backgroundHue = 40.0f; light.effects.backgroundSaturation = 0.3f; light.glow = 0.5f;
        looks.push_back({ "dark words on a light background", light });
        for (const auto& info : lookPages)
        {
            if (info.bypassId == nullptr) continue;
            auto look = plain;
            for (const auto& id : LookAdvice::activeIdsOf(info))
                if (const auto* on = findControl(id))
                    on->ref(look) = juce::jmax(on->minimum + 0.7f * (on->maximum - on->minimum), 0.7f);
            looks.push_back({ std::string("effect page ") + info.name, look });
        }
        for (const auto& preset : PresetManager::getBuiltInPresets())
            looks.push_back({ std::string("factory look ") + preset.name.toStdString(), PresetBlend::fromPreset(preset, 0) });
    }
    for (auto& [name, look] : looks)
    {
        look.effects.bgTransparent = 0.0f;
        const auto opaque = renderTransparencyCase(look);
        auto transparentLook = look;
        transparentLook.effects.bgTransparent = 1.0f;
        const auto keyed = renderTransparencyCase(transparentLook);
        const auto stats = compareKeyed(opaque, keyed);
        require(stats.worstError <= 4, "keyed frame over its background reproduces the look: " + name
                                           + " (error " + std::to_string(stats.worstError) + ")");
        require(stats.clear > 0 || stats.partial > 0, "transparent background is see-through: " + name);
        require(stats.meanAlpha < 0.97, "most of the background is keyed out: " + name
                                            + " (mean alpha " + std::to_string(stats.meanAlpha) + ")");
        // The words keep their strength (the rest of the frame is keyed).
        if (Edition::lyrics)
        {
            int strongest = 0;
            for (int y = 0; y < frameHeight; ++y)
                for (int x = 0; x < frameWidth; ++x) strongest = juce::jmax(strongest, (int)keyed.getPixelAt(x, y).getAlpha());
            int opaqueStrongest = 0;
            for (int y = 0; y < frameHeight; ++y)
                for (int x = 0; x < frameWidth; ++x)
                {
                    const auto c = opaque.getPixelAt(x, y);
                    opaqueStrongest = juce::jmax(opaqueStrongest, (int)juce::jmax(c.getRed(), c.getGreen(), c.getBlue()));
                }
            // As strong as the look itself has them (a look can be dim by
            // design: Ransom CRT's words are at a quarter brightness under a
            // full vignette), and clearly visible wherever the look's are.
            require(strongest >= juce::jmin(120, opaqueStrongest - 4),
                    "the words stay visible: " + name + " (" + std::to_string(strongest) + ", the look's own "
                        + std::to_string(opaqueStrongest) + ")");
        }
        // An export without alpha ignores the switch entirely.
        require(differentPixels(opaque, renderTransparencyCase(transparentLook, true)) == 0,
                "an opaque context renders the transparent look as before: " + name);
    }

    // Words at full strength are solid in their own colour: grey words stay
    // solid grey (not see-through white), orange words solid orange.
    for (const float saturation : { 0.0f, 0.8f })
    {
        auto full = cleanParams();
        full.textSize = 260.0f;
        full.textBrightness = 2.0f;
        full.textSaturation = saturation;
        full.effects.foregroundValue = 0.7f;
        full.effects.bgTransparent = 1.0f;
        const auto frame = renderTransparencyCase(full);
        const auto opaque = renderTransparencyCase(full, true);
        int solid = 0, sameColour = 0;
        for (int y = 0; y < frameHeight; ++y)
            for (int x = 0; x < frameWidth; ++x)
            {
                const auto pixel = frame.getPixelAt(x, y).getPixelARGB();
                if (pixel.getAlpha() != 255) continue;
                ++solid;
                const auto o = opaque.getPixelAt(x, y);
                sameColour += std::abs(pixel.getRed() - o.getRed()) <= 2 && std::abs(pixel.getGreen() - o.getGreen()) <= 2
                           && std::abs(pixel.getBlue() - o.getBlue()) <= 2;
            }
        require(solid > 200 && sameColour == solid, std::string("full-strength words are solid in their own colour: ")
                                                        + (saturation > 0.0f ? "orange" : "grey") + " ("
                                                        + std::to_string(solid) + " solid, " + std::to_string(sameColour) + " same)");
    }

    // Letterbox bars stay solid.
    {
        auto boxed = cleanParams();
        boxed.effects.letterboxAmount = 0.15f;
        boxed.effects.bgTransparent = 1.0f;
        const auto frame = renderTransparencyCase(boxed);
        require(frame.getPixelAt(frameWidth / 2, 2).getAlpha() == 255
                    && frame.getPixelAt(frameWidth / 2, frameHeight - 3).getAlpha() == 255,
                "letterbox bars stay solid on a transparent look");
    }

    // Snapshots: Blend fades the background, and every transition keeps alpha.
    auto first = cleanParams();
    first.textSize = 90.0f;
    first.textBrightness = 0.8f; // The reference level: solid words.
    first.effects.bgTransparent = 1.0f;
    auto second = first;
    second.effects.backgroundValue = 0.2f;
    second.effects.backgroundHue = 220.0f;
    second.effects.backgroundSaturation = 0.6f;
    const auto withBank = [&](const LookParams& a, const LookParams& b, PresetTransition transition, float position)
    {
        PresetBlendBank bank;
        bank.slots.resize(2);
        bank.slots[0].look = a;
        bank.slots[1].look = b;
        bank.slots[0].transition = transition;
        bank.activeSlot = 0;
        auto look = a;
        look.blendBank = std::make_shared<const PresetBlendBank>(std::move(bank));
        look.blendPosition = position;
        return look;
    };
    const auto corner = [](const juce::Image& image) { return (int)image.getPixelAt(4, frameHeight / 2).getAlpha(); };
    {
        auto opaqueSecond = second;
        opaqueSecond.effects.bgTransparent = 0.0f;
        require(PresetBlend::usesTransparency(withBank(first, opaqueSecond, PresetTransition::blend, 0.5f)),
                "a transparent snapshot makes the project transparent");
        auto opaqueFirst = first;
        opaqueFirst.effects.bgTransparent = 0.0f;
        require(!PresetBlend::usesTransparency(withBank(opaqueFirst, opaqueSecond, PresetTransition::blend, 0.5f)),
                "opaque snapshots make an opaque project");
        auto staleEntered = withBank(opaqueFirst, opaqueSecond, PresetTransition::blend, 0.5f);
        auto bank = *staleEntered.blendBank;
        bank.slots[0].look.effects.bgTransparent = 1.0f; // The entered snapshot renders from the live look.
        staleEntered.blendBank = std::make_shared<const PresetBlendBank>(std::move(bank));
        require(!PresetBlend::usesTransparency(staleEntered), "the entered snapshot's stored copy is not what renders");

        const int halfway = corner(renderTransparencyCase(withBank(first, opaqueSecond, PresetTransition::blend, 0.5f)));
        require(halfway > 90 && halfway < 170, "Blend fades the background in between transparent and opaque snapshots ("
                                                   + std::to_string(halfway) + ")");
        require(corner(renderTransparencyCase(withBank(first, opaqueSecond, PresetTransition::blend, 1.0f))) == 255,
                "the opaque snapshot is opaque");
    }
    auto otherFont = second;
    otherFont.fontChoice = 3;
    for (const auto transition : { PresetTransition::blend, PresetTransition::swipe, PresetTransition::crt, PresetTransition::tear })
    {
        const auto frame = renderTransparencyCase(withBank(first, otherFont, transition, 0.5f));
        int clear = 0, solid = 0;
        for (int y = 0; y < frameHeight; ++y)
            for (int x = 0; x < frameWidth; ++x)
            {
                const auto a = frame.getPixelAt(x, y).getAlpha();
                clear += a < 60;
                solid += a > 120;
            }
        const std::string name = PresetBlend::transitionName(transition);
        require(clear > frameWidth * frameHeight / 4, "transition keeps the transparent background: " + name);
        require(solid > 0, "transition keeps the words solid: " + name);
    }
    {
        // The dissolve (fonts differ) must not leave the first look behind.
        auto dissolveEnd = renderTransparencyCase(withBank(first, otherFont, PresetTransition::blend, 0.999f));
        auto secondAlone = renderTransparencyCase(otherFont);
        int different = 0;
        for (int y = 0; y < frameHeight; ++y)
            for (int x = 0; x < frameWidth; ++x)
                different += std::abs((int)dissolveEnd.getPixelAt(x, y).getAlpha() - (int)secondAlone.getPixelAt(x, y).getAlpha()) > 8;
        require(different < 40, "a dissolve between transparent looks ends on the second look alone");
    }

    // Applying a look keeps Transparent background on.
    {
        LookParams current;
        current.effects.bgTransparent = 1.0f;
        PresetBlend::applyPreset(current, PresetManager::getBuiltInPresets().front());
        require(current.effects.bgTransparent == 1.0f, "applying a factory look keeps the background transparent");
        LookParams opaqueLook;
        VisualPreset transparentPreset;
        transparentPreset.look.effects.bgTransparent = 1.0f;
        PresetBlend::applyPreset(opaqueLook, transparentPreset);
        require(opaqueLook.effects.bgTransparent == 1.0f, "a transparent look switches transparency on");
    }

    // Export settings: transparency means MOV with alpha, never MP4.
    {
        VideoExporter::ExportSettings settings;
        settings.outputPath = "/tmp/video.mp4";
        settings.hardwareEncoding = true;
        VideoExporter::requireAlpha(settings);
        require(settings.alpha && !settings.hardwareEncoding && settings.outputPath == "/tmp/video.mov",
                "a transparent export is a MOV with alpha");
        require(VideoExporter::alphaEncoderAvailable(), "this build's FFmpeg has the ProRes encoder");
    }
}

// The bundled fonts, the Typeface control's range, and Font spam: a font per
// video frame, the same one for the same frame, from the whole library.
void checkFontsAndFontSpam()
{
    // Every bundled font is compiled in, reads, and draws its own letters.
    const auto sansWidth = juce::GlyphArrangement::getStringWidth(
        juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 40.0f, juce::Font::plain)), "Font spam");
    std::set<int> widths;
    for (int choice = FontLibrary::firstBundled; choice <= FontLibrary::lastChoice; ++choice)
    {
        const std::string name = FontLibrary::menuName(choice).toStdString();
        const auto typeface = FontLibrary::bundledTypeface(choice);
        require(typeface != nullptr, "bundled font loads: " + name);
        LookParams look;
        look.fontChoice = choice;
        const auto font = LyricText::createFont(look, 40.0f);
        require(font.getTypefacePtr() == typeface, "the Typeface choice draws with the bundled font: " + name);
        const float width = juce::GlyphArrangement::getStringWidth(font, "Font spam");
        require(width > 10.0f && std::abs(width - sansWidth) > 0.01f, "bundled font has its own glyphs: " + name);
        widths.insert(juce::roundToInt(width * 10.0f));
    }
    require((int)widths.size() > FontLibrary::bundledCount * 3 / 4, "the bundled fonts are different fonts");
    require(FontLibrary::bundledTypeface(0) == nullptr && FontLibrary::bundledTypeface(FontLibrary::customChoice) == nullptr,
            "system and custom choices are not bundled fonts");
    require(FontLibrary::clampChoice(FontLibrary::lastChoice + 5) == FontLibrary::lastChoice && FontLibrary::clampChoice(-2) == 0,
            "font choices clamp to the library");

    // The Typeface parameter reaches every bundled font, and a project keeps it.
    {
        LyricVSTAudioProcessor processor;
        auto* parameter = processor.getAPVTS().getParameter("font_choice");
        require(parameter != nullptr, "the Typeface parameter exists");
        if (parameter != nullptr)
        {
            const int last = FontLibrary::lastChoice;
            parameter->setValueNotifyingHost(parameter->convertTo0to1((float)last));
            require(processor.getCurrentLook().fontChoice == last, "the Typeface parameter reaches the last bundled font");
            juce::MemoryBlock state;
            processor.getStateInformation(state);
            LyricVSTAudioProcessor restored;
            restored.setStateInformation(state.getData(), (int)state.getSize());
            require(restored.getCurrentLook().fontChoice == last, "a project restores a bundled typeface");
        }
    }

    // The page is in the Words stage, with its controls and bypass.
    require(findControl("fsp_amount") != nullptr && findControl("fsp_rate") != nullptr && findControl("byp_fsp") != nullptr,
            "Font spam's controls exist");
    require(pageInfo(LookPage::fontSpam).page == LookPage::fontSpam && pageInfo(LookPage::fontSpam).stage == LookStage::words,
            "Font spam is a Words page");

    // The cycle: deterministic, the whole library once per run, never the same
    // font twice in a row, and the custom slot only when there is a custom font.
    for (const bool withCustom : { false, true })
    {
        const int size = FontLibrary::spamLibrarySize(withCustom);
        const std::string which = withCustom ? " (with a custom font)" : " (no custom font)";
        bool repeats = false, customWhenEmpty = false, deterministic = true;
        int previous = FontLibrary::spamChoice(-1000, withCustom);
        for (std::int64_t step = -999; step < 5000; ++step)
        {
            const int choice = FontLibrary::spamChoice(step, withCustom);
            repeats = repeats || choice == previous;
            customWhenEmpty = customWhenEmpty || (!withCustom && choice == FontLibrary::customChoice);
            deterministic = deterministic && choice == FontLibrary::spamChoice(step, withCustom);
            previous = choice;
        }
        require(!repeats, "Font spam never shows a font twice in a row" + which);
        require(!customWhenEmpty, "Font spam skips the empty custom slot" + which);
        require(deterministic, "Font spam's font depends only on the frame" + which);
        for (const std::int64_t run : { 0, 1, 7, 250 })
        {
            std::set<int> seen;
            for (int i = 0; i < size; ++i) seen.insert(FontLibrary::spamChoice(run * size + i, withCustom));
            require((int)seen.size() == size, "each run of Font spam shows the whole library" + which);
        }
    }

    // The frame's font comes from the song's time and the video's frame rate.
    {
        LookParams look = cleanParams();
        look.fontChoice = 3;
        LyricRenderContext cue;
        cue.timed = true;
        cue.frameRate = 24.0;
        cue.timelineTime = 10.0;
        require(LookRenderer::frameFontChoice(look, cue, 0.0) == 3, "without Font spam a look keeps its typeface");
        look.effects.fspAmount = 1.0f;
        const auto at = [&](double seconds, double rate)
        {
            auto c = cue;
            c.timelineTime = seconds;
            c.frameRate = rate;
            return LookRenderer::frameFontChoice(look, c, 99.0);
        };
        // 15 fonts a second by default: at 24 fps, frame 240 is step 150.
        require(closeEnough(findControl("fsp_rate")->defaultValue, 15.0f), "Font spam shows 15 fonts a second by default");
        require(at(10.0, 24.0) == FontLibrary::spamChoice(150, false), "Font spam's font is its step of 15 a second (24 fps)");
        require(at(10.0, 30.0) == at(10.0 + 1.0 / 30.0, 30.0) && at(10.0 + 2.0 / 30.0, 30.0) != at(10.0 + 1.0 / 30.0, 30.0),
                "15 fonts a second at 30 fps: each font for two frames");
        look.effects.fspRate = 60.0f;
        require(at(10.0, 24.0) == FontLibrary::spamChoice(240, false) && at(10.0 + 1.0 / 24.0, 24.0) != at(10.0, 24.0),
                "more fonts a second than frames: a new font on every frame, never two frames alike");
        require(at(10.0 + 0.5 / 24.0, 24.0) == at(10.0, 24.0), "within one frame the font stays");
        require(at(10.0, 60.0) == FontLibrary::spamChoice(600, false), "60 a second at 60 fps: the frame's own font");
        look.effects.fspRate = 30.0f;
        // An export at frame 25 of 30 fps (time 25 / 30, a little under in floating point) is frame 25.
        require(at(25.0 / 30.0 - 1.0e-9, 30.0) == FontLibrary::spamChoice(25, false), "an export frame's time is its own frame");
        look.effects.fspRate = 1.0f;
        require(at(0.0, 30.0) == at(29.0 / 30.0, 30.0) && at(1.0, 30.0) != at(29.0 / 30.0, 30.0), "1 font a second holds it a second");
        look.effects.fspRate = 15.0f;
        auto bypassed = look;
        bypassed.effects.bypFsp = 1.0f;
        applyBypass(bypassed);
        require(LookRenderer::frameFontChoice(bypassed, cue, 0.0) == 3, "a bypassed Font spam keeps the look's typeface");
        auto untimed = cue;
        untimed.timed = false;
        untimed.frameRate = 0.0; // Unknown: 30 fps.
        require(LookRenderer::frameFontChoice(look, untimed, 2.0) == FontLibrary::spamChoice(30, false),
                "untimed text follows the render time at 30 fps");
    }

    // Rendered: consecutive frames differ, a frame rendered again is the same.
    {
        LookParams look = cleanParams();
        look.effects.fspAmount = 1.0f;
        LyricRenderContext cue;
        cue.timed = true; cue.cueIndex = 0; cue.duration = 4.0; cue.frameRate = 30.0;
        const auto frameAt = [&](int frame)
        {
            auto c = cue;
            c.timelineTime = 5.0 + frame / 30.0;
            c.elapsed = frame / 30.0;
            juce::Image image(juce::Image::ARGB, frameWidth, frameHeight, true);
            juce::Graphics g(image);
            FrameRenderer::render(g, frameWidth, frameHeight, c.timelineTime, "FONT SPAM", look, 0.0f, 0.0f, 0.0f, 1.0f, 2, true, c);
            return image;
        };
        const auto first = frameAt(0), again = frameAt(0), held = frameAt(1), next = frameAt(2);
        require(differentPixels(first, again) == 0, "a Font spam frame renders the same every time (and through the text cache)");
        require(differentPixels(first, held) == 0, "at 15 fonts a second, a 30 fps frame's font holds for the next frame");
        require(differentPixels(first, next) > 200, "the next of 15 steps a second shows a different font");
        auto off = look;
        off.effects.fspAmount = 0.0f;
        look = off;
        require(differentPixels(frameAt(0), frameAt(1)) == 0, "without Font spam the frames match");
    }

    // Font spam's list: only the fonts ticked, the custom font among them when there is one.
    {
        require(findControl("fsp_skip_a") != nullptr && findControl("fsp_skip_c") != nullptr && findControl("fsp_skip_a")->hidden
                    && closeEnough(findControl("fsp_skip_b")->defaultValue, 0.0f),
                "Font spam's list is in three hidden controls, every font in by default");
        FontLibrary::SpamMask leftOut = 0;
        for (const int choice : { 0, 5, FontLibrary::customChoice, FontLibrary::firstBundled + 9, FontLibrary::lastChoice })
            leftOut = FontLibrary::spamWith(leftOut, choice, false);
        require(FontLibrary::spamMask(FontLibrary::spamMaskPart(leftOut, 0), FontLibrary::spamMaskPart(leftOut, 1),
                                      FontLibrary::spamMaskPart(leftOut, 2)) == leftOut,
                "the list survives its three parts");
        const auto fonts = FontLibrary::spamFonts(leftOut, true);
        require((int)fonts.size() == FontLibrary::choiceCount - 5, "the fonts left out are not in Font spam");
        bool onlyIn = true, repeats = false, everyOne = true;
        std::set<int> seen;
        int previous = -1;
        for (std::int64_t step = 0; step < 400; ++step)
        {
            const int choice = FontLibrary::spamChoice(step, fonts);
            onlyIn = onlyIn && FontLibrary::spamIncludes(leftOut, choice);
            repeats = repeats || choice == previous;
            previous = choice;
            if (step < (std::int64_t)fonts.size()) seen.insert(choice);
        }
        everyOne = seen.size() == fonts.size();
        require(onlyIn && !repeats && everyOne, "Font spam cycles through only the ticked fonts, each once a run, never twice in a row");
        require(FontLibrary::spamChoice(3, std::vector<int> { 9 }) == 9, "one font ticked: that font");
        require(FontLibrary::spamChoice(3, std::vector<int> {}) == -1, "none ticked: none");
        require(FontLibrary::spamFonts(0, false) == FontLibrary::spamFonts(FontLibrary::spamWith(0, FontLibrary::customChoice, true), false)
                    && std::find(FontLibrary::spamFonts(0, true).begin(), FontLibrary::spamFonts(0, true).end(), FontLibrary::customChoice)
                           != FontLibrary::spamFonts(0, true).end(),
                "the custom font is in the list when the project has one");
        for (std::int64_t step = 0; step < 200; ++step)
            require(FontLibrary::spamChoice(step, FontLibrary::spamFonts(0, false)) == FontLibrary::spamChoice(step, false),
                    "with every font ticked, the cycle is the one it always was (projects look as before)");

        LookParams look = cleanParams();
        look.fontChoice = 4;
        look.effects.fspAmount = 1.0f;
        FontLibrary::SpamMask all = 0;
        for (int choice = 0; choice < FontLibrary::choiceCount; ++choice) all = FontLibrary::spamWith(all, choice, false);
        look.effects.fspSkipA = FontLibrary::spamMaskPart(all, 0);
        look.effects.fspSkipB = FontLibrary::spamMaskPart(all, 1);
        look.effects.fspSkipC = FontLibrary::spamMaskPart(all, 2);
        LyricRenderContext cue;
        cue.timed = true;
        cue.frameRate = 30.0;
        cue.timelineTime = 3.0;
        require(LookRenderer::frameFontChoice(look, cue, 0.0) == 4, "every font left out: the look keeps its typeface");
        const auto two = FontLibrary::spamWith(FontLibrary::spamWith(all, 1, true), FontLibrary::firstBundled, true);
        look.effects.fspSkipA = FontLibrary::spamMaskPart(two, 0);
        look.effects.fspSkipB = FontLibrary::spamMaskPart(two, 1);
        look.effects.fspSkipC = FontLibrary::spamMaskPart(two, 2);
        bool onlyTwo = true;
        for (int frame = 0; frame < 60; ++frame)
        {
            cue.timelineTime = frame / 30.0;
            const int choice = LookRenderer::frameFontChoice(look, cue, 0.0);
            onlyTwo = onlyTwo && (choice == 1 || choice == FontLibrary::firstBundled);
        }
        require(onlyTwo, "two fonts ticked: Font spam alternates between them");
    }

    // Font spam keeps the words on one row: Auto wrap is set aside.
    {
        LookParams look = cleanParams();
        look.textSize = 120.0f;
        look.effects.fspAmount = 1.0f;
        LyricRenderContext cue;
        cue.timed = true; cue.cueIndex = 0; cue.duration = 4.0; cue.frameRate = 30.0; cue.timelineTime = 2.0;
        const auto frame = [&](const LookParams& params)
        {
            juce::Image image(juce::Image::ARGB, 640, 360, true);
            juce::Graphics g(image);
            FrameRenderer::render(g, 640, 360, 2.0, "A LONG LINE THAT WOULD WRAP ONTO ROWS", params, 0.0f, 0.0f, 0.0f, 1.0f, 2, false, cue);
            return image;
        };
        auto wrapped = look, oneRow = look;
        wrapped.effects.autoWrap = 1.0f;
        oneRow.effects.autoWrap = 0.0f;
        require(differentPixels(frame(wrapped), frame(oneRow)) == 0, "with Font spam on, Auto wrap makes no difference: one row");
        wrapped.effects.fspAmount = oneRow.effects.fspAmount = 0.0f;
        require(differentPixels(frame(wrapped), frame(oneRow)) > 200, "without Font spam, Auto wrap breaks the long line");
    }
}

// The font browser's still: the current look if its words can be read,
// otherwise Tuff.
// The later transitions (Transitions::Styled): each starts as the first picture, ends as the
// second, differs from both on the way, and gives the same frame every time.
void checkStyledTransitions()
{
    const int w = 192, h = 108;
    juce::Image first(juce::Image::ARGB, w, h, true, juce::SoftwareImageType()), second(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        juce::Graphics a(first), b(second);
        a.setGradientFill(juce::ColourGradient(juce::Colours::darkblue, 0, 0, juce::Colours::orange, (float)w, (float)h, false));
        a.fillAll();
        a.setColour(juce::Colours::white);
        a.fillEllipse(30, 20, 60, 60);
        b.setGradientFill(juce::ColourGradient(juce::Colours::black, 0, (float)h, juce::Colours::hotpink, (float)w, 0, false));
        b.fillAll();
        b.setColour(juce::Colours::yellow);
        b.fillRect(100, 40, 70, 50);
    }
    const auto far = [](const juce::Image& x, const juce::Image& y)
    {
        // Pixels more than a rounding step apart.
        int count = 0;
        juce::Image::BitmapData a(x, juce::Image::BitmapData::readOnly), b(y, juce::Image::BitmapData::readOnly);
        for (int py = 0; py < x.getHeight(); ++py)
            for (int px = 0; px < x.getWidth(); ++px)
            {
                const auto p = a.getPixelColour(px, py), q = b.getPixelColour(px, py);
                if (std::abs(p.getRed() - q.getRed()) > 2 || std::abs(p.getGreen() - q.getGreen()) > 2 || std::abs(p.getBlue() - q.getBlue()) > 2
                    || std::abs(p.getAlpha() - q.getAlpha()) > 2) ++count;
            }
        return count;
    };
    const char* names[] { "Luma dissolve", "Whip pan", "Flash through", "Channel stagger", "Gate slip", "Halftone dissolve", "Slit scan", "Zoom through" };
    for (int i = 0; i < 8; ++i)
    {
        const auto kind = (Transitions::Styled)i;
        const std::string name = names[i];
        for (const float direction : { 0.0f, 90.0f, 215.0f })
        {
            require(far(Transitions::styled(kind, first, second, 0.0f, 1.0f, direction, 2), first) == 0, name + " starts as the first picture");
            require(far(Transitions::styled(kind, first, second, 1.0f, 1.0f, direction, 2), second) == 0, name + " ends as the second picture");
        }
        const auto middle = Transitions::styled(kind, first, second, 0.5f, 0.8f, 0.0f, 2);
        require(far(middle, first) > w * h / 20 && far(middle, second) > w * h / 20, name + " is neither picture half way");
        require(far(middle, Transitions::styled(kind, first, second, 0.5f, 0.8f, 0.0f, 4)) == 0, name + " gives the same frame every time, on any number of threads");
        require(juce::String(PresetBlend::transitionName((PresetTransition)((int)PresetTransition::luma + i))) == juce::String(names[i]),
                name + " is a snapshot transition under that name");
    }
    require(lastTransition == (int)PresetTransition::zoom, "the snapshot transitions end with Zoom through");
    // A sheet of them to look at (a row each: 20%, 40%, 60%, 80%), when REVIEW_DIR is set.
    if (const auto dir = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); dir.isNotEmpty())
    {
        juce::Image sheet(juce::Image::RGB, w * 4, h * 8, true, juce::SoftwareImageType());
        juce::Graphics g(sheet);
        for (int i = 0; i < 8; ++i)
            for (int step = 0; step < 4; ++step)
                g.drawImageAt(Transitions::styled((Transitions::Styled)i, first, second, 0.2f + 0.2f * (float)step, 0.8f, 0.0f, 2), step * w, i * h);
        juce::FileOutputStream out(juce::File(dir).getChildFile("styled-transitions.png"));
        if (out.openedOk()) { out.setPosition(0); out.truncate(); juce::PNGImageFormat().writeImageToStream(sheet, out); }
    }
    // Between two snapshots, through the frame renderer.
    LookParams one, two;
    two.textSize = one.textSize * 0.6f;
    PresetBlendBank bank;
    bank.slots[0].look = one;
    bank.slots[1].look = two;
    bank.slots[0].pendingDefault = bank.slots[1].pendingDefault = false;
    bank.slots[0].transition = PresetTransition::halftone;
    LookParams live = one;
    live.blendBank = std::make_shared<const PresetBlendBank>(bank);
    live.blendPosition = 0.5f;
    juce::Image frame(juce::Image::ARGB, 160, 90, true, juce::SoftwareImageType()), plain(juce::Image::ARGB, 160, 90, true, juce::SoftwareImageType());
    {
        juce::Graphics g(frame), q(plain);
        FrameRenderer::render(g, 160, 90, 1.0, "TRANSITION", live, 0.3f, 0.3f, 0.3f, 1.0f, 2, false, {});
        FrameRenderer::render(q, 160, 90, 1.0, "TRANSITION", one, 0.3f, 0.3f, 0.3f, 1.0f, 2, false, {});
    }
    require(differentPixels(frame, plain) > 0, "a Halftone dissolve between two snapshots draws");
    std::cout << "Passed: the later transitions (ends, middle, repeatable, between snapshots)\n";
}

// Colour grade: the curves (ColourGrade.h), one implementation for every renderer.
void checkColourCurves()
{
    CreativeEffects flat;
    ColourGrade::Grade none;
    none.prepare(flat, nullptr);
    require(!none.active && !ColourGrade::curvesActive(flat), "curves at rest: no grade to do");
    for (const char* id : { "curve_black", "curve_shadows", "curve_mids", "curve_highlights", "curve_white",
                            "curve_red_shadows", "curve_red_mids", "curve_red_highlights", "curve_green_shadows", "curve_green_mids",
                            "curve_green_highlights", "curve_blue_shadows", "curve_blue_mids", "curve_blue_highlights" })
    {
        const auto* control = findControl(id);
        require(control != nullptr && control->page == LookPage::grade && closeEnough(control->defaultValue, 0.0f), (juce::String("curves: ") + id + " is a Colour grade control, 0 at rest").toStdString());
    }
    // The straight line stays straight.
    const auto straight = ColourGrade::masterCurve(flat);
    bool identity = true;
    for (int i = 0; i <= 100; ++i) identity = identity && std::abs(ColourGrade::curveAt(straight, (float)i / 100.0f) - (float)i / 100.0f) < 1.0e-4f;
    require(identity, "curves: every point on the line is the line");

    // An S-curve: shadows down, highlights up, the middle and the ends where they were; never doubling back.
    CreativeEffects s;
    s.curveShadows = -0.3f;
    s.curveHighlights = 0.3f;
    ColourGrade::Grade grade;
    grade.prepare(s, nullptr);
    require(grade.active, "curves: a moved point is a grade");
    const auto through = [&](float value)
    {
        float r = value, g = value, b = value;
        grade.apply(r, g, b);
        return r;
    };
    require(through(0.25f) < 0.2f && through(0.75f) > 0.8f && std::abs(through(0.5f) - 0.5f) < 0.01f
                && std::abs(through(0.0f)) < 0.005f && std::abs(through(1.0f) - 1.0f) < 0.005f,
            "curves: an S-curve deepens the shadows and lifts the highlights around a fixed middle");
    bool rising = true;
    for (int i = 1; i <= 200; ++i) rising = rising && through((float)i / 200.0f) >= through((float)(i - 1) / 200.0f) - 1.0e-5f;
    require(rising, "curves: the curve never doubles back");
    // Extreme points: still monotone, still in range.
    CreativeEffects wild;
    wild.curveBlack = 1.0f; wild.curveShadows = -1.0f; wild.curveMids = 1.0f; wild.curveHighlights = -1.0f; wild.curveWhite = -1.0f;
    const auto heights = ColourGrade::masterCurve(wild);
    bool bounded = true;
    for (int i = 0; i <= 200; ++i)
    {
        const float value = ColourGrade::curveAt(heights, (float)i / 200.0f);
        bounded = bounded && value >= -1.0e-4f && value <= 1.0001f;
    }
    require(bounded, "curves: no setting takes the curve out of range");
    // A channel's curve moves that channel only.
    CreativeEffects red;
    red.curveRedMids = 0.4f;
    grade.prepare(red, nullptr);
    float r = 0.5f, g = 0.5f, b = 0.5f;
    grade.apply(r, g, b);
    require(r > 0.6f && std::abs(g - 0.5f) < 0.005f && std::abs(b - 0.5f) < 0.005f, "curves: the red curve moves red alone");
    // In a rendered frame.
    LookParams look;
    juce::Image plain(juce::Image::ARGB, 160, 90, true, juce::SoftwareImageType()), curved(juce::Image::ARGB, 160, 90, true, juce::SoftwareImageType());
    {
        juce::Graphics a(plain), c(curved);
        FrameRenderer::render(a, 160, 90, 1.0, "CURVES", look, 0.3f, 0.3f, 0.3f, 1.0f, 2, false, {});
        look.effects.curveMids = 0.6f;
        FrameRenderer::render(c, 160, 90, 1.0, "CURVES", look, 0.3f, 0.3f, 0.3f, 1.0f, 2, false, {});
    }
    require(differentPixels(plain, curved) > 0, "curves: the midtones point changes the rendered frame");
    std::cout << "Passed: colour curves (monotone, bounded, per channel, in the frame)\n";
}

void checkFontBrowser()
{
    const auto still = [](const LookParams& look, bool withWords)
    {
        juce::Image image(juce::Image::RGB, 320, 180, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        FrameRenderer::render(g, 320, 180, 2.0, withWords ? juce::String("Words in motion") : juce::String(), look,
                              0.0f, 0.0f, 0.0f, 1.0f, 2, false, {});
        return image;
    };
    auto readable = cleanParams();
    readable.textSize = 90.0f;
    require(FontBrowser::legible(still(readable, true), still(readable, false)), "plain words are legible");
    auto hidden = readable;
    hidden.opacity = 0.0f;
    require(!FontBrowser::legible(still(hidden, true), still(hidden, false)), "words at no opacity are not legible");
    auto dark = readable;
    dark.textBrightness = 0.0f;
    dark.glow = 0.0f;
    require(!FontBrowser::legible(still(dark, true), still(dark, false)), "black words on black are not legible");

    const auto browse = [&](const LookParams& look)
    {
        FontBrowser::Setup setup;
        setup.current = FontLibrary::firstBundled + 5;
        setup.look = look;
        setup.fallback = readable;
        setup.fallback.textHue = 200.0f; // (Tells the fallback's still apart.)
        setup.renderStill = still;
        return std::make_unique<FontBrowser>(setup);
    };
    {
        auto browser = browse(readable);
        require(browser->selectedChoice() == FontLibrary::firstBundled + 5, "the font browser opens on the font in use");
        require(!browser->showsFallback(), "a legible look previews fonts in itself");
        const auto expected = still(FontBrowser::withFont(readable, FontLibrary::firstBundled + 5), true);
        require(differentPixels(browser->getStill(), expected) == 0, "the still is the current look in the selected font");
        browser->selectChoice(FontLibrary::lastChoice);
        require(differentPixels(browser->getStill(), expected) > 50, "another font, another still");
        if (const auto dir = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); dir.isNotEmpty())
        {
            browser->setBounds(0, 0, 1100, 720);
            const juce::File file(dir + "/font-browser.png");
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(browser->createComponentSnapshot(browser->getLocalBounds()), out);
        }
    }
    {
        auto browser = browse(hidden);
        require(browser->showsFallback(), "a look that hides the words previews fonts in Tuff");
        require(FontBrowser::legible(browser->getStill(), still(readable, false)), "the fallback still shows the words");
    }
    {
        auto spam = readable;
        spam.effects.fspAmount = 1.0f;
        require(FontBrowser::withFont(spam, 9).fontChoice == 9 && FontBrowser::withFont(spam, 9).effects.fspAmount == 0.0f,
                "a still shows the chosen font, with Font spam off");
    }
    {
        // Using a font, and the custom slot listed only when there is a custom font.
        FontBrowser::Setup setup;
        setup.look = readable;
        setup.fallback = readable;
        setup.renderStill = still;
        int chosen = -1;
        setup.onChoose = [&chosen](int choice) { chosen = choice; };
        FontBrowser browser(setup);
        browser.selectChoice(FontLibrary::customChoice);
        require(browser.selectedChoice() != FontLibrary::customChoice, "without a custom font, the browser lists none");
        browser.selectChoice(FontLibrary::firstBundled);
        browser.chooseSelected();
        require(chosen == FontLibrary::firstBundled, "Use font passes the selected font");
        setup.customFontName = "Mine";
        FontBrowser withCustom(setup);
        withCustom.selectChoice(FontLibrary::customChoice);
        require(withCustom.selectedChoice() == FontLibrary::customChoice, "with a custom font, the browser lists it");
    }
}

// Export frame rates: whole and NTSC, as ffmpeg reads them and as the app shows them.
void checkFrameRates()
{
    require(VideoExporter::exactRate(29.97) == 30000.0 / 1001.0 && VideoExporter::exactRate(29.97002997) == 30000.0 / 1001.0,
            "29.97 is exactly 30000 / 1001");
    require(VideoExporter::exactRate(23.976) == 24000.0 / 1001.0 && VideoExporter::exactRate(59.94) == 60000.0 / 1001.0,
            "23.976 and 59.94 are the NTSC rates");
    require(VideoExporter::exactRate(30.0) == 30.0 && VideoExporter::exactRate(25.0) == 25.0 && VideoExporter::exactRate(0.0) == 30.0,
            "whole rates stay whole; none is 30");
    require(VideoExporter::rateForFfmpeg(30.0) == "30" && VideoExporter::rateForFfmpeg(29.97) == "30000/1001"
                && VideoExporter::rateForFfmpeg(60000.0 / 1001.0) == "60000/1001",
            "ffmpeg reads NTSC rates as fractions");
    require(VideoExporter::rateName(30000.0 / 1001.0) == "29.97" && VideoExporter::rateName(24000.0 / 1001.0) == "23.976"
                && VideoExporter::rateName(60.0) == "60",
            "the app names rates as people do");
    for (const double rate : VideoExporter::frameRates)
        require(VideoExporter::exactRate(rate) == rate, "every offered rate is exact");
    require(VideoExporter::defaultFrameRate == 30.0, "exports are 30 fps by default");
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    checkNeutralDefaults();
    checkVisibleEffects();
    checkDeterministicRendering();
    checkPreviewQualityConsistency();
    checkParameterState();
    checkRenderCost();
    checkGradeAndLut();
    checkHostileInput();
    checkWatercolorSoakIsSoft();
    checkMaterialsCurveAtEdges();
    checkScriptHelpers();
    checkPaletteToolsAndFormats();
    checkAutoWrapKeepsShortLines();
    checkPreviewFrameRate();
    checkCurvatureOverscan(argc > 1 ? juce::String::fromUTF8(argv[1]) : juce::String());
    checkWatercolor(argc > 1 ? juce::String::fromUTF8(argv[1]) : juce::String());
    checkPaletteAndPaper(argc > 1 ? juce::String::fromUTF8(argv[1]) : juce::String());
    checkCustomFontsPerInstance();
    checkStyleCombiner();
    checkBackgroundControls();
    checkMaterialCompatibility();
    checkMelismaTiming();
    checkNoTubeOutlineOnMaterials();
    checkBlendOutOfMaterialsIsContinuous();
    checkBypass();
    checkRepetition();
    checkBeatChoreography();
    checkLetterEffects();
    checkAudioVisualization();
    checkTransparentBackground();
    checkFontsAndFontSpam();
    checkColourCurves();
    checkStyledTransitions();
    checkFontBrowser();
    checkFrameRates();
    if (failures != 0)
        return 1;
    std::cout << "Creative effect defaults, visible output, deterministic rendering, automation and state checks passed\n";
    return 0;
}
