#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LyricManager.h"
#include "AudioAnalyzer.h"
#include "CreativeEffects.h"
#include "LyricRenderContext.h"
#include <thread>
#include <mutex>
#include <condition_variable>

struct PresetBlendBank;

// A custom font file, read and turned into a typeface once when chosen. Each
// processor owns its own; renders reach it through CrtParams.
struct CustomFontState
{
    juce::File file;
    juce::String key; // path + modification time, for glyph-field caches
    juce::Typeface::Ptr typeface;
};

struct CrtParams
{
    float glow = 0.5f;
    float bloom = 0.3f;
    float scanlines = 0.2f;
    float warp = 0.1f;
    float noise = 0.05f;
    float chromatic = 0.1f;
    float bgBrightness = 0.1f;
    float textSize = 60.0f;
    float opacity = 1.0f;
    float shake = 0.0f;
    float sensitivity = 1.0f;
    float crtStatic = 0.0f;
    float staticBrightness = 0.3f;
    float textBrightness = 0.8f;
    int fontChoice = 0;
    float textHue = 0.0f;
    float textSaturation = 0.0f;
    float bgRotation = 0.0f;
    float bgScale = 1.0f;
    float bgBlur = 0.0f;
    float tracking = 0.0f;
    float cameraZoom = 1.0f;
    float cameraRotation = 0.0f;
    float spectrumInfluence = 0.5f;
    float bassSens = 1.0f;
    float midSens = 1.0f;
    float trebleSens = 1.0f;
    float colorTint = 0.0f;
    float shadowOffsetX = 2.0f;
    float shadowOffsetY = 2.0f;
    float shadowBlur = 4.0f;
    float shadowBrightness = 0.3f;
    float filmGrain = 0.0f;
    float lightLeak = 0.0f;
    float lightLeakHue = 30.0f;
    float lineSpacing = 1.2f;
    CreativeEffects effects;
    // Immutable recipe travels with offline audio-block snapshots. Endpoints
    // never contain another recipe, so rendering cannot recurse indefinitely.
    std::shared_ptr<const PresetBlendBank> blendBank;
    float blendPosition = 0.0f;
    // Used when fontChoice selects the custom font slot.
    std::shared_ptr<const CustomFontState> customFont;

    bool operator==(const CrtParams& o) const
    {
        return glow == o.glow
            && bloom == o.bloom
            && scanlines == o.scanlines
            && warp == o.warp
            && noise == o.noise
            && chromatic == o.chromatic
            && bgBrightness == o.bgBrightness
            && textSize == o.textSize
            && opacity == o.opacity
            && shake == o.shake
            && sensitivity == o.sensitivity
            && crtStatic == o.crtStatic
            && staticBrightness == o.staticBrightness
            && textBrightness == o.textBrightness
            && fontChoice == o.fontChoice
            && textHue == o.textHue
            && textSaturation == o.textSaturation
            && bgRotation == o.bgRotation
            && bgScale == o.bgScale
            && bgBlur == o.bgBlur
            && tracking == o.tracking
            && cameraZoom == o.cameraZoom
            && cameraRotation == o.cameraRotation
            && spectrumInfluence == o.spectrumInfluence
            && bassSens == o.bassSens
            && midSens == o.midSens
            && trebleSens == o.trebleSens
            && colorTint == o.colorTint
            && shadowOffsetX == o.shadowOffsetX
            && shadowOffsetY == o.shadowOffsetY
            && shadowBlur == o.shadowBlur
            && shadowBrightness == o.shadowBrightness
            && filmGrain == o.filmGrain
            && lightLeak == o.lightLeak
            && lightLeakHue == o.lightLeakHue
            && lineSpacing == o.lineSpacing
            && effects == o.effects
            && blendBank == o.blendBank && blendPosition == o.blendPosition
            && customFont == o.customFont;
    }
};

// Software-rendered preview. Frames are rendered on a worker thread and the
// message thread only presents the latest finished frame.
class CrtRenderer : public juce::Component,
                    private juce::Timer
{
public:
    CrtRenderer();
    ~CrtRenderer() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void timerCallback() override;

    void setLyricText(const juce::String& text);
    void setLyricFrame(const juce::String& text, const LyricRenderContext& context);
    void setParams(const CrtParams& p);
    void setAudioData(float bass, float mid, float treble);
    // Host musical position (quarter notes) for beat-driven effects.
    void setBeat(double quarterNotes, bool valid) { beatPosition.store(quarterNotes); beatKnown.store(valid); }
    void setAnimationActive(bool active);
    void setRenderScale(float scale) { renderScale.store(scale); textureNeedsUpdate.store(true); }
    float getRenderScale() const { return renderScale.load(); }

    static void renderSoftwareFrame(juce::Graphics& g, int width, int height,
                                     double timeSeconds, const juce::String& text,
                                     const CrtParams& params,
                                     float bass, float mid, float treble,
                                     float previewQuality = 1.0f,
                                     int maxThreads = 0,
                                     bool useTextCache = false,
                                     const LyricRenderContext& context = {});

    // One look (no blend bank) rendered to a new opaque image.
    static juce::Image renderLookImage(int width, int height, double timeSeconds,
                                       const juce::String& text, const CrtParams& params,
                                       float bass, float mid, float treble,
                                       float previewQuality, int maxThreads,
                                       bool useTextCache, const LyricRenderContext& context);

    static juce::Image renderTextToImage(const juce::String& text, int width, int height,
                                          const CrtParams& params);
    static juce::Font createTextFont(const CrtParams& params, float fontSize);
    // The centred lyric lines as renderTextToImage draws them, into any Graphics.
    static void drawPlainLyrics(juce::Graphics& g, const juce::String& text, int width, int height,
                                const CrtParams& params);
    void setAudioVisual(std::shared_ptr<const AudioVisualFrame> frame)
    {
        const juce::ScopedLock lock(textLock);
        audioFrame = std::move(frame);
    }

    // Reads the file and builds its typeface (nullptr typeface if unreadable).
    static std::shared_ptr<const CustomFontState> loadCustomFont(const juce::File& file);

private:
    // Forces the next render even if text/params/size look unchanged
    // (new cue, size, font, animation stop).
    std::atomic<bool> textureNeedsUpdate{true};
    // Set by the worker when a new frame is ready to present.
    std::atomic<bool> frameReady{false};

    CrtParams params;
    std::atomic<float> bassLevel{0.0f};
    std::atomic<float> midLevel{0.0f};
    std::atomic<float> trebleLevel{0.0f};
    std::atomic<double> beatPosition{0.0};
    std::shared_ptr<const AudioVisualFrame> audioFrame; // Guarded by textLock.
    std::atomic<bool> beatKnown{false};
    juce::String currentLyricText;
    LyricRenderContext lyricContext;
    std::atomic<bool> animationActive{false};

    // Cached last rendered preview frame: when idle (transport stopped and
    // nothing changed) the preview just redraws this instead of re-rendering.
    juce::Image cachedFrame;
    int cachedW = 0, cachedH = 0;
    juce::String cachedText;
    CrtParams cachedParams;
    bool cachedFrameValid = false;
    juce::int64 lastAnimRenderMs = 0;
    juce::CriticalSection textLock;
    std::atomic<float> renderScale{0.5f};

    // Preview frames are rendered on a dedicated thread so the UI thread is
    // never blocked by a full software render. The UI thread only blits the
    // latest cached frame, which keeps slider drags (e.g. hue) responsive
    // even while the transport is playing and the preview is animating.
    std::thread renderThread;
    std::mutex renderMutex;
    std::condition_variable renderCV;
    bool renderRequested = false;
    bool renderThreadShouldExit = false;
    juce::CriticalSection frameLock;   // guards cachedFrame + cached* fields
    juce::CriticalSection paramLock;   // guards params
    std::atomic<int> previewSizeW{0};  // snapshotted on the message thread
    std::atomic<int> previewSizeH{0};
    static constexpr juce::int64 animationRenderIntervalMs = 66;

    void requestRender();
    void renderThreadEntry();
    void paintSoftware(juce::Graphics& g);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrtRenderer)
};
