#include "LyricPreview.h"
#include "FrameRenderer.h"
#include "Edition.h"
#include "PresetBlend.h"
#include "Transparency.h"

LyricPreview::LyricPreview()
{
    setOpaque(true);
    startTimerHz(frameRate.load());
    renderThread = std::thread([this] { renderThreadEntry(); });
}

LyricPreview::~LyricPreview()
{
    stopTimer();
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        renderThreadShouldExit = true;
        renderRequested = true;
    }
    renderCV.notify_all();
    if (renderThread.joinable())
        renderThread.join();
    cancelPendingUpdate(); // A frame the worker announced on its way out.
}

void LyricPreview::requestRender()
{
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        renderRequested = true;
    }
    renderCV.notify_one();
}

void LyricPreview::renderThreadEntry()
{
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(renderMutex);
            renderCV.wait(lock, [this] { return renderRequested || renderThreadShouldExit; });
            if (renderThreadShouldExit)
                return;
            renderRequested = false;
        }

        int compW = previewSizeW.load();
        int compH = previewSizeH.load();
        if (compW <= 0 || compH <= 0)
            continue;

        // Snapshot the current state so the render is consistent.
        juce::String text;
        LyricRenderContext context;
        {
            juce::CriticalSection::ScopedLockType lock(textLock);
            text = currentLyricText;
            context = lyricContext;
            context.audio = audioFrame;
        }
        context.beat = beatPosition.load();
        context.beatValid = beatKnown.load();
        context.frameRate = videoFrameRate.load();
        LookParams p;
        {
            juce::CriticalSection::ScopedLockType lock(paramLock);
            p = params;
        }
        float bass = bassLevel.load();
        float mid = midLevel.load();
        float treble = trebleLevel.load();
        bool anim = animationActive.load();
        bool texUpdate = textureNeedsUpdate.load();

        float scale = renderScale.load();
        int sw = std::max((int)(compW * scale), 1);
        int sh = std::max((int)(compH * scale), 1);

        bool needsRender = false;
        {
            juce::CriticalSection::ScopedLockType lock(frameLock);
            needsRender = !cachedFrameValid || cachedW != sw || cachedH != sh
                          || cachedText != text || !(cachedParams == p)
                          || texUpdate || anim;

            // Rate-limit animation-only re-renders: if the only reason to
            // redraw is the transport animating (nothing actually changed),
            // cap it at the frame rate so a slow preview frame can't keep the
            // machine saturated. Real changes (dirty flag, text/size/params)
            // still render at once.
            if (needsRender && anim && cachedFrameValid
                && !texUpdate && cachedText == text
                && cachedParams == p && cachedW == sw && cachedH == sh)
            {
                auto now = juce::Time::getMillisecondCounterHiRes();
                // (A little under one frame, so a timer tick that comes
                // slightly early does not skip its frame.)
                if (now - (double)lastAnimRenderMs < 750.0 / (double)frameRate.load())
                    needsRender = false;
            }
        }

        if (!needsRender)
            continue;

        auto nowMs = juce::Time::getMillisecondCounterHiRes();
        // The transport's time, as the export renders (setTransportTime);
        // without one, seconds since this preview was made, not since the
        // computer started: the look's clock is a float, and after days awake
        // the time since then moves in steps of a frame or more (static,
        // grain and shake then stutter).
        const double t = transportKnown.load() ? transportSeconds.load() : (nowMs - clockStart) * 0.001;

        int previewThreads = juce::jmin(4, (int)std::thread::hardware_concurrency());
        if (previewThreads < 1) previewThreads = 1;

        const double renderStart = juce::Time::getMillisecondCounterHiRes();
        juce::Image smallImg(juce::Image::ARGB, sw, sh, true, juce::SoftwareImageType());
        RenderCost cost;
        {
            RenderCost::sink() = &cost;
            juce::Graphics smallG(smallImg);
            // The text/shadow layer only depends on text, look and size, so
            // animated frames reuse it (per-thread cache, as export does).
            FrameRenderer::render(smallG, sw, sh, t, text, p,
                                bass, mid, treble,
                                scale, previewThreads, true, context);
            RenderCost::sink() = nullptr;
        }
        const double renderMs = juce::Time::getMillisecondCounterHiRes() - renderStart;
        busyMs.store(busyMs.load() + renderMs);
        // A slower frame counts at once (the rate drops straight away when the
        // look gets heavier); faster ones bring the average down gradually.
        const float average = averageRenderMs.load();
        averageRenderMs.store((float)renderMs >= average ? (float)renderMs : average + ((float)renderMs - average) * 0.2f);

        {
            juce::CriticalSection::ScopedLockType lock(frameLock);
            cachedFrame = smallImg;
            cachedW = sw;
            cachedH = sh;
            cachedText = text;
            cachedParams = p;
            cachedTransparent = PresetBlend::usesTransparency(p);
            cachedFrameValid = true;
            lastCost = cost;
            textureNeedsUpdate.store(false);
            lastAnimRenderMs = nowMs;
        }
        frameReady.store(true);

        // The message thread presents completed frames, at once (not at the
        // next timer tick). Calling Component::repaint from this worker can
        // race a closing editor; the async update is cancelled with it.
        triggerAsyncUpdate();
    }
}

void LyricPreview::handleAsyncUpdate()
{
    if (frameReady.exchange(false))
        repaint();
}

void LyricPreview::timerCallback()
{
    updateFrameRate();
    // Ask the worker for a frame (it skips unchanged ones) and present only
    // when a new frame has actually been produced.
    if (isShowing())
    {
        if (onFrame) onFrame();
        requestRender();
    }
    if (frameReady.exchange(false))
        repaint();
}

// Headroom: when a frame takes a small part of its interval, the render thread
// is idle most of the time, so frames can come more often. The rate steps up
// only while the faster rate would still keep the thread under 40% busy, and
// steps down once it is over 50% (the load meter's green range), so it does
// not flutter between two rates. A heavy look, or a high Preview quality on a
// large preview, stays at 15 frames a second.
void LyricPreview::updateFrameRate()
{
    const float renderMs = averageRenderMs.load();
    if (renderMs <= 0.0f) return;
    const int last = (int)std::size(frameRates) - 1;
    int index = 0;
    while (index < last && frameRates[index] < frameRate.load()) ++index;
    while (index < last && renderMs * (float)frameRates[index + 1] <= 400.0f) ++index;
    while (index > 0 && renderMs * (float)frameRates[index] > 500.0f) --index;
    if (frameRates[index] == frameRate.load()) return;
    frameRate.store(frameRates[index]);
    startTimerHz(frameRates[index]);
}

void LyricPreview::paint(juce::Graphics& g)
{
    auto b = getLocalBounds();
    previewSizeW.store(b.getWidth());
    previewSizeH.store(b.getHeight());
    paintSoftware(g);
}

void LyricPreview::resized()
{
    previewSizeW.store(getWidth());
    previewSizeH.store(getHeight());
    textureNeedsUpdate = true;
}

void LyricPreview::setLyricText(const juce::String& shown)
{
    const juce::String text = Edition::lyrics ? shown : juce::String(); // Audio Playground never draws words.
    {
        juce::CriticalSection::ScopedLockType lock(textLock);
        if (text == currentLyricText)
            return;
        currentLyricText = text;
        lyricContext = {};
    }
    textureNeedsUpdate = true;
}

void LyricPreview::setLyricFrame(const juce::String& text, const LyricRenderContext& context)
{
    juce::CriticalSection::ScopedLockType lock(textLock);
    if (currentLyricText == text && lyricContext == context)
        return;
    const bool newCue = lyricContext.cueIndex != context.cueIndex
                    || lyricContext.timed != context.timed || currentLyricText != text;
    // Snapshot text and cue phase together; the render worker must never see
    // a new word with the previous word's elapsed time for one frame.
    currentLyricText = text;
    lyricContext = context;
    // Stopped, a scrub within the cue must redraw too (no animation ticks).
    if (newCue || !animationActive.load())
        textureNeedsUpdate = true;
}

void LyricPreview::setParams(const LookParams& p)
{
    // Any change re-renders: the worker compares against the cached frame's params.
    juce::CriticalSection::ScopedLockType lock(paramLock);
    params = p;
}

void LyricPreview::setAudioData(float bass, float mid, float treble)
{
    bassLevel.store(bass);
    midLevel.store(mid);
    trebleLevel.store(treble);
}

void LyricPreview::setAnimationActive(bool active)
{
    if (animationActive == active)
        return;
    animationActive = active;
    if (!active)
        textureNeedsUpdate = true;
}

// ============================================================
// Software rendering - pixel-accurate GLSL re-implementation
// ============================================================

void LyricPreview::paintSoftware(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    if (bounds.isEmpty()) return;

    // Hand the render to the background thread; the UI thread only blits the
    // latest frame, so heavy software rendering can't block slider drags.
    requestRender();

    juce::Image frameToDraw;
    bool transparent = false;
    {
        juce::CriticalSection::ScopedLockType lock(frameLock);
        frameToDraw = cachedFrame;
        transparent = cachedTransparent;
    }

    // Transparent background: the frame is drawn over a checkerboard, so
    // looks are designed live for how they will sit over other footage.
    if (transparent && frameToDraw.isValid())
        Transparency::drawCheckerboard(g, bounds.toFloat());
    else
        g.fillAll(juce::Colours::black);

    if (frameToDraw.isValid())
    {
        g.setOpacity(1.0f);
        g.drawImage(frameToDraw, bounds.toFloat());
    }
}
