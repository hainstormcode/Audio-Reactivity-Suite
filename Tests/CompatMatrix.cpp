// Parameter compatibility matrix (review tool, not a test):
//   LyricVSTCompatMatrix <report file> [only B id]
// For every pair of visual parameters A and B it renders small frames and
// reports two kinds of clash:
//   silenced   - A visibly changes the frame on its own, but not while B is
//                active (B hides or overrides A);
//   unreadable - with A and B both active the lyric nearly disappears.
// Each parameter is tested with the effect that owns it switched on.
#include "../Source/PluginProcessor.h"
#include "../Source/FrameRenderer.h"
#include "../Source/LyricPreview.h"
#include "../Source/LyricText.h"
#include "../Source/PresetBlend.h"
#include "../Source/LookModifiers.h"
#include "../Source/AudioVisual.h"
#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <thread>

namespace
{
constexpr int W = 192, H = 108;
const juce::String lyric = "we hold the night under city lights";

struct Param
{
    juce::String id;
    float LookParams::* field = nullptr;
    float CreativeEffects::* effect = nullptr;
    float testValue = 0.0f;
    float& ref(LookParams& p) const { return field != nullptr ? p.*field : p.effects.*effect; }
};

int targetIndex(const char* id)
{
    const auto& list = LookModifiers::targets();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].id == id) return (int)i;
    return 0;
}

// Switches on whatever effect `id` belongs to, so the parameter can show.
void enable(LookParams& p, const juce::String& id)
{
    auto& e = p.effects;
    // An effect's own amount is the parameter under test: leave it alone.
    static const juce::StringArray amounts { "ink_amount", "cut_amount", "rep_amount", "mel_amount", "dec_amount",
                                             "ran_chaos", "liv_amount", "sc_amount", "wf_amount", "lu_amount",
                                             "vm_amount", "vu_amount", "sp_amount", "st_amount" };
    if (amounts.contains(id))
    {
        if (id == "mel_amount") e.melOnset = 0.05f;
        if (id == "dec_amount") e.decTime = 2.5f;
        return;
    }
    // Colour controls need colour to show.
    if (id.contains("hue") || id == "grade_saturation" || id == "grade_warmth")
        p.textSaturation = juce::jmax(p.textSaturation, 0.7f);
    if (id == "sc_hue") e.scColour = 1.0f;
    if (id == "rep_wear") e.repDirection = -1.0f;
    // Framing and vignette show against a lit background.
    if (id == "vignette_amount" || id == "letterbox_amount") e.gradientAmount = juce::jmax(e.gradientAmount, 0.8f);
    if (id.startsWith("ink_")) e.inkAmount = juce::jmax(e.inkAmount, 1.0f);
    if (id.startsWith("cut_")) e.cutAmount = juce::jmax(e.cutAmount, 1.0f);
    if (id.startsWith("rep_")) e.repAmount = juce::jmax(e.repAmount, 1.0f);
    if (id.startsWith("mel_")) { e.melAmount = juce::jmax(e.melAmount, 1.0f); e.melOnset = 0.05f; }
    if (id.startsWith("dec_")) { e.decAmount = juce::jmax(e.decAmount, 1.0f); e.decTime = juce::jmax(e.decTime, 2.5f); }
    if (id.startsWith("ran_")) e.ranChaos = juce::jmax(e.ranChaos, 0.8f);
    if (id.startsWith("liv_")) e.livAmount = juce::jmax(e.livAmount, 1.0f);
    if (id.startsWith("sc_")) e.scAmount = juce::jmax(e.scAmount, 0.8f);
    if (id.startsWith("wf_")) e.wfAmount = juce::jmax(e.wfAmount, 0.8f);
    if (id.startsWith("lu_")) e.luAmount = juce::jmax(e.luAmount, 0.8f);
    if (id.startsWith("vm_")) e.vmAmount = juce::jmax(e.vmAmount, 0.8f);
    if (id.startsWith("vu_")) e.vuAmount = juce::jmax(e.vuAmount, 0.8f);
    if (id.startsWith("sp_")) e.spAmount = juce::jmax(e.spAmount, 0.8f);
    if (id.startsWith("st_")) e.stAmount = juce::jmax(e.stAmount, 0.8f);
    if (id == "vm_top_hue" || id == "vm_bottom_hue") e.vmStyle = 1.0f;
    if (id == "vm_hologram") e.vmStyle = 2.0f;
    if (id == "vu_hue") e.vuColour = 1.0f;
    if (id == "sp_hue") { e.spColour = 1.0f; }
    if (id == "st_hue") e.stColour = 1.0f;
    for (int k = 1; k <= 4; ++k)
        if (id.startsWith("beat" + juce::String(k)) || (k == 1 && id == "beat_amount"))
        {
            float* targets[] { &e.beat1Target, &e.beat2Target, &e.beat3Target, &e.beat4Target };
            float* depths[] { &e.beat1Depth, &e.beat2Depth, &e.beat3Depth, &e.beat4Depth };
            if (*targets[k - 1] < 0.5f) *targets[k - 1] = (float)targetIndex("text_size");
            *depths[k - 1] = 0.3f;
        }
    if (id == "prism_angle") e.prismAmount = juce::jmax(e.prismAmount, 0.5f);
    if (id == "echo_spread") e.echoAmount = juce::jmax(e.echoAmount, 0.5f);
    if (id == "gradient_hue" || id == "gradient_angle") e.gradientAmount = juce::jmax(e.gradientAmount, 0.8f);
    if (id.startsWith("shadow_") || id.startsWith("bg_"))
        p.shadowBrightness = juce::jmax(p.shadowBrightness, 0.6f);
    if (id.startsWith("bg_") || id == "light_leak_hue") p.lightLeak = juce::jmax(p.lightLeak, 0.6f);
    if (id == "static_brightness") p.crtStatic = juce::jmax(p.crtStatic, 0.5f);
    if (id == "text_hue") p.textSaturation = juce::jmax(p.textSaturation, 0.7f);
    if (id.endsWith("_sens") || id == "sensitivity")
    {
        p.glow = juce::jmax(p.glow, 0.5f); p.bloom = juce::jmax(p.bloom, 0.3f); p.shake = juce::jmax(p.shake, 0.3f);
    }
    if (id == "background_hue") e.backgroundSaturation = juce::jmax(e.backgroundSaturation, 0.6f);
    if (id == "background_hue" || id == "background_saturation")
        e.backgroundValue = juce::jmax(e.backgroundValue, 0.5f);
}

std::vector<Param> parameters(const juce::AudioProcessorValueTreeState& apvts)
{
    std::vector<Param> result;
    const auto testValueFor = [&](const juce::String& id, float current)
    {
        auto* parameter = apvts.getParameter(id);
        const auto range = parameter->getNormalisableRange();
        const float span = range.end - range.start;
        const float low = range.start + 0.15f * span, high = range.start + 0.85f * span;
        if (range.interval >= 1.0f) // Stepped: move to another step.
            return current + 1.0f <= range.end ? current + 1.0f : range.start;
        return std::abs(high - current) >= std::abs(low - current) ? high : low;
    };
    const LookParams defaults = [] { LookParams p; return p; }();
    for (const auto& control : lookControls)
    {
        if (control.hidden) continue; // Bypass switches.
        result.push_back({ control.id, control.field, control.effect, testValueFor(control.id, control.get(defaults)) });
    }
    return result;
}

std::shared_ptr<const AudioVisualFrame> audioFrame()
{
    AudioVisualFeed feed;
    feed.prepare(48000.0);
    std::vector<float> l(48000 * 2), r(l.size());
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double)i / 48000.0, beat = std::fmod(t, 0.5);
        l[i] = (float)(0.5 * std::exp(-beat * 18.0) * std::sin(2.0 * juce::MathConstants<double>::pi * 60.0 * beat)
                       + 0.1 * std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t));
        r[i] = l[i] * 0.8f;
    }
    feed.process(l.data(), r.data(), (int)l.size());
    return feed.snapshot();
}

struct Renderer
{
    std::shared_ptr<const AudioVisualFrame> audio;

    juce::Image frame(const LookParams& p, double elapsed, const juce::String& text) const
    {
        LyricRenderContext c;
        c.timed = true; c.cueIndex = 4; c.elapsed = elapsed; c.timelineTime = 20.0 + elapsed; c.duration = 3.0;
        c.previousText = "under city lights"; c.previousCueIndex = 3; c.previousDuration = 2.0;
        c.repeatIndex = 3; c.wordCount = 7; c.beat = (20.0 + elapsed) * 2.0; c.beatValid = true; c.audio = audio;
        juce::Image image(juce::Image::ARGB, W, H, true);
        juce::Graphics g(image);
        FrameRenderer::render(g, W, H, 20.0 + elapsed, text, p, 0.6f, 0.5f, 0.4f, 1.0f, 1, false, c);
        return image;
    }
};

int changed(const juce::Image& a, const juce::Image& b)
{
    const juce::Image::BitmapData pa(a, juce::Image::BitmapData::readOnly), pb(b, juce::Image::BitmapData::readOnly);
    int count = 0;
    for (int y = 0; y < H; ++y)
    {
        const auto* ra = reinterpret_cast<const juce::PixelARGB*>(pa.getLinePointer(y));
        const auto* rb = reinterpret_cast<const juce::PixelARGB*>(pb.getLinePointer(y));
        for (int x = 0; x < W; ++x)
            if (juce::jmax(std::abs(ra[x].getRed() - rb[x].getRed()), std::abs(ra[x].getGreen() - rb[x].getGreen()),
                           std::abs(ra[x].getBlue() - rb[x].getBlue())) > 6) ++count;
    }
    return count;
}

// Mean colour distance between frames with and without the lyric, over the
// pixels where they differ: how well the words stand out.
double visibility(const juce::Image& withText, const juce::Image& without)
{
    const juce::Image::BitmapData pa(withText, juce::Image::BitmapData::readOnly), pb(without, juce::Image::BitmapData::readOnly);
    double total = 0.0;
    for (int y = 0; y < H; ++y)
    {
        const auto* ra = reinterpret_cast<const juce::PixelARGB*>(pa.getLinePointer(y));
        const auto* rb = reinterpret_cast<const juce::PixelARGB*>(pb.getLinePointer(y));
        for (int x = 0; x < W; ++x)
            total += std::abs(ra[x].getRed() - rb[x].getRed()) + std::abs(ra[x].getGreen() - rb[x].getGreen())
                   + std::abs(ra[x].getBlue() - rb[x].getBlue());
    }
    return total / (W * H);
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc < 2) { std::cerr << "usage: LyricVSTCompatMatrix <report> [B id]\n"; return 1; }
    LyricVSTAudioProcessor processor;
    LookParams base = processor.getRawLook();
    base.blendBank.reset();
    // A neutral, readable starting point: every effect off.
    base.glow = 0.2f; base.bloom = 0.1f; base.scanlines = base.warp = base.noise = base.chromatic = 0.0f;
    base.crtStatic = 0.0f; base.shake = 0.0f; base.cameraZoom = 1.0f; base.shadowBrightness = 0.0f;
    base.textBrightness = 0.8f; base.textSize = 150.0f; base.lightLeak = 0.0f; base.filmGrain = 0.0f;
    base.effects.echoAmount = 0.0f; base.effects.vignetteAmount = 0.0f; base.shadowBlur = 6.0f;
    const auto params = parameters(processor.getAPVTS());
    if (argc > 2 && juce::String(argv[2]) == "probe")
    {
        Renderer r { audioFrame() };
        auto a = base; a.effects.inkAmount = 1.0f; a.glow = 0.5f; a.bloom = 0.3f;
        auto b = a; b.trebleSens = 1.7f;
        auto c = a; c.bloom = 0.0f;
        auto d = a; d.midSens = 1.7f;
        std::cout << "treble " << changed(r.frame(a, 1.9, lyric), r.frame(b, 1.9, lyric))
                  << " bloom " << changed(r.frame(a, 1.9, lyric), r.frame(c, 1.9, lyric))
                  << " mid " << changed(r.frame(a, 1.9, lyric), r.frame(d, 1.9, lyric)) << "\n";
        juce::PNGImageFormat().writeImageToStream(r.frame(b, 1.9, lyric), *juce::File::getCurrentWorkingDirectory().getChildFile("probe.png").createOutputStream());
        return 0;
    }
    const juce::String only = argc > 2 ? juce::String(argv[2]) : juce::String();
    Renderer renderer { audioFrame() };
    const double moments[] { 0.35, 1.9, 2.75 };

    // How much each A shows on its own (with its effect enabled).
    std::vector<int> alone(params.size());
    const auto effectOf = [&](const LookParams& look, const Param& a)
    {
        auto off = look; enable(off, a.id);
        auto on = off; a.ref(on) = a.testValue;
        int total = 0;
        for (const double t : moments) total += changed(renderer.frame(off, t, lyric), renderer.frame(on, t, lyric));
        return total;
    };
    for (size_t i = 0; i < params.size(); ++i) alone[i] = effectOf(base, params[i]);

    std::ofstream report(argv[1]);
    for (size_t i = 0; i < params.size(); ++i)
        if (alone[i] < 40) report << "weak-alone " << params[i].id << " " << alone[i] << "\n";
    report.flush();

    std::mutex lock;
    std::atomic<size_t> next { 0 };
    std::vector<std::thread> workers;
    const unsigned threads = juce::jmax(1u, std::thread::hardware_concurrency());
    for (unsigned w = 0; w < threads; ++w)
        workers.emplace_back([&]
        {
            for (size_t b; (b = next++) < params.size();)
            {
                const auto& B = params[b];
                if (only.isNotEmpty() && B.id != only) continue;
                auto withB = base; enable(withB, B.id); B.ref(withB) = B.testValue;
                std::vector<std::string> lines;
                for (size_t a = 0; a < params.size(); ++a)
                {
                    if (a == b || alone[a] < 40) continue;
                    const auto& A = params[a];
                    const int shown = effectOf(withB, A);
                    if (shown * 12 < alone[a] && shown < 30)
                        lines.push_back("silenced " + A.id.toStdString() + " by " + B.id.toStdString()
                                        + " (" + std::to_string(alone[a]) + " -> " + std::to_string(shown) + ")");
                    auto both = withB; enable(both, A.id); A.ref(both) = A.testValue;
                    const double seen = visibility(renderer.frame(both, 1.9, lyric), renderer.frame(both, 1.9, ""));
                    if (seen < 2.0)
                        lines.push_back("unreadable " + A.id.toStdString() + " + " + B.id.toStdString()
                                        + " (" + std::to_string(seen) + ")");
                }
                const std::lock_guard<std::mutex> guard(lock);
                for (const auto& line : lines) report << line << "\n";
                report.flush();
                std::cout << "." << std::flush;
            }
        });
    for (auto& worker : workers) worker.join();
    std::cout << "\n";
    return 0;
}
