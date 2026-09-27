#include "CrtRenderer.h"
#include "PresetBlend.h"
#include "InkBloom.h"
#include "CutPaperStage.h"
#include "StyleLayout.h"
#include "LookModifiers.h"
#include "LetterStyle.h"
#include "AudioVisual.h"
#include "MaterialGlyphField.h"
#include <optional>
#include "MaterialMath.h"
#include <thread>
#include <deque>
#include <functional>
#include <algorithm>

static juce::String getFontName(int fontChoice)
{
    const juce::String fonts[] = {
        juce::Font::getDefaultSansSerifFontName(),
        "Courier",
        "American Typewriter",
        "Monaco",
        "Impact",
        "Georgia"
    };
    int idx = std::clamp(fontChoice, 0, 5);
    return fonts[idx];
}

std::shared_ptr<const CustomFontState> CrtRenderer::loadCustomFont(const juce::File& file)
{
    auto state = std::make_shared<CustomFontState>();
    state->file = file;
    state->key = file.getFullPathName() + ":"
               + juce::String(file.getLastModificationTime().toMilliseconds());
    juce::FileInputStream stream(file);
    const auto size = stream.getTotalLength();
    if (size > 0)
    {
        juce::HeapBlock<char> data((size_t)size);
        stream.read(data, (int)size);
        state->typeface = juce::Typeface::createSystemTypefaceFor(data, (int)size);
    }
    return state;
}

static juce::Font getCustomFont(const CustomFontState& state, float fontSize)
{
    if (state.typeface != nullptr)
        return juce::Font(juce::FontOptions(state.typeface).withHeight(fontSize));
    return juce::Font(juce::FontOptions(fontSize));
}

CrtRenderer::CrtRenderer()
{
    setOpaque(true);
    startTimerHz(15);
    renderThread = std::thread([this] { renderThreadEntry(); });
}

CrtRenderer::~CrtRenderer()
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
}

void CrtRenderer::requestRender()
{
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        renderRequested = true;
    }
    renderCV.notify_one();
}

void CrtRenderer::renderThreadEntry()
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
        CrtParams p;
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
            // cap it so a slow preview frame can't keep the machine saturated.
            // Real changes (dirty flag, text/size/params) still render at once.
            if (needsRender && anim && cachedFrameValid
                && !texUpdate && cachedText == text
                && cachedParams == p && cachedW == sw && cachedH == sh)
            {
                auto now = juce::Time::getMillisecondCounterHiRes();
                if (now - lastAnimRenderMs < animationRenderIntervalMs)
                    needsRender = false;
            }
        }

        if (!needsRender)
            continue;

        auto nowMs = juce::Time::getMillisecondCounterHiRes();
        float t = (float)(nowMs * 0.001);

        int previewThreads = juce::jmin(4, (int)std::thread::hardware_concurrency());
        if (previewThreads < 1) previewThreads = 1;

        juce::Image smallImg(juce::Image::ARGB, sw, sh, true);
        {
            juce::Graphics smallG(smallImg);
            // The text/shadow layer only depends on text, look and size, so
            // animated frames reuse it (per-thread cache, as export does).
            renderSoftwareFrame(smallG, sw, sh, t, text, p,
                                bass, mid, treble,
                                scale, previewThreads, true, context);
        }

        {
            juce::CriticalSection::ScopedLockType lock(frameLock);
            cachedFrame = smallImg;
            cachedW = sw;
            cachedH = sh;
            cachedText = text;
            cachedParams = p;
            cachedFrameValid = true;
            textureNeedsUpdate.store(false);
            lastAnimRenderMs = nowMs;
        }
        frameReady.store(true);

        // The message-thread timer presents completed frames. Calling
        // Component::repaint from this worker can race a closing editor.
    }
}

void CrtRenderer::timerCallback()
{
    // Ask the worker for a frame (it skips unchanged ones) and present only
    // when a new frame has actually been produced.
    if (isShowing())
        requestRender();
    if (frameReady.exchange(false))
        repaint();
}

void CrtRenderer::paint(juce::Graphics& g)
{
    auto b = getLocalBounds();
    previewSizeW.store(b.getWidth());
    previewSizeH.store(b.getHeight());
    paintSoftware(g);
}

void CrtRenderer::resized()
{
    previewSizeW.store(getWidth());
    previewSizeH.store(getHeight());
    textureNeedsUpdate = true;
}

void CrtRenderer::setLyricText(const juce::String& text)
{
    {
        juce::CriticalSection::ScopedLockType lock(textLock);
        if (text == currentLyricText)
            return;
        currentLyricText = text;
        lyricContext = {};
    }
    textureNeedsUpdate = true;
}

void CrtRenderer::setLyricFrame(const juce::String& text, const LyricRenderContext& context)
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

void CrtRenderer::setParams(const CrtParams& p)
{
    // Any change re-renders: the worker compares against the cached frame's params.
    juce::CriticalSection::ScopedLockType lock(paramLock);
    params = p;
}

void CrtRenderer::setAudioData(float bass, float mid, float treble)
{
    bassLevel.store(bass);
    midLevel.store(mid);
    trebleLevel.store(treble);
}

void CrtRenderer::setAnimationActive(bool active)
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

static float hwRandom(float x, float y)
{
    float val = std::sin(x * 12.9898f + y * 78.233f) * 43758.5453123f;
    return val - std::floor(val);
}

static float hwNoise2d(float x, float y)
{
    float ix = std::floor(x);
    float iy = std::floor(y);
    float fx = x - ix;
    float fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    float a = hwRandom(ix, iy);
    float b = hwRandom(ix + 1.0f, iy);
    float c = hwRandom(ix, iy + 1.0f);
    float d = hwRandom(ix + 1.0f, iy + 1.0f);

    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

// Block-quantized noise: sample once per `cell`-sized block, much cheaper for
// preview. cell <= 1.0f passes through with no overhead.
static float hwNoise2dQ(float x, float y, float cell)
{
    if (cell > 1.0f)
    {
        x = std::floor(x / cell) * cell;
        y = std::floor(y / cell) * cell;
    }
    return hwNoise2d(x, y);
}

static void hwHsv2rgb(float h, float s, float v, float& r, float& g, float& b)
{
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;

    if (h < 1.0f / 6.0f)       { r = c; g = x; b = 0; }
    else if (h < 2.0f / 6.0f)  { r = x; g = c; b = 0; }
    else if (h < 3.0f / 6.0f)  { r = 0; g = c; b = x; }
    else if (h < 4.0f / 6.0f)  { r = 0; g = x; b = c; }
    else if (h < 5.0f / 6.0f)  { r = x; g = 0; b = c; }
    else                         { r = c; g = 0; b = x; }

    r += m; g += m; b += m;
}

static void hwCrtWarp(float u, float v, float amount, float& outU, float& outV)
{
    float cx = u - 0.5f;
    float cy = v - 0.5f;
    float dist = cx * cx + cy * cy;
    outU = 0.5f + cx * (1.0f + dist * amount * 4.0f);
    outV = 0.5f + cy * (1.0f + dist * amount * 4.0f);
}

struct FloatRgb {
    std::vector<float> r, g, b;
    int w = 0, h = 0;

    void resize(int width, int height) { w = width; h = height; r.resize(w * h, 0.0f); g.resize(w * h, 0.0f); b.resize(w * h, 0.0f); }

    // Clamped bilinear footprint, shared by every channel lookup.
    struct Tap
    {
        int i00 = 0, i10 = 0, i01 = 0, i11 = 0;
        float fx = 0.0f, fy = 0.0f;
        bool valid = false;
    };

    Tap tapAt(float u, float v) const
    {
        Tap tap;
        if (w <= 0 || h <= 0 || r.empty()) return tap;
        u = std::clamp(u, 0.0f, 1.0f);
        v = std::clamp(v, 0.0f, 1.0f);
        float px = u * (float)(w - 1);
        float py = v * (float)(h - 1);
        int x0 = (int)px, y0 = (int)py;
        int x1 = std::min(x0 + 1, w - 1);
        int y1 = std::min(y0 + 1, h - 1);
        tap.fx = px - (float)x0; tap.fy = py - (float)y0;
        tap.i00 = y0 * w + x0; tap.i10 = y0 * w + x1;
        tap.i01 = y1 * w + x0; tap.i11 = y1 * w + x1;
        tap.valid = true;
        return tap;
    }

    static float channel(const std::vector<float>& c, const Tap& tap)
    {
        if (!tap.valid) return 0.0f;
        const float x0 = c[tap.i00] + (c[tap.i10] - c[tap.i00]) * tap.fx;
        const float x1 = c[tap.i01] + (c[tap.i11] - c[tap.i01]) * tap.fx;
        return x0 + (x1 - x0) * tap.fy;
    }

    void sampleBilinear(float u, float v, float& outR, float& outG, float& outB) const
    {
        const auto tap = tapAt(u, v);
        outR = channel(r, tap); outG = channel(g, tap); outB = channel(b, tap);
    }
    void sampleBilinearR(float u, float v, float& out) const { out = channel(r, tapAt(u, v)); }
    void sampleBilinearG(float u, float v, float& out) const { out = channel(g, tapAt(u, v)); }
    void sampleBilinearB(float u, float v, float& out) const { out = channel(b, tapAt(u, v)); }
};

// Coloured artwork keeps its hue in any palette (see MaterialPalette::dyeFor).
static void keepArtworkHue(FloatRgb& layer, const MaterialPalette& palette)
{
    for (size_t i = 0; i < layer.r.size(); ++i)
    {
        if (layer.r[i] == layer.g[i] && layer.g[i] == layer.b[i]) continue; // Neutral: unchanged.
        const auto mapped = palette.coverageFor({ layer.r[i], layer.g[i], layer.b[i] });
        layer.r[i] = mapped[0]; layer.g[i] = mapped[1]; layer.b[i] = mapped[2];
    }
}

static void textImageToFloatRgb(const juce::Image& img, FloatRgb& out)
{
    int w = img.getWidth(), h = img.getHeight();
    out.resize(w, h);
    // One bitmap lock and direct rows, instead of a lock per getPixelAt call.
    const juce::Image::BitmapData pixels(img, juce::Image::BitmapData::readOnly);
    jassert(pixels.pixelFormat == juce::Image::ARGB);
    for (int y = 0; y < h; ++y)
    {
        const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
        for (int x = 0; x < w; ++x)
        {
            const auto c = row[x].getUnpremultiplied(); // As Colour/getPixelAt reports it.
            int i = y * w + x;
            out.r[i] = (float)c.getRed() / 255.0f;
            out.g[i] = (float)c.getGreen() / 255.0f;
            out.b[i] = (float)c.getBlue() / 255.0f;
        }
    }
}

// Box-filter downsample used to compute preview glow/bloom cheaply.
static void downsampleBox(const FloatRgb& src, FloatRgb& dst, int factor)
{
    if (factor < 1) factor = 1;
    if (src.w <= 0 || src.h <= 0) { dst.resize(0, 0); return; }
    if (factor <= 1) { dst = src; return; }
    int dw = (src.w + factor - 1) / factor;
    int dh = (src.h + factor - 1) / factor;
    dst.resize(dw, dh);
    for (int y = 0; y < dh; ++y)
        for (int x = 0; x < dw; ++x)
        {
            int y0 = y * factor, y1 = std::min(y0 + factor, src.h);
            int x0 = x * factor, x1 = std::min(x0 + factor, src.w);
            float r = 0, g = 0, b = 0;
            int count = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx)
                {
                    int i = sy * src.w + sx;
                    r += src.r[i]; g += src.g[i]; b += src.b[i];
                    ++count;
                }
            int i = y * dw + x;
            dst.r[i] = r / (float)count;
            dst.g[i] = g / (float)count;
            dst.b[i] = b / (float)count;
        }
}

// Persistent workers shared by every render (preview, export, other plugin
// instances). Starting and joining threads for each of the 5-6 passes in a
// frame cost more than the rows themselves at preview sizes. The caller always
// works on its own batch too, so a busy pool can never stall a render.
class RowThreadPool
{
public:
    static RowThreadPool& instance()
    {
        static RowThreadPool pool;
        return pool;
    }

    void run(const std::function<void(int)>& fn, int height, int numThreads)
    {
        auto batch = std::make_shared<Batch>();
        batch->fn = &fn;
        batch->height = height;
        batch->rowsPerChunk = (height + numThreads - 1) / numThreads;
        batch->chunks = (height + batch->rowsPerChunk - 1) / batch->rowsPerChunk;
        const int helpers = juce::jmin(batch->chunks - 1, maximumWorkers());
        {
            const std::lock_guard<std::mutex> lock(mutex);
            while ((int)workers.size() < helpers)
                workers.emplace_back([this] { workerLoop(); });
            for (int i = 0; i < helpers; ++i)
                queue.push_back(batch);
        }
        wake.notify_all();
        work(*batch);
        std::unique_lock<std::mutex> lock(batch->mutex);
        batch->finished.wait(lock, [&] { return batch->completed == batch->chunks; });
    }

    ~RowThreadPool()
    {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            quit = true;
        }
        wake.notify_all();
        for (auto& worker : workers)
            worker.join();
    }

private:
    struct Batch
    {
        const std::function<void(int)>* fn = nullptr;
        int height = 0, rowsPerChunk = 1, chunks = 0;
        std::atomic<int> nextChunk { 0 };
        std::mutex mutex;
        std::condition_variable finished;
        int completed = 0;
    };

    static int maximumWorkers()
    {
        return juce::jmax(1, (int)std::thread::hardware_concurrency() - 1);
    }

    // Claims chunks until none are left. A chunk is only claimed while the
    // caller is still waiting, so the caller's function is always alive.
    static void work(Batch& batch)
    {
        for (;;)
        {
            const int chunk = batch.nextChunk.fetch_add(1);
            if (chunk >= batch.chunks) return;
            const int start = chunk * batch.rowsPerChunk;
            const int end = std::min(start + batch.rowsPerChunk, batch.height);
            for (int row = start; row < end; ++row)
                (*batch.fn)(row);
            const std::lock_guard<std::mutex> lock(batch.mutex);
            if (++batch.completed == batch.chunks)
                batch.finished.notify_all();
        }
    }

    void workerLoop()
    {
        for (;;)
        {
            std::shared_ptr<Batch> batch;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return quit || !queue.empty(); });
                if (quit) return;
                batch = std::move(queue.front());
                queue.pop_front();
            }
            work(*batch);
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::shared_ptr<Batch>> queue;
    std::vector<std::thread> workers;
    bool quit = false;
};

static int renderThreadCount(int maxThreads)
{
    int numThreads = (int)std::thread::hardware_concurrency();
    if (numThreads < 1) numThreads = 4;
    if (maxThreads > 0) numThreads = juce::jmin(numThreads, maxThreads);
    return numThreads;
}

template <typename RowFn>
static void runRowsParallel(const RowFn& fn, int height, int numThreads)
{
    if (numThreads < 2 || height < 2)
    {
        for (int py = 0; py < height; ++py)
            fn(py);
        return;
    }
    // Rows are independent, so any partition gives identical pixels.
    const std::function<void(int)> rowFunction = std::cref(fn);
    RowThreadPool::instance().run(rowFunction, height, numThreads);
}

// Box glow of 7x7 bilinear taps. Bilinear sampling factors into an x and a y
// interpolation with per-axis clamping, so the 49-tap grid is computed exactly
// as a 7-tap horizontal pass followed by a 7-tap vertical pass.
// Samples each side of a blur tap line so neighbouring taps stay within about
// a pixel: 3 at small radii (the original kernel), more as the radius grows,
// so a large glow or bloom never breaks into visible stripes.
static int blurHalfTaps(float reach, int size)
{
    return juce::jlimit(3, 48, (int)std::ceil(std::abs(reach) * (float)size / 1.25f));
}

// Separable blur with `weight(x)` over x in [-1, 1] (the kernel's reach).
// `reachX`/`reachY` are the kernel half-widths in normalized UV.
template <typename Weight>
static void separableBlur(const FloatRgb& src, FloatRgb& dst, float reachX, float reachY,
                          const Weight& weight, int numThreads)
{
    // A very soft blur loses nothing on a smaller copy; callers sample the
    // result in UV, so it may come back smaller than the source.
    const int factor = (int)std::floor(juce::jmax(std::abs(reachX) * (float)src.w,
                                                  std::abs(reachY) * (float)src.h) / 24.0f);
    if (factor > 1 && src.w / factor >= 8 && src.h / factor >= 8)
    {
        FloatRgb small;
        downsampleBox(src, small, factor);
        separableBlur(small, dst, reachX, reachY, weight, numThreads);
        return;
    }
    const int sw = src.w, sh = src.h;
    dst.resize(sw, sh);
    if (sw <= 0 || sh <= 0) return;

    struct Tap { int i0, i1; float f, w; };
    const auto makeTap = [](float coordinate, int size, float w)
    {
        const float p = std::clamp(coordinate, 0.0f, 1.0f) * (float)(size - 1);
        const int i0 = (int)p;
        return Tap { i0, std::min(i0 + 1, size - 1), p - (float)i0, w };
    };
    const int kx = blurHalfTaps(reachX, sw), ky = blurHalfTaps(reachY, sh);
    std::vector<float> wx((size_t)(2 * kx + 1)), wy((size_t)(2 * ky + 1));
    float sumX = 0.0f, sumY = 0.0f;
    for (int i = -kx; i <= kx; ++i) sumX += wx[(size_t)(i + kx)] = weight((float)i / (float)kx);
    for (int j = -ky; j <= ky; ++j) sumY += wy[(size_t)(j + ky)] = weight((float)j / (float)ky);

    // Horizontal pass.
    const int nx = 2 * kx + 1;
    std::vector<Tap> xTaps((size_t)sw * (size_t)nx);
    for (int px = 0; px < sw; ++px)
        for (int i = -kx; i <= kx; ++i)
            xTaps[(size_t)px * nx + (size_t)(i + kx)] = makeTap((float)px / (float)sw + reachX * (float)i / (float)kx,
                                                                sw, wx[(size_t)(i + kx)] / sumX);
    FloatRgb rows;
    rows.resize(sw, sh);
    runRowsParallel([&](int y)
    {
        const int off = y * sw;
        for (int px = 0; px < sw; ++px)
        {
            float sr = 0, sg = 0, sb = 0;
            for (int k = 0; k < nx; ++k)
            {
                const auto& tap = xTaps[(size_t)px * nx + (size_t)k];
                const int a = off + tap.i0, b = off + tap.i1;
                sr += (src.r[a] + (src.r[b] - src.r[a]) * tap.f) * tap.w;
                sg += (src.g[a] + (src.g[b] - src.g[a]) * tap.f) * tap.w;
                sb += (src.b[a] + (src.b[b] - src.b[a]) * tap.f) * tap.w;
            }
            rows.r[off + px] = sr; rows.g[off + px] = sg; rows.b[off + px] = sb;
        }
    }, sh, numThreads);

    // Vertical pass over the horizontal result.
    const int ny = 2 * ky + 1;
    runRowsParallel([&](int py)
    {
        std::vector<Tap> yTaps((size_t)ny);
        for (int j = -ky; j <= ky; ++j)
            yTaps[(size_t)(j + ky)] = makeTap((float)py / (float)sh + reachY * (float)j / (float)ky,
                                              sh, wy[(size_t)(j + ky)] / sumY);
        const int off = py * sw;
        for (int px = 0; px < sw; ++px)
        {
            float sr = 0, sg = 0, sb = 0;
            for (const auto& tap : yTaps)
            {
                const int a = tap.i0 * sw + px, b = tap.i1 * sw + px;
                sr += (rows.r[a] + (rows.r[b] - rows.r[a]) * tap.f) * tap.w;
                sg += (rows.g[a] + (rows.g[b] - rows.g[a]) * tap.f) * tap.w;
                sb += (rows.b[a] + (rows.b[b] - rows.b[a]) * tap.f) * tap.w;
            }
            dst.r[off + px] = sr; dst.g[off + px] = sg; dst.b[off + px] = sb;
        }
    }, sh, numThreads);
}

// Box glow reaching 3 radii each way.
static void computeGlowFloat(const FloatRgb& src, FloatRgb& dst, float glowRadius, int numThreads)
{
    separableBlur(src, dst, 3.0f * glowRadius, 3.0f * glowRadius, [](float) { return 1.0f; }, numThreads);
}

// Gaussian bloom (sigma 1.5 radii) reaching 3 radii; vertically 0.7 as far.
static void computeBloomFloat(const FloatRgb& src, FloatRgb& dst, float bloomRadius, int numThreads)
{
    separableBlur(src, dst, 3.0f * bloomRadius, 3.0f * bloomRadius * 0.7f,
                  [](float x) { return std::exp(-0.5f * (x * 2.0f) * (x * 2.0f)); }, numThreads);
}

juce::Font CrtRenderer::createTextFont(const CrtParams& params, float fontSize)
{
    const auto& custom = params.fontChoice >= 6 ? params.customFont : nullptr;
    auto font = custom != nullptr
        ? getCustomFont(*custom, fontSize)
        : juce::Font(juce::FontOptions(getFontName(params.fontChoice), fontSize, juce::Font::plain));
    font.setHorizontalScale(1.0f + params.tracking * 0.005f);
    return font;
}

juce::Image CrtRenderer::renderTextToImage(const juce::String& text, int width, int height,
                                             const CrtParams& params)
{
    juce::Image img(juce::Image::ARGB, width, height, true);
    juce::Graphics g(img);
    g.fillAll(juce::Colours::black);
    drawPlainLyrics(g, text, width, height, params);
    return img;
}

void CrtRenderer::drawPlainLyrics(juce::Graphics& g, const juce::String& text, int width, int height,
                                  const CrtParams& params)
{
    if (text.isNotEmpty())
    {
        float fontSize = params.textSize * ((float)height / 700.0f);
        const auto font = createTextFont(params, fontSize);
        g.setFont(font);
        float tb = juce::jmax(0.1f, params.textBrightness);
        g.setColour(juce::Colours::white.withAlpha(tb));

        // Handle line spacing for multiline text
        auto lines = juce::StringArray::fromLines(text);
        if (lines.size() > 1)
        {
            float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
            float startY = (float)height * 0.5f - totalHeight * 0.5f;
            float lineH = fontSize * params.lineSpacing;
            for (int i = 0; i < lines.size(); ++i)
            {
                float y = startY + (float)i * lineH;
                g.drawText(lines[i], 0, (int)y, width, (int)lineH,
                           juce::Justification::centred, false);
            }
        }
        else
        {
            g.drawText(text, juce::Rectangle<int>(0, 0, width, height), juce::Justification::centred, false);
        }
    }
}

void CrtRenderer::paintSoftware(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    if (bounds.isEmpty()) return;

    g.fillAll(juce::Colours::black);

    // Hand the render to the background thread; the UI thread only blits the
    // latest frame, so heavy software rendering can't block slider drags.
    requestRender();

    juce::Image frameToDraw;
    {
        juce::CriticalSection::ScopedLockType lock(frameLock);
        frameToDraw = cachedFrame;
    }

    if (frameToDraw.isValid())
    {
        g.setOpacity(1.0f);
        g.drawImage(frameToDraw, bounds.toFloat());
    }
}

void CrtRenderer::renderSoftwareFrame(juce::Graphics& g, int width, int height,
                                       double timeSeconds, const juce::String& text,
                                       const CrtParams& params,
                                       float bass, float mid, float treble,
                                       float previewQuality,
                                       int maxThreads,
                                       bool useTextCache,
                                       const LyricRenderContext& context)
{
    juce::Rectangle<int> bounds(0, 0, width, height);
    if (bounds.isEmpty()) return;

    if (params.blendBank != nullptr)
    {
        const auto segment = PresetBlend::resolve(params);
        const float position = segment.fraction;
        // Ease both ends so automation can park on a verse/chorus slot without
        // a hard velocity change. No time-based smoothing: seeking is exact.
        const float eased = position * position * position * (position * (position * 6.0f - 15.0f) + 10.0f);
        // Scenes are rendered straight to images and composited from those;
        // no intermediate full-frame copies.
        const auto scene = [&](const CrtParams& look)
        {
            return renderLookImage(width, height, context.timed ? context.timelineTime : timeSeconds, text, look,
                                   bass, mid, treble, previewQuality, maxThreads, useTextCache, context);
        };
        const auto present = [&](const juce::Image& image)
        {
            g.setOpacity(1.0f);
            g.drawImage(image, bounds.toFloat());
        };
        if (position <= 0.0f || position >= 1.0f
            || (segment.transition == PresetTransition::blend && segment.first == segment.second))
        {
            present(scene(position >= 1.0f ? segment.second : segment.first));
            return;
        }
        if (segment.transition == PresetTransition::blend && segment.first.fontChoice == segment.second.fontChoice)
        {
            present(scene(PresetBlend::interpolate(segment.first, segment.second, eased)));
            return;
        }

        auto firstLook = segment.first, secondLook = segment.second;
        if (segment.transition == PresetTransition::blend)
        {
            // Fonts cannot interpolate numerically; dissolve glyphs while all
            // numeric settings still move continuously between the two looks.
            firstLook = secondLook = PresetBlend::interpolate(segment.first, segment.second, eased);
            firstLook.fontChoice = segment.first.fontChoice;
            secondLook.fontChoice = segment.second.fontChoice;
        }
        const auto first = scene(firstLook);
        const auto second = scene(secondLook);
        if (segment.transition == PresetTransition::swipe)
        {
            // A weighted push: accelerate, carry through, then gently settle.
            const int displacement = juce::roundToInt(eased * (float)width);
            g.drawImageAt(first, -displacement, 0);
            g.drawImageAt(second, width - displacement, 0);
        }
        else if (segment.transition == PresetTransition::tear)
        {
            // Tape tear: the picture is torn into horizontal strips like a
            // chewed VHS tape. Each strip flips to the next look at its own
            // moment, and is dragged sideways, with a colour-fringed edge, as
            // it passes through the tear. Strips come from fixed seeds and the
            // Blend position alone, so seeking and export agree.
            const float strength = juce::jlimit(0.0f, 1.0f, segment.amount);
            const auto hash = [](uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
                                               v *= 0x846ca68bU; return v ^ (v >> 16); };
            const auto unit = [&](uint32_t v) { return (float)(hash(v) & 0xffffU) / 65535.0f; };
            // Strip boundaries on a 720-row reference, uneven heights.
            std::vector<int> edges { 0 };
            for (uint32_t k = 0; edges.back() < 720; ++k)
                edges.push_back(edges.back() + 6 + (int)(unit(k * 31U + 7U) * 46.0f));
            const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
            juce::Image torn(juce::Image::ARGB, width, height, true);
            juce::Image::BitmapData pixels(torn, juce::Image::BitmapData::writeOnly);
            runRowsParallel([&](int y)
            {
                const int referenceY = y * 720 / height;
                const auto strip = (uint32_t)(std::upper_bound(edges.begin(), edges.end(), referenceY) - edges.begin());
                // When this strip switches (spread over the middle 80%).
                const float moment = 0.1f + 0.8f * unit(strip * 2654435761U + 11U);
                const float distance = (eased - moment) / 0.16f;
                const float pull = std::exp(-distance * distance) * strength;
                const float side = unit(strip * 97U + 3U) < 0.5f ? -1.0f : 1.0f;
                const int shift = juce::roundToInt(side * pull * (0.06f + 0.22f * unit(strip * 13U + 5U)) * (float)width);
                const int fringe = juce::roundToInt(pull * 0.012f * (float)width) + (pull > 0.05f ? 1 : 0);
                const bool next = eased >= moment;
                const auto& source = next ? secondPixels : firstPixels;
                const auto* row = reinterpret_cast<const juce::PixelARGB*>(source.getLinePointer(y));
                auto* outRow = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
                const auto at = [&](int x) { return row[((x % width) + width) % width].getUnpremultiplied(); };
                // A torn edge: the strip's top rows flare and lose sync.
                const float flare = pull * (referenceY - edges[strip - 1] < 3 ? 0.55f : 0.0f);
                for (int x = 0; x < width; ++x)
                {
                    const int sx = x + shift;
                    const auto centre = at(sx);
                    auto r = (float)at(sx + fringe).getRed(), gr = (float)centre.getGreen(), b = (float)at(sx - fringe).getBlue();
                    r += (255.0f - r) * flare; gr += (255.0f - gr) * flare; b += (255.0f - b) * flare;
                    outRow[x].setARGB(255, (uint8_t)juce::jlimit(0.0f, 255.0f, r), (uint8_t)juce::jlimit(0.0f, 255.0f, gr),
                                      (uint8_t)juce::jlimit(0.0f, 255.0f, b));
                }
            }, height, renderThreadCount(maxThreads));
            g.drawImageAt(torn, 0, 0);
        }
        else if (segment.transition == PresetTransition::blend)
        {
            g.drawImageAt(first, 0, 0);
            const juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(eased);
            g.drawImageAt(second, 0, 0);
        }
        else
        {
            // The two looks crossfade underneath a detuned channel: faint snow
            // over the whole frame, with fully opaque static only in glitched
            // horizontal bars. Everything is seeded from song time so preview,
            // export and a seek back to the same frame agree.
            const double timeline = context.timed ? context.timelineTime : timeSeconds;
            const auto tick = (uint32_t)std::fmod(std::abs(timeline) * 30.0, 4294967295.0);
            const float envelope = std::sin(position * juce::MathConstants<float>::pi);
            // Static opacity (the node's amount) scales the snow and the bars.
            const float staticOpacity = juce::jlimit(0.0f, 1.0f, segment.amount);
            const float snow = 0.16f * juce::jmin(1.0f, envelope * 4.0f) * staticOpacity;
            const float barChance = 0.34f * envelope * std::sqrt(envelope);
            const auto hash = [](uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
                                               v *= 0x846ca68bU; return v ^ (v >> 16); };
            const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
            juce::Image channel(juce::Image::ARGB, width, height, true);
            juce::Image::BitmapData pixels(channel, juce::Image::BitmapData::writeOnly);
            // Every row depends only on its y, x and the tick: rows run in parallel.
            runRowsParallel([&](int y)
            {
                const int referenceY = y * 720 / height;
                // Bars are built from uneven row bands; neighbouring hits merge
                // into thicker tears. Some only cover part of the scanline.
                const uint32_t band = (uint32_t)(referenceY / (18 + (int)(hash(tick * 7919U) % 30U)));
                const auto barSeed = hash(band * 2654435761U ^ tick);
                const bool bar = (float)(barSeed % 1000U) / 1000.0f < barChance;
                const int barStart = bar && (barSeed & 0x10000U) ? (int)((barSeed >> 20) % (uint32_t)width) : 0;
                const int barEnd = bar ? ((barSeed & 0x20000U) ? juce::jmin(width, barStart + width / 3
                                              + (int)((barSeed >> 8) % (uint32_t)juce::jmax(1, width / 2))) : width) : 0;
                const int shift = juce::roundToInt(((int)(hash((uint32_t)(referenceY / 14) ^ tick) % 101) - 50)
                                                       * envelope * width / (bar ? 400.0f : 1000.0f));
                const auto* firstRow = reinterpret_cast<const juce::PixelARGB*>(firstPixels.getLinePointer(y));
                const auto* secondRow = reinterpret_cast<const juce::PixelARGB*>(secondPixels.getLinePointer(y));
                auto* outRow = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
                for (int x = 0; x < width; ++x)
                {
                    const auto seed = hash((uint32_t)(x * 1280 / width) + (uint32_t)referenceY * 1280U + tick * 1664525U);
                    const float noise = (float)(seed & 255U) / 255.0f;
                    const auto colour = juce::Colour::fromFloatRGBA(noise, noise, noise, 1.0f);
                    const int sourceX = (x + shift + width) % width;
                    const auto scene = juce::Colour(firstRow[sourceX].getUnpremultiplied())
                                           .interpolatedWith(juce::Colour(secondRow[sourceX].getUnpremultiplied()), eased);
                    const bool inBar = x >= barStart && x < barEnd;
                    outRow[x] = scene.interpolatedWith(colour, inBar ? staticOpacity : snow).getPixelARGB();
                }
            }, height, renderThreadCount(maxThreads));
            g.drawImageAt(channel, 0, 0);
        }
        return;
    }

    g.setOpacity(1.0f);
    g.drawImage(renderLookImage(width, height, timeSeconds, text, params, bass, mid, treble,
                                previewQuality, maxThreads, useTextCache, context),
                bounds.toFloat());
}

// Posed layout (automatic with Cut-Paper). Draws the lyric layer with each word moved from
// its place in the centred CRT line (amount 0) to its Cut-Paper stage pose
// (amount 1): position, angle and size interpolate, so snapshots can blend
// words smoothly between the two layouts. Outgoing words fade in with amount.
static void drawPosedLyrics(juce::Graphics& g, int width, int height, const juce::String& text,
                            const CrtParams& params, const PosedLayout& layout, float alpha,
                            const LetterStyle::Frame& frame, std::vector<LetterStyle::LetterShape>* shapes,
                            juce::Graphics* matte = nullptr, const LetterStyle::Frame* leaving = nullptr,
                            std::vector<LetterStyle::LetterShape>* leavingShapes = nullptr)
{
    const bool letters = LetterStyle::active(params);
    int lastPiece = -1, lastLeavingPiece = -1;
    for (const auto& word : layout.words)
        (word.outgoing ? lastLeavingPiece : lastPiece) = juce::jmax(word.outgoing ? lastLeavingPiece : lastPiece, word.piece);
    const float amount = juce::jlimit(0.0f, 1.0f, params.effects.layoutPose);
    const float unit = (float)height / 700.0f;
    const float fontSize = params.textSize * unit;
    const auto lineFont = CrtRenderer::createTextFont(params, fontSize);

    // Advance-centre of every token in the centred layout, matching how the
    // regular text layer places lines (see renderTextToImage).
    struct Point { float x = 0, y = 0; };
    std::vector<Point> tokens;
    auto lines = juce::StringArray::fromLines(text);
    const bool spaced = lines.size() > 1;
    if (!spaced) lines = juce::StringArray(text);
    const float lineH = fontSize * params.lineSpacing;
    const float startY = (float)height * 0.5f - lineH * (float)lines.size() * 0.5f;
    for (int li = 0; li < lines.size(); ++li)
    {
        const auto& line = lines[li];
        const float centreY = spaced ? (float)(int)(startY + (float)li * lineH) + (float)(int)lineH * 0.5f
                                     : (float)height * 0.5f;
        const float startX = ((float)width - juce::GlyphArrangement::getStringWidth(lineFont, line)) * 0.5f;
        for (int i = 0; i < line.length();)
        {
            if (juce::CharacterFunctions::isWhitespace(line[i])) { ++i; continue; }
            int end = i;
            while (end < line.length() && !juce::CharacterFunctions::isWhitespace(line[end])) ++end;
            const float x0 = startX + juce::GlyphArrangement::getStringWidth(lineFont, line.substring(0, i));
            const float w = juce::GlyphArrangement::getStringWidth(lineFont, line.substring(i, end));
            tokens.push_back({ x0 + w * 0.5f, centreY });
            i = end;
        }
    }
    const int tokenCount = (int)tokens.size();
    const int groupSize = juce::jmax(1, (tokenCount + 31) / 32);
    const auto restOf = [&](int piece)
    {
        const int first = juce::jmin(tokenCount - 1, piece * groupSize);
        const int last = juce::jmin(tokenCount - 1, first + groupSize - 1);
        if (first < 0) return Point { (float)width * 0.5f, (float)height * 0.5f };
        if (tokens[(size_t)first].y != tokens[(size_t)last].y) return tokens[(size_t)first];
        return Point { (tokens[(size_t)first].x + tokens[(size_t)last].x) * 0.5f, tokens[(size_t)first].y };
    };

    for (const auto& word : layout.words)
    {
        const auto& glyph = *word.glyph;
        const float glyphWidth = (float)glyph.width;
        // Stage position of the glyph box centre (the pose places the ink centre).
        const float offsetX = glyphWidth * 0.5f - (glyph.left + glyph.right) * 0.5f * glyphWidth;
        const float offsetY = 350.0f - (glyph.top + glyph.bottom) * 0.5f * 700.0f;
        const float stageX = word.x + (offsetX * word.cosine - offsetY * word.sine) * word.scale;
        const float stageY = word.y + (offsetX * word.sine + offsetY * word.cosine) * word.scale;
        juce::Point<float> posed { (float)width * 0.5f + stageX * unit, (float)height * 0.5f + stageY * unit };
        const float posedScale = word.scale * unit;

        juce::Point<float> centre = posed;
        float scale = posedScale, angle = word.angle, wordAlpha = word.alpha;
        if (word.outgoing)
            wordAlpha *= amount;
        else
        {
            const auto rest = restOf(word.piece);
            const float restScale = params.textSize / juce::jmax(1.0f, glyph.textSize) * unit;
            centre = { rest.x + (posed.x - rest.x) * amount, rest.y + (posed.y - rest.y) * amount };
            scale = restScale + (posedScale - restScale) * amount;
            angle = word.angle * amount;
            wordAlpha = 1.0f + (word.alpha - 1.0f) * amount;
        }
        if (wordAlpha <= 0.0f) continue;
        const auto toImage = juce::AffineTransform::translation(-glyphWidth * 0.5f, -350.0f)
                                 .scaled(scale).rotated(angle).translated(centre);
        if (letters)
        {
            // Leaving words keep their own cue's letters (a resolved Decode
            // stays resolved, Ransom keeps its fonts) and carry their vines.
            auto wordFrame = word.outgoing && leaving != nullptr ? *leaving : frame;
            wordFrame.wordOffset = word.piece;
            wordFrame.cueWords = (word.outgoing ? lastLeavingPiece : lastPiece) + 1;
            LetterStyle::drawLine(g, word.text, CrtRenderer::createTextFont(params, glyph.textSize),
                                  { 0.0f, 0.0f, glyphWidth, 700.0f }, toImage,
                                  juce::Colours::white.withAlpha(alpha * wordAlpha),
                                  wordFrame,
                                  word.outgoing && leaving == nullptr ? word.piece + 1000 : word.piece,
                                  !word.outgoing && word.piece == lastPiece,
                                  word.outgoing ? leavingShapes : shapes, matte);
            continue;
        }
        const juce::Graphics::ScopedSaveState save(g);
        g.addTransform(toImage);
        g.setFont(CrtRenderer::createTextFont(params, glyph.textSize));
        g.setColour(juce::Colours::white.withAlpha(alpha * wordAlpha));
        g.drawText(word.text, juce::Rectangle<float>(0.0f, 0.0f, glyphWidth, 700.0f),
                   juce::Justification::centred, false);
    }
}

// The centred lyric lines (as renderTextToImage places them), drawn letter by
// letter with the letter effects of LetterStyle.
static void drawStyledLyrics(juce::Graphics& g, int width, int height, const juce::String& text,
                             const CrtParams& params, float alpha, const LetterStyle::Frame& frame,
                             std::vector<LetterStyle::LetterShape>* shapes, juce::Graphics* matte = nullptr)
{
    if (text.isEmpty()) return;
    const float fontSize = params.textSize * ((float)height / 700.0f);
    const auto font = CrtRenderer::createTextFont(params, fontSize);
    const auto colour = juce::Colours::white.withAlpha(alpha);
    auto lines = juce::StringArray::fromLines(text);
    if (lines.size() > 1)
    {
        const float lineH = fontSize * params.lineSpacing;
        const float startY = (float)height * 0.5f - lineH * (float)lines.size() * 0.5f;
        auto lineFrame = frame;
        lineFrame.cueWords = LetterStyle::wordsIn(text);
        for (int i = 0; i < lines.size(); ++i)
        {
            LetterStyle::drawLine(g, lines[i], font,
                                  { 0.0f, (float)(int)(startY + (float)i * lineH), (float)width, (float)(int)lineH },
                                  {}, colour, lineFrame, i, i == lines.size() - 1, shapes, matte);
            lineFrame.wordOffset += LetterStyle::wordsIn(lines[i]);
        }
    }
    else
        LetterStyle::drawLine(g, text, font, { 0.0f, 0.0f, (float)width, (float)height }, {}, colour, frame, 0, true,
                              shapes, matte);
}

// Renders one look (no blend bank) to a new opaque image.
// Typography > Auto wrap: long lines break onto rows that fit 80% of the
// visible frame width, and the type shrinks if the rows still do not fit, as
// on the Cut-Paper stage. A line that already fits is left untouched.
static juce::String wrapToFrame(const juce::String& text, CrtParams& params, int width, int height)
{
    if (params.effects.autoWrap < 0.5f || text.trim().isEmpty()) return text;
    const float zoom = juce::jmax(1.0f, params.cameraZoom);
    const float available = (float)width * 0.8f / zoom;
    const float fontSize = params.textSize * ((float)height / 700.0f);
    const auto font = CrtRenderer::createTextFont(params, fontSize);
    const auto widthOf = [&font](const juce::String& s) { return juce::GlyphArrangement::getStringWidth(font, s); };
    juce::StringArray rows;
    float widest = 0.0f;
    for (const auto& line : juce::StringArray::fromLines(text))
    {
        auto words = juce::StringArray::fromTokens(line, " \t", "");
        words.removeEmptyStrings();
        juce::String row;
        for (const auto& word : words)
        {
            const auto candidate = row.isEmpty() ? word : row + " " + word;
            if (row.isNotEmpty() && widthOf(candidate) > available)
            {
                rows.add(row);
                widest = juce::jmax(widest, widthOf(row));
                row = word;
            }
            else
                row = candidate;
        }
        rows.add(row);
        widest = juce::jmax(widest, widthOf(row));
    }
    const float lineHeight = fontSize * juce::jmax(0.5f, params.lineSpacing);
    const float fit = juce::jmin(1.0f, available / juce::jmax(1.0f, widest),
                                 (float)height * 0.63f / zoom / juce::jmax(1.0f, lineHeight * (float)rows.size()));
    params.textSize *= fit;
    return rows.size() > 1 || fit < 1.0f ? rows.joinIntoString("\n") : text;
}

juce::Image CrtRenderer::renderLookImage(int width, int height,
                                         double timeSeconds, const juce::String& cueText,
                                         const CrtParams& lookParams,
                                         float bass, float mid, float treble,
                                         float previewQuality,
                                         int maxThreads,
                                         bool useTextCache,
                                         const LyricRenderContext& context)
{
    // Look modifiers (repetition, beat choreography) adjust this look's
    // numbers for this frame only; host parameters are never touched.
    CrtParams params = lookParams;
    // Bypassed Creative Effects are muted first (their modifiers included).
    applyBypass(params);
    // Audio response > Spectrum is retired: every look uses the former
    // default, half steady and half audio-shaped (Intensity sets the depth).
    params.spectrumInfluence = 0.5f;
    // Rows and fit come from the look before per-frame modifiers, so beat or
    // repetition size pulses still pulse (and never reflow the rows).
    // The fitted size goes in first, so a pulse is not lost to the size
    // control's upper limit.
    const juce::String text = wrapToFrame(cueText, params, width, height);
    LookModifiers::apply(params, context);
    // Effects combine automatically as soon as they are both on (the old
    // Style mix controls are retired): Cut-Paper poses the CRT lyric in step
    // with its paper, so partial blends line up; the CRT texture reaches the
    // materials, in the amounts its own controls set; and the lyric glow
    // stains Watercolor, in proportion to Glow.
    params.effects.layoutPose = juce::jlimit(0.0f, 1.0f, params.effects.cutAmount);
    params.effects.signalOverMaterials = 1.0f;
    params.effects.inkGlowStain = 1.0f;
    const bool materialOnly = params.effects.inkAmount >= 1.0f || params.effects.cutAmount >= 1.0f;
    float t = (float)((params.effects.inkAmount > 0.0f || params.effects.cutAmount > 0.0f) && context.timed
                       ? context.timelineTime : timeSeconds);

    // The preview's raster dimensions have already been reduced by this scale.
    // Quality changes the sampling budget, never the position or footprint of
    // an effect. Export uses 1.0 and retains the full-resolution appearance.
    const float quality = juce::jlimit(0.05f, 1.0f, previewQuality);
    bool preview = quality < 0.999f;
    int blurDown = 1;
    if (preview)
    {
        // Do not shrink an already-small preview into a handful of blur pixels.
        const int maxDownsample = juce::jmax(1, juce::jmin(width, height) / 64);
        blurDown = juce::jlimit(1, maxDownsample, juce::roundToInt(1.0f / quality));
    }

    // Apply per-band sensitivity and spectrum influence
    float adjBass = bass * params.bassSens;
    float adjMid = mid * params.midSens;
    float adjTreble = treble * params.trebleSens;
    float specBass = adjBass + (1.0f - adjBass) * (1.0f - params.spectrumInfluence);
    float specMid = adjMid + (1.0f - adjMid) * (1.0f - params.spectrumInfluence);
    float specTreble = adjTreble + (1.0f - adjTreble) * (1.0f - params.spectrumInfluence);

    const int numThreads = renderThreadCount(maxThreads);

    // Text layer cache (used by export): the shadow + text rasterization only
    // depends on text, params and size - not on time or audio. Reuse it while
    // nothing changed so consecutive frames skip font rendering + shadow blur.
    // Each exporter/preview worker gets an independent cache. Plugin instances
    // can render concurrently in one DAW process without racing over a single
    // global text buffer.
    static thread_local juce::String cacheText;
    static thread_local CrtParams cacheParams;
    static thread_local int cacheW = 0, cacheH = 0;
    static thread_local float cacheQuality = 1.0f;
    static thread_local FloatRgb cacheShadowRgb;
    static thread_local FloatRgb cacheTextRgb;
    static thread_local bool cacheNeedShadow = false;
    static thread_local bool cacheValid = false;
    static thread_local juce::String cacheFontKey;
    const auto& customFont = params.fontChoice >= 6 ? params.customFont : nullptr;
    const juce::String fontKey = customFont != nullptr ? customFont->key : juce::String();
    const auto& effects = params.effects;
    const juce::String materialFontKey = params.customFont != nullptr ? params.customFont->key : juce::String();

    // Shared Layout & Motion stage: staged once, drawn by Cut-Paper and, with
    // Posed layout, by the CRT text layer.
    const bool posedText = effects.layoutPose > 0.0f;
    std::optional<PosedLayout> posedLayout;
    if (posedText || effects.cutAmount > 0.0f)
        posedLayout = PosedLayout::stage(text, params, context, width, height, bass, treble, materialFontKey);
    // Posed words move with cue time, which the text cache does not key on.
    // Letter effects animate with cue time and beat, too.
    const bool styledLetters = LetterStyle::active(params);
    const LetterStyle::Frame letterFrame { params, context, bass, treble };
    // The previous cue, as its words leave a posed stage.
    auto leavingContext = context;
    leavingContext.cueIndex = context.previousCueIndex;
    leavingContext.elapsed = context.previousDuration + context.elapsed;
    leavingContext.duration = context.previousDuration;
    leavingContext.previousText = {};
    leavingContext.previousCueIndex = -1;
    const LetterStyle::Frame leavingFrame { params, leavingContext, bass, treble };
    const bool visualize = context.audio != nullptr && AudioVisual::active(params.effects);
    useTextCache = useTextCache && !posedText && !styledLetters && !visualize;

    // Materials lay their own glow and bloom (MaterialLight), so the CRT
    // text/glow passes only run when the CRT surface shows.
    // The shadow falls on the materials' paper too, so it is built even
    // when a material replaces the CRT surface.
    const bool needTextLayer = !materialOnly || params.shadowBrightness > 0.01f;
    // Thread-local caches never keep a typeface alive: compare the look
    // without its font pointer, plus the font's key.
    auto cacheKey = params;
    cacheKey.customFont.reset();

    bool cacheHit = useTextCache && cacheValid
                    && cacheFontKey == fontKey
                    && cacheW == width && cacheH == height
                    && cacheQuality == quality
                    && cacheText == text
                    && cacheParams == cacheKey;

    bool needShadow = params.shadowBrightness > 0.01f;
    FloatRgb shadowRgb;
    FloatRgb textRgb;
    FloatRgb growthRgb;
    FloatRgb vineRgb; // Living Letters vines alone: the source of their glow.
    FloatRgb vizRgb;

    if (!needTextLayer)
    {
        // Materials have their own cached coverage/distance fields. Avoid the legacy
        // text, shadow and light passes when the CRT contribution is zero.
    }
    else if (cacheHit)
    {
        textRgb = cacheTextRgb;
        needShadow = cacheNeedShadow;
        if (needShadow)
            shadowRgb = cacheShadowRgb;
    }
    else
    {
        // Render shadow text if needed
        if (needShadow)
        {
            juce::Image shadowImg(juce::Image::ARGB, width, height, true);
            {
                juce::Graphics sg(shadowImg);
                sg.fillAll(juce::Colours::black);
                // Offsets are full-quality output pixels. Leaving them as raw
                // reduced-raster pixels made the shadow drift away from the
                // lyric when the preview was enlarged back to its display size.
                sg.addTransform(juce::AffineTransform::translation(
                    params.shadowOffsetX * quality, params.shadowOffsetY * quality));
                if (posedText && posedLayout)
                    drawPosedLyrics(sg, width, height, text, params, *posedLayout, params.shadowBrightness,
                                    letterFrame, nullptr, nullptr, &leavingFrame);
                else if (styledLetters)
                    drawStyledLyrics(sg, width, height, text, params, params.shadowBrightness, letterFrame, nullptr);
                else if (text.isNotEmpty())
                {
                    float fontSize = params.textSize * ((float)height / 700.0f);
                    sg.setFont(createTextFont(params, fontSize));
                    sg.setColour(juce::Colours::white.withAlpha(params.shadowBrightness));
                    auto lines = juce::StringArray::fromLines(text);
                    if (lines.size() > 1)
                    {
                        float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
                        float startY = (float)height * 0.5f - totalHeight * 0.5f;
                        float lineH = fontSize * params.lineSpacing;
                        for (int i = 0; i < lines.size(); ++i)
                        {
                            float ly = startY + (float)i * lineH;
                            sg.drawText(lines[i], 0, (int)ly, width, (int)lineH,
                                        juce::Justification::centred, false);
                        }
                    }
                    else
                    {
                        sg.drawText(text, juce::Rectangle<int>(0, 0, width, height),
                                    juce::Justification::centred, false);
                    }
                }
            }
            textImageToFloatRgb(shadowImg, shadowRgb);
            // A soft shadow must remain soft at lower quality; omitting this
            // pass made it look like a second, bent copy of the lyric.
            // Background Blur softens the shadow on top of its own Softness.
            // Softness 20 (the maximum) is a wide but still visible shadow.
            const float blurRad = params.shadowBlur * 0.0028f + params.bgBlur * 0.03f;
            if (blurRad > 0.005f)
            {
                FloatRgb blurred;
                if (blurDown > 1)
                {
                    FloatRgb smallShadow;
                    downsampleBox(shadowRgb, smallShadow, blurDown);
                    computeGlowFloat(smallShadow, blurred, blurRad, numThreads);
                }
                else
                {
                    computeGlowFloat(shadowRgb, blurred, blurRad, numThreads);
                }
                shadowRgb = blurred;
            }
        }

        juce::Image textImg;
        if ((posedText && posedLayout) || styledLetters || visualize)
        {
            textImg = juce::Image(juce::Image::ARGB, width, height, true);
            juce::Graphics tg(textImg);
            tg.fillAll(juce::Colours::black);
            const float textAlpha = juce::jmax(0.1f, params.textBrightness);
            // Audio visualizations are light behind the words, in their own
            // layer: their large shapes (the loudness sun) feed only a little
            // glow, so a glow push never swallows the lyric.
            if (visualize)
            {
                juce::Image vizImg(juce::Image::ARGB, width, height, true);
                juce::Graphics vg(vizImg);
                vg.fillAll(juce::Colours::black);
                AudioVisual::draw(vg, width, height, params.effects, *context.audio, textAlpha);
                textImageToFloatRgb(vizImg, vizRgb);
                keepArtworkHue(vizRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
            }
            std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
            auto* growth = params.effects.livAmount > 0.0f ? &shapes : nullptr;
            // Unlit layer: Living Letters vines and letter paper (Ransom
            // scraps, split-flap tiles). Warped with the tube but kept out of
            // glow/bloom/echo/chromatic, which smeared them into unreadable
            // blobs. Knockout letters are cut out of their scraps there.
            const bool paperLetters = params.effects.ranChaos > 0.0f
                                   || (params.effects.decAmount > 0.0f && params.effects.decFlap > 0.0f);
            std::optional<juce::Image> unlitImg;
            std::optional<juce::Graphics> unlit;
            if (growth != nullptr || paperLetters)
            {
                unlitImg = juce::Image(juce::Image::ARGB, width, height, true);
                unlit.emplace(*unlitImg);
                unlit->fillAll(juce::Colours::black);
            }
            auto* matte = paperLetters ? &*unlit : nullptr;
            if (posedText && posedLayout)
                drawPosedLyrics(tg, width, height, text, params, *posedLayout, textAlpha, letterFrame, growth, matte,
                                &leavingFrame, growth != nullptr ? &leavingShapes : nullptr);
            else if (styledLetters)
                drawStyledLyrics(tg, width, height, text, params, textAlpha, letterFrame, growth, matte);
            else
                drawPlainLyrics(tg, text, width, height, params);
            if (unlit)
            {
                if (growth != nullptr)
                {
                    const float fontHeight = params.textSize * ((float)height / 700.0f);
                    const auto drawVines = [&](juce::Graphics& vg)
                    {
                        LetterStyle::drawGrowth(vg, shapes, fontHeight, textAlpha, letterFrame);
                        LetterStyle::drawGrowth(vg, leavingShapes, fontHeight,
                                                textAlpha * juce::jlimit(0.0f, 1.0f, params.effects.layoutPose), leavingFrame);
                    };
                    drawVines(*unlit);
                    if (params.glow > 0.01f)
                    {
                        juce::Image vineImg(juce::Image::ARGB, width, height, true);
                        {
                            juce::Graphics vg(vineImg);
                            vg.fillAll(juce::Colours::black);
                            drawVines(vg);
                        }
                        textImageToFloatRgb(vineImg, vineRgb);
                        keepArtworkHue(vineRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
                    }
                }
                unlit.reset();
                textImageToFloatRgb(*unlitImg, growthRgb);
                keepArtworkHue(growthRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
            }
        }
        else
            textImg = renderTextToImage(text, width, height, params);
        textImageToFloatRgb(textImg, textRgb);

        if (useTextCache)
        {
            cacheValid = true;
            cacheFontKey = fontKey;
            cacheText = text;
            cacheParams = cacheKey;
            cacheW = width;
            cacheH = height;
            cacheQuality = quality;
            cacheTextRgb = textRgb;
            cacheNeedShadow = needShadow;
            if (needShadow)
                cacheShadowRgb = shadowRgb;
        }
    }

    float glowRadius = params.glow * 0.015f * (1.0f + specBass * params.sensitivity);
    float bloomRadius = params.bloom * 0.03f;
    float glowMul = params.glow * 3.0f * (1.0f + specMid * params.sensitivity);
    float bloomMul = params.bloom * 3.0f * (1.0f + specTreble * params.sensitivity);
    bool needGlow = !materialOnly && params.glow > 0.01f;
    bool needBloom = !materialOnly && params.bloom > 0.01f;

    FloatRgb glowRgb, bloomRgb;
    if (needGlow || needBloom)
    {
        // Visualizations add a quarter of their light to the glow source.
        FloatRgb litWithViz;
        const FloatRgb* lightSource = &textRgb;
        if (vizRgb.w == textRgb.w && vizRgb.h == textRgb.h && vizRgb.w > 0)
        {
            litWithViz = textRgb;
            for (size_t i = 0; i < litWithViz.r.size(); ++i)
            {
                litWithViz.r[i] += vizRgb.r[i] * 0.25f;
                litWithViz.g[i] += vizRgb.g[i] * 0.25f;
                litWithViz.b[i] += vizRgb.b[i] * 0.25f;
            }
            lightSource = &litWithViz;
        }
        if (preview && blurDown > 1)
        {
            // Cheap preview: blur a downsampled copy, then bilinear-upsample when
            // sampled in the main loop. Radii are normalized UV distances, not
            // pixels, so downsampling must not divide them a second time.
            FloatRgb smallTextRgb;
            downsampleBox(*lightSource, smallTextRgb, blurDown);
            if (needGlow)   computeGlowFloat(smallTextRgb, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(smallTextRgb, bloomRgb, bloomRadius, numThreads);
        }
        else
        {
            if (needGlow)   computeGlowFloat(*lightSource, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(*lightSource, bloomRgb, bloomRadius, numThreads);
        }
    }

    // Living Letters glow: a round Gaussian halo of the vines alone, densely
    // sampled (sparse taps stamped star-shaped ghosts around vine tips) and
    // with a fixed reach (a bass-swollen reach made the tips pulse into
    // blobs). Mids brighten it, like the lyric glow.
    FloatRgb vineGlowRgb;
    float vineGlowMul = 0.0f;
    if (vineRgb.w > 0 && !materialOnly)
    {
        const float reach = 0.004f + 0.014f * (1.0f - std::exp(-params.glow));
        separableBlur(vineRgb, vineGlowRgb, reach, reach * (float)width / (float)height,
                      [](float x) { return std::exp(-0.5f * (x * 2.5f) * (x * 2.5f)); }, numThreads);
        vineGlowMul = juce::jmin(4.0f, params.glow * 5.0f) * (0.75f + 0.5f * specMid * params.sensitivity);
    }

    // Visualizations part around the words: a soft margin of the lyric
    // keeps a scope trace from reading as a strikethrough.
    FloatRgb vizKeepOut;
    if (vizRgb.w > 0 && textRgb.w > 0)
    {
        FloatRgb small;
        downsampleBox(textRgb, small, juce::jmax(1, height / 180));
        computeGlowFloat(small, vizKeepOut, 0.0045f, numThreads);
    }

    // Camera transform precomputes
    float camAngle = params.cameraRotation * 3.14159265f / 180.0f;
    float camCos = std::cos(camAngle);
    float camSin = std::sin(camAngle);
    bool needCamRot = std::abs(params.cameraRotation) > 0.1f;
    bool needCamZoom = std::abs(params.cameraZoom - 1.0f) > 0.01f;

    const MaterialPalette palette(params.textHue, params.textSaturation, effects);
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    const float prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f;
    const float prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f;
    const float echoOffset = effects.echoSpread * 0.12f;
    const float gradientAngle = juce::degreesToRadians(effects.gradientAngle);
    const float gradientX = std::cos(gradientAngle);
    const float gradientY = std::sin(gradientAngle);
    float backdropR1, backdropG1, backdropB1, backdropR2, backdropG2, backdropB2;
    hwHsv2rgb(effects.gradientHue / 360.0f, 0.72f, 0.16f,
              backdropR1, backdropG1, backdropB1);
    hwHsv2rgb(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f, 0.65f, 0.55f,
              backdropR2, backdropG2, backdropB2);
    // Paper tints for the gradient on light materials: the two gradient hues
    // at the paper's own brightness.
    const MaterialPalette paperPalette(params.textHue, params.textSaturation, effects);
    const float paperValue = juce::jmax(paperPalette.background[0], paperPalette.background[1], paperPalette.background[2]);
    const bool lightPaper = paperValue > 0.5f;
    const auto paperTint1 = materialColour(juce::Colour::fromHSV(effects.gradientHue / 360.0f, 0.42f, paperValue, 1.0f));
    const auto paperTint2 = materialColour(juce::Colour::fromHSV(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f,
                                                                 0.38f, paperValue, 1.0f));
    const float exposureGain = std::exp2(effects.gradeExposure);
    const bool needGrade = effects.gradeExposure != 0.0f || effects.gradeContrast != 1.0f
                       || effects.gradeSaturation != 1.0f || effects.gradeWarmth != 0.0f;
    const int letterboxPixels = juce::roundToInt(effects.letterboxAmount * height);

    std::unique_ptr<InkBloomFrame> ink;
    std::unique_ptr<CutPaperStageFrame> cutPaper;
    // Materials take part in the letter effects too: Watercolor soaks into
    // the drawn letters, Cut-Paper cuts them out, and both lay the audio
    // visualizations (beneath) and Living Letters vines (above) in their own
    // medium. Layers are coverage-RGB at output size, like the text layer.
    FloatRgb materialUnder, materialUnderSoft, inkOver, inkOverSoft, paperOver;
    if (effects.inkAmount > 0.0f || effects.cutAmount > 0.0f)
    {
        // With Cut-Paper on, Watercolor paints the staged words onto the
        // paper sheet, so each cutout sits on a wet stain of itself.
        auto inkLayout = params;
        if (effects.cutAmount > 0.0f) inkLayout.effects.layoutPose = 1.0f;
        const bool inkPosed = (posedText || effects.cutAmount > 0.0f) && posedLayout;
        if (effects.inkAmount > 0.0f)
        {
            // The paint follows the lyric as the CRT layer draws it: letter
            // effects and the posed layout.
            std::optional<juce::Image> styledMask;
            if (LetterStyle::reshapes(params) || inkPosed)
            {
                const int referenceWidth = InkBloomFrame::referenceWidth(width, height);
                styledMask = juce::Image(juce::Image::ARGB, referenceWidth, 700, true);
                juce::Graphics mg(*styledMask);
                mg.fillAll(juce::Colours::black);
                if (inkPosed)
                    drawPosedLyrics(mg, referenceWidth, 700, text, inkLayout, *posedLayout, 1.0f, letterFrame,
                                    nullptr, nullptr, &leavingFrame);
                else
                    drawStyledLyrics(mg, referenceWidth, 700, text, params, 1.0f, letterFrame, nullptr);
            }
            // Posed, the leaving words already carry the previous cue away;
            // a centred stain of it would sit in the wrong place.
            auto inkContext = context;
            if (inkPosed) inkContext.previousText = {};
            ink = std::make_unique<InkBloomFrame>(text, params, inkContext, width, height,
                                                 bass, treble, materialFontKey,
                                                 styledMask ? &*styledMask : nullptr, mid);
        }
        if (effects.cutAmount > 0.0f)
            cutPaper = std::make_unique<CutPaperStageFrame>(*posedLayout, params, width, height, &letterFrame, &leavingFrame,
                                                            bass, treble, mid);

        const auto soften = [&](const FloatRgb& sharp, FloatRgb& soft, float radius)
        {
            FloatRgb small;
            downsampleBox(sharp, small, juce::jmax(1, height / 240));
            computeGlowFloat(small, soft, radius, numThreads);
        };
        const auto layer = [&](const std::function<void(juce::Graphics&)>& draw, FloatRgb& out)
        {
            juce::Image image(juce::Image::ARGB, width, height, true);
            juce::Graphics lg(image);
            lg.fillAll(juce::Colours::black);
            draw(lg);
            textImageToFloatRgb(image, out);
        };
        if (visualize)
        {
            layer([&](juce::Graphics& lg) { AudioVisual::draw(lg, width, height, effects, *context.audio, 1.0f); },
                  materialUnder);
            if (ink) soften(materialUnder, materialUnderSoft, 0.004f + 0.006f * effects.inkBleed);
        }
        if (effects.livAmount > 0.0f)
        {
            // Vines grow from wherever each material places the letters.
            const float fontHeight = params.textSize * ((float)height / 700.0f);
            juce::Image scratch(juce::Image::ARGB, 1, 1, true);
            juce::Graphics sg(scratch);
            if (ink)
            {
                std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
                if (inkPosed)
                    drawPosedLyrics(sg, width, height, text, inkLayout, *posedLayout, 1.0f, letterFrame, &shapes,
                                    nullptr, &leavingFrame, &leavingShapes);
                else
                    drawStyledLyrics(sg, width, height, text, params, 1.0f, letterFrame, &shapes);
                layer([&](juce::Graphics& lg)
                {
                    LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, letterFrame);
                    LetterStyle::drawGrowth(lg, leavingShapes, fontHeight,
                                            juce::jlimit(0.0f, 1.0f, inkLayout.effects.layoutPose), leavingFrame);
                }, inkOver);
                soften(inkOver, inkOverSoft, 0.003f + 0.004f * effects.inkBleed);
            }
            if (cutPaper)
            {
                auto posed = params;
                posed.effects.layoutPose = 1.0f;
                std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
                drawPosedLyrics(sg, width, height, text, posed, *posedLayout, 1.0f, letterFrame, &shapes,
                                nullptr, &leavingFrame, &leavingShapes);
                layer([&](juce::Graphics& lg)
                {
                    LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, letterFrame);
                    LetterStyle::drawGrowth(lg, leavingShapes, fontHeight, 1.0f, leavingFrame);
                }, paperOver);
            }
        }
    }

    juce::Image outputImg(juce::Image::ARGB, width, height, true);
    {
        juce::Image::BitmapData outBitmap(outputImg, juce::Image::BitmapData::writeOnly);

        float shakeAmt = params.shake * specBass * params.sensitivity * 0.006f;
        float sinShake = std::sin(t * 47.0f) * shakeAmt;
        float cosShake = std::cos(t * 31.0f) * shakeAmt;
        float chromaticOffset = params.chromatic * 0.008f * (1.0f + specBass * params.sensitivity * 0.5f);
        float scanPow = 1.8f - params.scanlines * 1.5f;
        float noiseMix = params.noise * 0.5f;
        float noiseCell = preview ? juce::jmax(1.0f, 1.0f / quality) : 1.0f;
        float bassMul = 1.0f + specBass * params.sensitivity * 0.2f;
        float finalMul = params.opacity * params.textBrightness * 1.25f;
        bool needChromatic = params.chromatic > 0.005f || effects.prismAmount > 0.001f;
        bool needScanlines = params.scanlines > 0.005f;
        bool needNoise = params.noise > 0.005f;
        bool needStatic = params.crtStatic > 0.01f;

        // Noise, static and grain are a fresh random field every 1/30 s:
        // the lattice jumps to a hashed offset per frame instead of sliding
        // in one direction. Seeded by time, so seeking/export repeat exactly.
        const int noiseFrame = (int)std::floor(juce::jmax(0.0f, t) * 30.0f);
        const auto jump = [noiseFrame](int salt) { return MaterialMath::hash(noiseFrame, salt) * 997.0f; };
        const float noiseJump[] = { jump(1), jump(2), jump(3), jump(4) };
        const float staticJump[] = { jump(5), jump(6), jump(7), jump(8) };
        const float grainJump[] = { jump(9), jump(10) };
        const float signal = (ink || cutPaper) ? effects.signalOverMaterials : 0.0f;

        const auto letterboxPixel = palette.backgroundColour().getPixelARGB();
        // Per-frame constants (formerly recomputed for every pixel).
        const float warmR = 1.0f, warmG = 0.87f, warmB = 0.68f;
        const float coolR = 0.68f, coolG = 0.85f, coolB = 1.0f;
        const float tR = warmR + (coolR - warmR) * params.colorTint;
        const float tG = warmG + (coolG - warmG) * params.colorTint;
        const float tB = warmB + (coolB - warmB) * params.colorTint;
        float leakR = 0.0f, leakG = 0.0f, leakB = 0.0f;
        if (params.lightLeak > 0.001f)
            hwHsv2rgb(params.lightLeakHue / 360.0f, 0.8f, 1.0f, leakR, leakG, leakB);
        // Background Rotation/Scale transform the backdrop layers (shadow and
        // light leak) about the frame centre, in square (aspect-true) space.
        const float bgAngle = juce::degreesToRadians(params.bgRotation);
        const float bgCos = std::cos(bgAngle), bgSin = std::sin(bgAngle);
        const float bgInvScale = 1.0f / juce::jmax(0.05f, params.bgScale);
        const float frameAspect = (float)width / (float)height;
        const bool bgTransform = (std::abs(params.bgRotation) > 0.01f && std::abs(params.bgRotation - 360.0f) > 0.01f)
                              || std::abs(params.bgScale - 1.0f) > 0.001f;
        const auto backgroundSpace = [&](float inU, float inV, float& outU, float& outV)
        {
            if (!bgTransform) { outU = inU; outV = inV; return; }
            const float x = (inU - 0.5f) * frameAspect, y = inV - 0.5f;
            outU = 0.5f + (x * bgCos + y * bgSin) * bgInvScale / frameAspect;
            outV = 0.5f + (-x * bgSin + y * bgCos) * bgInvScale;
        };
        const float leakSpread = 1.0f + params.bgBlur * 0.8f;
        const float leakPeak = 1.0f / std::sqrt(leakSpread);
        auto processRow = [&](int py)
        {
            auto* outRow = reinterpret_cast<juce::PixelARGB*>(outBitmap.getLinePointer(py));
            if (py < letterboxPixels || py >= height - letterboxPixels)
            {
                for (int px = 0; px < width; ++px)
                    outRow[px] = letterboxPixel;
                return;
            }
            const float baseV = (float)py / (float)height + cosShake;
            for (int px = 0; px < width; ++px)
            {
                float u = (float)px / (float)width + sinShake;
                float v = baseV;

                // Camera zoom
                if (needCamZoom)
                {
                    u = 0.5f + (u - 0.5f) / params.cameraZoom;
                    v = 0.5f + (v - 0.5f) / params.cameraZoom;
                }

                // Camera rotation
                if (needCamRot)
                {
                    float cu = u - 0.5f;
                    float cv = v - 0.5f;
                    u = 0.5f + cu * camCos - cv * camSin;
                    v = 0.5f + cu * camSin + cv * camCos;
                }

                float colorR = 0.0f, colorG = 0.0f, colorB = 0.0f;
                if (!materialOnly)
                {
                    float warpedU, warpedV;
                    hwCrtWarp(u, v, params.warp, warpedU, warpedV);
                    // Pixels beyond the curved tube run the same path as the
                    // rest (clamped sampling finds no text there), so the
                    // background stays one consistent colour around the warp.

                    // Sample shadow first (behind text)
                    if (needShadow)
                    {
                        float sr, sg, sb, su, sv;
                        backgroundSpace(warpedU, warpedV, su, sv);
                        shadowRgb.sampleBilinear(su, sv, sr, sg, sb);
                        colorR = sr;
                        colorG = sg;
                        colorB = sb;
                    }
                    else
                    {
                        colorR = colorG = colorB = 0.0f;
                    }

                    // Add main text on top
                    float tr, tg, tb;
                    if (needChromatic)
                    {
                        textRgb.sampleBilinearR(warpedU + chromaticOffset + prismX, warpedV + prismY, tr);
                        textRgb.sampleBilinearG(warpedU, warpedV, tg);
                        textRgb.sampleBilinearB(warpedU - chromaticOffset - prismX, warpedV - prismY, tb);
                    }
                    else
                    {
                        textRgb.sampleBilinear(warpedU, warpedV, tr, tg, tb);
                    }
                    // Additive blend text on top of shadow
                    colorR += tr;
                    colorG += tg;
                    colorB += tb;
                    if (vizRgb.w > 0)
                    {
                        float vr, vg, vb;
                        vizRgb.sampleBilinear(warpedU, warpedV, vr, vg, vb);
                        float keep = 1.0f;
                        if (vizKeepOut.w > 0)
                        {
                            float kr, kg, kb;
                            vizKeepOut.sampleBilinear(warpedU, warpedV, kr, kg, kb);
                            const float near = juce::jmax(kr, kg, kb) / juce::jmax(0.1f, params.textBrightness);
                            keep = 1.0f - 0.9f * juce::jlimit(0.0f, 1.0f, near * 3.0f);
                        }
                        colorR += vr * keep;
                        colorG += vg * keep;
                        colorB += vb * keep;
                    }

                    // Spatial echoes need no previous-frame state, so seeking and
                    // offline rendering always produce the same layered result.
                    float echoR = 0.0f, echoG = 0.0f, echoB = 0.0f;
                    if (effects.echoAmount > 0.001f)
                    {
                        float first, second;
                        textRgb.sampleBilinearG(warpedU - echoOffset, warpedV - echoOffset * 0.22f, first);
                        textRgb.sampleBilinearG(warpedU + echoOffset * 0.72f, warpedV + echoOffset * 0.16f, second);
                        const float amount = effects.echoAmount * params.opacity * params.textBrightness;
                        echoR = (first * 0.30f + second * 0.85f) * amount;
                        echoG = (first * 0.65f + second * 0.25f) * amount;
                        echoB = (first * 0.95f + second * 0.70f) * amount;
                    }

                    if (needScanlines)
                    {
                        float scanline = std::sin(warpedV * (float)height * 1.5f) * 0.5f + 0.5f;
                        scanline = std::pow(scanline, scanPow);
                        float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
                        colorR *= scanMix;
                        colorG *= scanMix;
                        colorB *= scanMix;
                        float fl = std::sin(t * 120.0f + warpedV * 200.0f) * 0.004f * params.scanlines;
                        colorR += fl;
                        colorG += fl;
                        colorB += fl;
                    }

                    if (needGlow)
                    {
                        float gr, gg, gb;
                        glowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
                        colorR += gr * glowMul;
                        colorG += gg * glowMul;
                        colorB += gb * glowMul;
                    }

                    if (needBloom)
                    {
                        float br, bg, bb;
                        bloomRgb.sampleBilinear(warpedU, warpedV, br, bg, bb);
                        colorR += br * bloomMul;
                        colorG += bg * bloomMul;
                        colorB += bb * bloomMul;
                    }

                    if (vineGlowRgb.w > 0)
                    {
                        float gr, gg, gb;
                        vineGlowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
                        colorR += gr * vineGlowMul;
                        colorG += gg * vineGlowMul;
                        colorB += gb * vineGlowMul;
                    }

                    if (growthRgb.w > 0)
                    {
                        // Unlit artwork (vines, paper scraps) sits on top of
                        // the lyric light, so a strong glow never hides it.
                        float vr, vg, vb;
                        growthRgb.sampleBilinear(warpedU, warpedV, vr, vg, vb);
                        const float cover = juce::jlimit(0.0f, 1.0f, juce::jmax(vr, vg, vb) * 1.4f);
                        colorR = colorR * (1.0f - cover) + vr;
                        colorG = colorG * (1.0f - cover) + vg;
                        colorB = colorB * (1.0f - cover) + vb;
                    }

                    if (needNoise)
                    {
                        float n1 = hwNoise2dQ(warpedU * (float)width * 0.5f + noiseJump[0],
                                              warpedV * (float)height * 0.5f + noiseJump[1], noiseCell);
                        float n2 = hwNoise2dQ(warpedU * (float)width + noiseJump[2],
                                              warpedV * (float)height + noiseJump[3], noiseCell);
                        float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
                        colorR = colorR * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorG = colorG * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorB = colorB * (1.0f - noiseMix) + noiseVal * noiseMix;
                    }

                    // Static is applied after the look's brightness (below), so
                    // its amount and level are absolute. Text still keeps it off
                    // the letters: measure the text here, at full strength.
                    const float staticTextMask = colorR > colorG ? (colorR > colorB ? colorR : colorB)
                                                                 : (colorG > colorB ? colorG : colorB);

                    float vigU = warpedU - 0.5f;
                    float vigV = warpedV - 0.5f;
                    float vignette = 1.0f - std::sqrt(vigU * vigU + vigV * vigV) * 1.3f;
                    vignette = std::clamp(vignette, 0.0f, 1.0f);
                    vignette *= vignette;
                    colorR *= vignette;
                    colorG *= vignette;
                    colorB *= vignette;

                    colorR *= bassMul;
                    colorG *= bassMul;
                    colorB *= bassMul;

                    colorR *= finalMul;
                    colorG *= finalMul;
                    colorB *= finalMul;

                    colorR += echoR;
                    colorG += echoG;
                    colorB += echoB;

                    if (needStatic)
                    {
                        float csn1 = hwNoise2dQ(warpedU * (float)width * 0.3f + staticJump[0],
                                                warpedV * (float)height * 0.3f + staticJump[1], noiseCell);
                        float csn2 = hwNoise2dQ(warpedU * (float)width * 0.7f + staticJump[2],
                                                warpedV * (float)height * 0.7f + staticJump[3], noiseCell);
                        float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
                        // Text is rasterised at Text Brightness; count full-strength
                        // letters as 1 so static stays off them at any brightness.
                        const float textCoverage = juce::jlimit(0.0f, 1.0f,
                            staticTextMask / juce::jmax(0.1f, params.textBrightness));
                        float staticMix = params.crtStatic * (1.0f - textCoverage * 0.8f);
                        colorR = colorR * (1.0f - staticMix) + staticColor * staticMix;
                        colorG = colorG * (1.0f - staticMix) + staticColor * staticMix;
                        colorB = colorB * (1.0f - staticMix) + staticColor * staticMix;
                    }

                    if (effects.gradientAmount > 0.001f)
                    {
                        const float blend = juce::jlimit(0.0f, 1.0f,
                            (warpedU - 0.5f) * gradientX + (warpedV - 0.5f) * gradientY + 0.5f);
                        const float coverage = (1.0f - juce::jlimit(0.0f, 1.0f,
                            juce::jmax(colorR, juce::jmax(colorG, colorB)))) * effects.gradientAmount;
                        colorR += (backdropR1 + (backdropR2 - backdropR1) * blend) * coverage;
                        colorG += (backdropG1 + (backdropG2 - backdropG1) * blend) * coverage;
                        colorB += (backdropB1 + (backdropB2 - backdropB1) * blend) * coverage;
                    }

                    // Color tint: blend toward sepia/cool tint
                    if (params.colorTint > 0.001f)
                    {
                        float luma = colorR * 0.299f + colorG * 0.587f + colorB * 0.114f;
                        float tintAmt = params.colorTint * 0.3f;
                        colorR = colorR * (1.0f - tintAmt) + luma * tR * tintAmt;
                        colorG = colorG * (1.0f - tintAmt) + luma * tG * tintAmt;
                        colorB = colorB * (1.0f - tintAmt) + luma * tB * tintAmt;
                    }

                    // Light leak
                    if (params.lightLeak > 0.001f)
                    {
                        // The Background controls move the leak with the backdrop:
                        // rotate/scale about the centre, blur widens and softens it.
                        float lu, lv;
                        backgroundSpace(warpedU, warpedV, lu, lv);
                        // Radial gradient from top-right corner
                        float dx = lu - 1.0f;
                        float dy = lv - 0.0f;
                        float dist = std::sqrt(dx * dx + dy * dy) / leakSpread;
                        float leakMask = 1.0f - std::clamp(dist * 1.5f, 0.0f, 1.0f);
                        leakMask *= leakMask;
                        // Also add a smaller leak from bottom-left
                        float dx2 = lu - 0.0f;
                        float dy2 = lv - 1.0f;
                        float dist2 = std::sqrt(dx2 * dx2 + dy2 * dy2) / leakSpread;
                        float leakMask2 = 1.0f - std::clamp(dist2 * 2.0f, 0.0f, 1.0f);
                        leakMask2 *= leakMask2 * 0.5f;
                        float totalLeak = (leakMask + leakMask2) * params.lightLeak * leakPeak;
                        colorR += leakR * totalLeak;
                        colorG += leakG * totalLeak;
                        colorB += leakB * totalLeak;
                    }

                    // Film grain
                    if (params.filmGrain > 0.001f)
                    {
                        float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f) * params.filmGrain * 0.4f;
                        colorR += grain;
                        colorG += grain;
                        colorB += grain;
                    }

                }

                const auto baseColour = palette.mapCoverage(colorR, colorG, colorB);
                colorR = baseColour[0]; colorG = baseColour[1]; colorB = baseColour[2];

                // Ink is pigment on the shared background, not another light
                // added to the CRT. Keep camera framing, then grade/frame the
                // blended material through the same path as every other look.
                // CRT texture over materials: sample the materials through
                // the tube's curvature (and signal below), in proportion.
                float materialU = u, materialV = v;
                float paperU = (float)px / width, paperV = (float)py / height;
                float tubeU = u, tubeV = v;
                if (signal > 0.0f)
                {
                    hwCrtWarp(u, v, params.warp, tubeU, tubeV);
                    materialU += (tubeU - u) * signal;
                    materialV += (tubeV - v) * signal;
                    paperU += (tubeU - u) * signal;
                    paperV += (tubeV - v) * signal;
                }

                // The materials at a point, blended over `crt` (the CRT colour
                // here). Sampled again at offsets for RGB split.
                const float materialWeight = juce::jmax(ink ? effects.inkAmount : 0.0f,
                                                        cutPaper ? effects.cutAmount : 0.0f);
                MaterialColour paperBase = palette.background;
                const auto materialAt = [&](float mu, float mv, float pu, float pv, MaterialColour crt)
                {
                    MaterialLayers inkLayers, paperLayers;
                    const auto sampleInto = [](const FloatRgb& layer, float lu, float lv, std::array<float, 3>& out)
                    {
                        if (layer.w > 0) layer.sampleBilinear(lu, lv, out[0], out[1], out[2]);
                    };
                    if (ink)
                    {
                        inkLayers.hasUnder = materialUnder.w > 0;
                        inkLayers.hasOver = inkOver.w > 0;
                        sampleInto(materialUnder, mu, mv, inkLayers.under);
                        sampleInto(materialUnderSoft, mu, mv, inkLayers.underSoft);
                        sampleInto(inkOver, mu, mv, inkLayers.over);
                        sampleInto(inkOverSoft, mu, mv, inkLayers.overSoft);
                    }
                    if (cutPaper)
                    {
                        const auto offset = cutPaper->shadowOffset();
                        paperLayers.hasUnder = materialUnder.w > 0;
                        paperLayers.hasOver = paperOver.w > 0;
                        sampleInto(materialUnder, mu, mv, paperLayers.under);
                        sampleInto(materialUnder, mu - offset.x, mv - offset.y, paperLayers.underShadow);
                        sampleInto(paperOver, mu, mv, paperLayers.over);
                        sampleInto(paperOver, mu - offset.x, mv - offset.y, paperLayers.overShadow);
                    }

                    // The bare paper: Atmosphere > Gradient colours it (a
                    // tinted sheet on light paper, a glowing backdrop on dark
                    // paper) and the lyric shadow falls on it.
                    MaterialColour paper = palette.background;
                    bool tinted = false;
                    if (effects.gradientAmount > 0.001f)
                    {
                        const float blend = juce::jlimit(0.0f, 1.0f,
                            (mu - 0.5f) * gradientX + (mv - 0.5f) * gradientY + 0.5f);
                        if (lightPaper)
                            paper = mixMaterial(palette.background, mixMaterial(paperTint1, paperTint2, blend),
                                                effects.gradientAmount);
                        else
                            paper = { palette.background[0] + (backdropR1 + (backdropR2 - backdropR1) * blend) * effects.gradientAmount,
                                      palette.background[1] + (backdropG1 + (backdropG2 - backdropG1) * blend) * effects.gradientAmount,
                                      palette.background[2] + (backdropB1 + (backdropB2 - backdropB1) * blend) * effects.gradientAmount };
                        tinted = true;
                    }
                    if (needShadow && shadowRgb.w > 0)
                    {
                        float sr, sg, sb, su, sv;
                        backgroundSpace(mu, mv, su, sv);
                        shadowRgb.sampleBilinear(su, sv, sr, sg, sb);
                        const float shade = juce::jlimit(0.0f, 1.0f, juce::jmax(sr, sg, sb) * 1.3f);
                        if (shade > 0.002f)
                        {
                            paper = mixMaterial(paper, palette.foreground, shade * 0.55f);
                            tinted = true;
                        }
                    }
                    if (tinted)
                    {
                        inkLayers.paper = paperLayers.paper = paper;
                        inkLayers.hasPaper = paperLayers.hasPaper = true;
                    }
                    paperBase = paper;

                    MaterialColour inkColour {};
                    if (ink)
                    {
                        inkColour = ink->sample(mu, mv, pu, pv, inkLayers.any() ? &inkLayers : nullptr);
                        crt = mixMaterial(crt, inkColour, effects.inkAmount);
                    }
                    if (cutPaper)
                    {
                        // Watercolor paints onto the paper sheet, under the cutouts.
                        MaterialColour page {};
                        if (ink)
                            page = mixMaterial(cutPaper->sheet(pu, pv, &paperLayers), inkColour, effects.inkAmount);
                        const auto paperColour = cutPaper->sample(mu, mv, pu, pv,
                            paperLayers.any() ? &paperLayers : nullptr, ink ? &page : nullptr);
                        crt = mixMaterial(crt, paperColour, effects.cutAmount);
                    }
                    return crt;
                };
                if (ink || cutPaper)
                {
                    const MaterialColour crt { colorR, colorG, colorB };
                    auto mixed = materialAt(materialU, materialV, paperU, paperV, crt);
                    if (params.chromatic > 0.005f)
                    {
                        // CRT texture > RGB split reaches the materials too.
                        const float split = chromaticOffset;
                        mixed[0] = materialAt(materialU + split, materialV, paperU + split, paperV, crt)[0];
                        mixed[2] = materialAt(materialU - split, materialV, paperU - split, paperV, crt)[2];
                    }
                    colorR = mixed[0]; colorG = mixed[1]; colorB = mixed[2];
                }

                if (signal > 0.0f)
                {
                    // The tube's signal over the material colours, in palette
                    // terms: dark lines and noise pull toward the background.
                    const auto towards = [&](const MaterialColour& target, float amount)
                    {
                        colorR += (target[0] - colorR) * amount;
                        colorG += (target[1] - colorG) * amount;
                        colorB += (target[2] - colorB) * amount;
                    };
                    if (tubeU < 0.0f || tubeU > 1.0f || tubeV < 0.0f || tubeV > 1.0f)
                        towards(palette.background, signal);
                    if (needScanlines)
                    {
                        float scanline = std::sin(tubeV * (float)height * 1.5f) * 0.5f + 0.5f;
                        scanline = std::pow(scanline, scanPow);
                        const float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
                        towards(palette.background, (1.0f - scanMix) * signal);
                    }
                    if (needNoise)
                    {
                        const float n1 = hwNoise2dQ(tubeU * (float)width * 0.5f + noiseJump[0],
                                                    tubeV * (float)height * 0.5f + noiseJump[1], noiseCell);
                        const float n2 = hwNoise2dQ(tubeU * (float)width + noiseJump[2],
                                                    tubeV * (float)height + noiseJump[3], noiseCell);
                        const float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
                        towards(palette.mapCoverage(noiseVal, noiseVal, noiseVal), noiseMix * signal);
                    }
                    if (needStatic)
                    {
                        const float csn1 = hwNoise2dQ(tubeU * (float)width * 0.3f + staticJump[0],
                                                      tubeV * (float)height * 0.3f + staticJump[1], noiseCell);
                        const float csn2 = hwNoise2dQ(tubeU * (float)width * 0.7f + staticJump[2],
                                                      tubeV * (float)height * 0.7f + staticJump[3], noiseCell);
                        const float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
                        // Like the CRT's static, it stays off the letters.
                        const auto luma = [](float r, float g, float b) { return r * 0.2126f + g * 0.7152f + b * 0.0722f; };
                        const float span = juce::jmax(0.1f, std::abs(luma(palette.foreground[0], palette.foreground[1], palette.foreground[2])
                                                                     - luma(paperBase[0], paperBase[1], paperBase[2])));
                        const float letter = juce::jlimit(0.0f, 1.0f, std::abs(luma(colorR, colorG, colorB)
                                                                             - luma(paperBase[0], paperBase[1], paperBase[2])) / span);
                        towards(palette.mapCoverage(staticColor, staticColor, staticColor),
                                params.crtStatic * signal * (1.0f - letter * 0.8f));
                    }
                }

                if (materialWeight > 0.0f)
                {
                    // Scene & light over the materials, in palette terms like
                    // the CRT layer: light leak and film grain push toward the
                    // foreground; scene tint shifts the colours.
                    const float spanR = palette.foreground[0] - palette.background[0];
                    const float spanG = palette.foreground[1] - palette.background[1];
                    const float spanB = palette.foreground[2] - palette.background[2];
                    if (params.lightLeak > 0.001f)
                    {
                        float lu, lv;
                        backgroundSpace(tubeU, tubeV, lu, lv);
                        const float d1 = std::sqrt((lu - 1.0f) * (lu - 1.0f) + lv * lv) / leakSpread;
                        float mask1 = 1.0f - std::clamp(d1 * 1.5f, 0.0f, 1.0f);
                        mask1 *= mask1;
                        const float d2 = std::sqrt(lu * lu + (lv - 1.0f) * (lv - 1.0f)) / leakSpread;
                        float mask2 = 1.0f - std::clamp(d2 * 2.0f, 0.0f, 1.0f);
                        mask2 *= mask2 * 0.5f;
                        const float leak = (mask1 + mask2) * params.lightLeak * leakPeak * materialWeight;
                        colorR += spanR * leakR * leak; colorG += spanG * leakG * leak; colorB += spanB * leakB * leak;
                    }
                    if (params.filmGrain > 0.001f)
                    {
                        const float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f)
                                          * params.filmGrain * 0.4f * materialWeight;
                        colorR += spanR * grain; colorG += spanG * grain; colorB += spanB * grain;
                    }
                    if (params.colorTint > 0.001f)
                    {
                        const float luma = colorR * 0.299f + colorG * 0.587f + colorB * 0.114f;
                        const float tintAmt = params.colorTint * 0.3f * materialWeight;
                        colorR = colorR * (1.0f - tintAmt) + luma * tR * tintAmt;
                        colorG = colorG * (1.0f - tintAmt) + luma * tG * tintAmt;
                        colorB = colorB * (1.0f - tintAmt) + luma * tB * tintAmt;
                    }
                }

                if (effects.vignetteAmount > 0.001f)
                {
                    const float x = (float)px / width - 0.5f;
                    const float y = (float)py / height - 0.5f;
                    const float edge = juce::jlimit(0.0f, 1.0f, (x * x + y * y) * 2.0f);
                    const float shading = 1.0f - effects.vignetteAmount * edge * edge;
                    colorR = palette.background[0] + (colorR - palette.background[0]) * shading;
                    colorG = palette.background[1] + (colorG - palette.background[1]) * shading;
                    colorB = palette.background[2] + (colorB - palette.background[2]) * shading;
                }

                if (needGrade)
                {
                    colorR *= exposureGain * (1.0f + effects.gradeWarmth * 0.25f);
                    colorG *= exposureGain;
                    colorB *= exposureGain * (1.0f - effects.gradeWarmth * 0.25f);
                    const float luma = colorR * 0.2126f + colorG * 0.7152f + colorB * 0.0722f;
                    const auto grade = [&](float channel)
                    {
                        const float saturated = luma + (channel - luma) * effects.gradeSaturation;
                        return (saturated - 0.18f) * effects.gradeContrast + 0.18f;
                    };
                    colorR = grade(colorR);
                    colorG = grade(colorG);
                    colorB = grade(colorB);
                }

                uint8_t or_ = (uint8_t)(std::clamp(colorR, 0.0f, 1.0f) * 255.0f);
                uint8_t og   = (uint8_t)(std::clamp(colorG, 0.0f, 1.0f) * 255.0f);
                uint8_t ob   = (uint8_t)(std::clamp(colorB, 0.0f, 1.0f) * 255.0f);
                outRow[px].setARGB(255, or_, og, ob);
            }
        };

        runRowsParallel(processRow, height, numThreads);
    }

    return outputImg;
}
