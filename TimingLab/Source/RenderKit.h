#pragma once

// Low-level pieces shared by every render pass: float RGB layers, bilinear
// sampling, blurs, procedural noise, the CRT warp, and the persistent row
// thread pool. Nothing here knows about lyrics or effects.
#include "MaterialPalette.h"
#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace RenderKit
{
inline float hwRandom(float x, float y)
{
    float val = std::sin(x * 12.9898f + y * 78.233f) * 43758.5453123f;
    return val - std::floor(val);
}

inline float hwNoise2d(float x, float y)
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
inline float hwNoise2dQ(float x, float y, float cell)
{
    if (cell > 1.0f)
    {
        x = std::floor(x / cell) * cell;
        y = std::floor(y / cell) * cell;
    }
    return hwNoise2d(x, y);
}

inline void hwHsv2rgb(float h, float s, float v, float& r, float& g, float& b)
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

inline void hwCrtWarp(float u, float v, float amount, float& outU, float& outV)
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
    // Overscan: a layer may be larger than the frame, with more of the
    // picture on every side, for the tube's curvature, which looks beyond the
    // frame's edges. The frame's u in 0..1 is then u0 .. u0 + uScale of the
    // layer, and its v in 0..1 is v0 .. v0 + vScale. Without it (1), looking
    // beyond an edge repeats the edge.
    float u0 = 0.0f, uScale = 1.0f, v0 = 0.0f, vScale = 1.0f;

    void resize(int width, int height) { w = width; h = height; r.resize(w * h, 0.0f); g.resize(w * h, 0.0f); b.resize(w * h, 0.0f); }
    // The layer has `pad` more columns than the frame on each side, and
    // `rows` more rows above and below it.
    void setOverscan(int pad, int rows = 0)
    {
        const bool padded = pad > 0 && w > 2 * pad + 1;
        u0 = padded ? (float)pad / (float)(w - 1) : 0.0f;
        uScale = padded ? (float)(w - 2 * pad - 1) / (float)(w - 1) : 1.0f;
        const bool taller = rows > 0 && h > 2 * rows + 1;
        v0 = taller ? (float)rows / (float)(h - 1) : 0.0f;
        vScale = taller ? (float)(h - 2 * rows - 1) / (float)(h - 1) : 1.0f;
    }
    void setOverscanOf(const FloatRgb& other) { u0 = other.u0; uScale = other.uScale; v0 = other.v0; vScale = other.vScale; }

    // Clamped bilinear footprint, shared by every channel lookup.
    struct Tap
    {
        int i00 = 0, i10 = 0, i01 = 0, i11 = 0;
        float fx = 0.0f, fy = 0.0f;
        float gain = 1.0f; // Below 1 where an overscanned layer runs out.
        bool valid = false;
    };

    Tap tapAt(float u, float v) const
    {
        Tap tap;
        if (w <= 0 || h <= 0 || r.empty()) return tap;
        // A position that is not a number samples nothing (as an index it
        // would be anywhere in memory).
        if (!std::isfinite(u) || !std::isfinite(v)) return tap;
        if (uScale != 1.0f)
        {
            // Past the extra columns there is nothing: the layer fades out
            // over the last quarter of them, instead of its last column
            // being drawn out sideways.
            u = u0 + u * uScale;
            tap.gain = std::clamp(std::min(u, 1.0f - u) / (u0 * 0.25f), 0.0f, 1.0f);
            if (tap.gain <= 0.0f) return tap;
        }
        if (vScale != 1.0f)
        {
            // The same above and under the extra rows.
            v = v0 + v * vScale;
            tap.gain *= std::clamp(std::min(v, 1.0f - v) / (v0 * 0.25f), 0.0f, 1.0f);
            if (tap.gain <= 0.0f) return tap;
        }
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
        return (x0 + (x1 - x0) * tap.fy) * tap.gain;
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
// (Pixels `first` up to `end`: each is on its own, so rows can share threads.)
inline void keepArtworkHue(FloatRgb& layer, const MaterialPalette& palette, size_t first, size_t end)
{
    for (size_t i = first; i < end; ++i)
    {
        if (layer.r[i] == layer.g[i] && layer.g[i] == layer.b[i]) continue; // Neutral: unchanged.
        const auto mapped = palette.coverageFor({ layer.r[i], layer.g[i], layer.b[i] });
        layer.r[i] = mapped[0]; layer.g[i] = mapped[1]; layer.b[i] = mapped[2];
    }
}

// The image as a layer, with `pad` empty columns added on each side and
// `rows` empty rows above and below it (see FloatRgb's overscan; the caller
// says what they are).
inline void textImageToFloatRgb(const juce::Image& img, FloatRgb& out, int pad = 0, int rows = 0)
{
    const int w = img.getWidth(), h = img.getHeight(), ow = w + 2 * pad;
    out.w = ow;
    out.h = h + 2 * rows;
    out.setOverscan(0);
    for (auto* channel : { &out.r, &out.g, &out.b })
        channel->assign((size_t)ow * (size_t)out.h, 0.0f);
    // One bitmap lock and direct rows, instead of a lock per getPixelAt call.
    const juce::Image::BitmapData pixels(img, juce::Image::BitmapData::readOnly);
    jassert(pixels.pixelFormat == juce::Image::ARGB);
    for (int y = 0; y < h; ++y)
    {
        const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
        for (int x = 0; x < w; ++x)
        {
            // Most of a light layer is dark: nothing to convert there.
            if (row[x].getRed() == 0 && row[x].getGreen() == 0 && row[x].getBlue() == 0) continue;
            const auto c = row[x].getUnpremultiplied(); // As Colour/getPixelAt reports it.
            int i = (y + rows) * ow + x + pad;
            out.r[i] = (float)c.getRed() / 255.0f;
            out.g[i] = (float)c.getGreen() / 255.0f;
            out.b[i] = (float)c.getBlue() / 255.0f;
        }
    }
}

// Box-filter downsample used to compute preview glow/bloom cheaply.
inline void downsampleBox(const FloatRgb& src, FloatRgb& dst, int factor)
{
    if (factor < 1) factor = 1;
    if (src.w <= 0 || src.h <= 0) { dst.resize(0, 0); return; }
    if (factor <= 1) { dst = src; return; }
    int dw = (src.w + factor - 1) / factor;
    int dh = (src.h + factor - 1) / factor;
    dst.resize(dw, dh);
    dst.setOverscanOf(src);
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

    // Held by everything that outlives its renders (each plug-in instance).
    // When the last one goes, the workers are stopped and joined there and
    // then: a Windows host unloads the plug-in next, and threads cannot be
    // joined from the static destructors that run during the unload (a thread
    // needs the loader's lock to finish, and the unload holds it), so the
    // host would hang. The workers start again if a render needs them.
    struct User
    {
        User() { ++users(); }
        ~User() { if (--users() == 0) instance().shutdown(); }
        User(const User&) = delete;
        User& operator=(const User&) = delete;

    private:
        static std::atomic<int>& users()
        {
            static std::atomic<int> count { 0 };
            return count;
        }
    };

    void shutdown()
    {
        std::vector<std::thread> stopping;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            ++generation; // Every worker of the old generation leaves.
            stopping.swap(workers);
            queue.clear(); // (Each caller finishes its own batch.)
        }
        wake.notify_all();
        for (auto& worker : stopping)
            worker.join();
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
                workers.emplace_back([this, mine = generation] { workerLoop(mine); });
            for (int i = 0; i < helpers; ++i)
                queue.push_back(batch);
        }
        wake.notify_all();
        work(*batch);
        std::unique_lock<std::mutex> lock(batch->mutex);
        batch->finished.wait(lock, [&] { return batch->completed == batch->chunks; });
    }

    ~RowThreadPool() { shutdown(); }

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

    void workerLoop(int mine)
    {
        for (;;)
        {
            std::shared_ptr<Batch> batch;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] { return generation != mine || !queue.empty(); });
                if (generation != mine) return;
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
    int generation = 0; // Guarded by mutex (see shutdown).
};

inline int renderThreadCount(int maxThreads)
{
    int numThreads = (int)std::thread::hardware_concurrency();
    if (numThreads < 1) numThreads = 4;
    if (maxThreads > 0) numThreads = juce::jmin(numThreads, maxThreads);
    return numThreads;
}

template <typename RowFn>
void runRowsParallel(const RowFn& fn, int height, int numThreads)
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
inline int blurHalfTaps(float reach, int size)
{
    return juce::jlimit(3, 48, (int)std::ceil(std::abs(reach) * (float)size / 1.25f));
}

// Separable blur with `weight(x)` over x in [-1, 1] (the kernel's reach).
// `frameReachX`/`frameReachY` are the kernel half-widths in the frame's
// normalized UV (an overscanned layer is larger than the frame: see FloatRgb).
template <typename Weight>
void separableBlur(const FloatRgb& src, FloatRgb& dst, float frameReachX, float frameReachY,
                          const Weight& weight, int numThreads)
{
    const float reachX = frameReachX * src.uScale, reachY = frameReachY * src.vScale;
    // A very soft blur loses nothing on a smaller copy; callers sample the
    // result in UV, so it may come back smaller than the source.
    const int factor = (int)std::floor(juce::jmax(std::abs(reachX) * (float)src.w,
                                                  std::abs(reachY) * (float)src.h) / 24.0f);
    if (factor > 1 && src.w / factor >= 8 && src.h / factor >= 8)
    {
        FloatRgb small;
        downsampleBox(src, small, factor);
        separableBlur(small, dst, frameReachX, frameReachY, weight, numThreads);
        return;
    }
    const int sw = src.w, sh = src.h;
    dst.resize(sw, sh);
    dst.setOverscanOf(src);
    if (sw <= 0 || sh <= 0) return;

    struct Tap { int i0, i1; float f, w; };
    const auto makeTap = [](float coordinate, int size, float w)
    {
        // (Not std::clamp: a coordinate that is not a number must give 0.)
        const float p = (coordinate > 0.0f ? std::min(coordinate, 1.0f) : 0.0f) * (float)(size - 1);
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
inline void computeGlowFloat(const FloatRgb& src, FloatRgb& dst, float glowRadius, int numThreads)
{
    separableBlur(src, dst, 3.0f * glowRadius, 3.0f * glowRadius, [](float) { return 1.0f; }, numThreads);
}

// Gaussian bloom (sigma 1.5 radii) reaching 3 radii; vertically 0.7 as far.
inline void computeBloomFloat(const FloatRgb& src, FloatRgb& dst, float bloomRadius, int numThreads)
{
    separableBlur(src, dst, 3.0f * bloomRadius, 3.0f * bloomRadius * 0.7f,
                  [](float x) { return std::exp(-0.5f * (x * 2.0f) * (x * 2.0f)); }, numThreads);
}
}
