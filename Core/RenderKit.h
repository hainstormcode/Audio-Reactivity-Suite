#pragma once

// Low-level pieces shared by every render pass: float RGB layers, bilinear
// sampling, blurs, procedural noise, the CRT warp, and the persistent row
// thread pool. Nothing here knows about lyrics or effects.
#include "MaterialPalette.h"
#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace RenderKit
{
// Large layer buffers, kept for the next frame instead of being freed. A
// frame makes and drops several layers of tens of megabytes (an overscanned
// layer is up to three times the frame); Windows hands blocks that large back
// to the system when freed, so each frame faulted all of them in again, and
// that page-by-page zeroing was most of an export's time there. The sizes
// repeat from frame to frame, so a block of the same size is waiting.
class LayerMemory
{
public:
    static constexpr size_t smallest = (size_t)1 << 18; // Smaller blocks: the heap keeps those itself.

    static void* take(size_t bytes)
    {
        if (bytes >= smallest)
        {
            auto& pool = instance();
            const std::lock_guard<std::mutex> lock(pool.mutex);
            for (auto block = pool.blocks.begin(); block != pool.blocks.end(); ++block)
                if (block->bytes == bytes)
                {
                    void* memory = block->memory;
                    pool.kept -= bytes;
                    pool.blocks.erase(block);
                    return memory;
                }
        }
        return ::operator new(bytes);
    }

    static void give(void* memory, size_t bytes)
    {
        if (memory == nullptr) return;
        if (bytes >= smallest)
        {
            auto& pool = instance();
            std::vector<void*> released;
            {
                const std::lock_guard<std::mutex> lock(pool.mutex);
                pool.blocks.push_front({ memory, bytes });
                pool.kept += bytes;
                // At most this much kept: the blocks used longest ago go.
                while (pool.kept > limit && !pool.blocks.empty())
                {
                    pool.kept -= pool.blocks.back().bytes;
                    released.push_back(pool.blocks.back().memory);
                    pool.blocks.pop_back();
                }
            }
            for (void* block : released) ::operator delete(block);
            return;
        }
        ::operator delete(memory);
    }

    // Frees every block kept (an export has finished: the preview's are smaller).
    static void release()
    {
        auto& pool = instance();
        std::deque<Block> released;
        {
            const std::lock_guard<std::mutex> lock(pool.mutex);
            released.swap(pool.blocks);
            pool.kept = 0;
        }
        for (const auto& block : released) ::operator delete(block.memory);
    }

private:
    static constexpr size_t limit = (size_t)1536 << 20;
    struct Block { void* memory; size_t bytes; };
    std::mutex mutex;
    std::deque<Block> blocks; // Most recently given first.
    size_t kept = 0;

    static LayerMemory& instance()
    {
        // Never destroyed: a render may still give a block back while the
        // statics go (the memory goes with the process).
        static auto& pool = *new LayerMemory();
        return pool;
    }
};

template <typename T>
struct LayerAllocator
{
    using value_type = T;
    LayerAllocator() noexcept = default;
    template <typename U> LayerAllocator(const LayerAllocator<U>&) noexcept {}
    T* allocate(size_t n) { return static_cast<T*>(LayerMemory::take(n * sizeof(T))); }
    void deallocate(T* p, size_t n) noexcept { LayerMemory::give(p, n * sizeof(T)); }
    // Grown without a value, the new elements are left as they are (no
    // zeroing of a layer about to be written over): see resizeForOverwrite.
    template <typename U> void construct(U* p) noexcept { ::new ((void*)p) U; }
    template <typename U, typename... Args> void construct(U* p, Args&&... args) { ::new ((void*)p) U(std::forward<Args>(args)...); }
    template <typename U> bool operator==(const LayerAllocator<U>&) const noexcept { return true; }
    template <typename U> bool operator!=(const LayerAllocator<U>&) const noexcept { return false; }
};

// A channel of a layer.
using LayerChannel = std::vector<float, LayerAllocator<float>>;

inline float hwRandom(float x, float y)
{
    float val = std::sin(x * 12.9898f + y * 78.233f) * 43758.5453123f;
    return val - std::floor(val);
}

// A lattice point's random value in 0..1, by integer hashing: the noise
// below takes several a pixel, and the sine hash (hwRandom) made the CRT's
// noise and static most of an export's time on Windows.
inline float hwLatticeRandom(int x, int y)
{
    uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    n ^= n >> 16;
    return (float)(n & 0xffffffu) * (1.0f / 16777216.0f);
}

inline float hwNoise2d(float x, float y)
{
    float ix = std::floor(x);
    float iy = std::floor(y);
    float fx = x - ix;
    float fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    // (Not a number, or out of int's range: one value, never an undefined conversion.)
    const bool inRange = std::abs(ix) < 1.0e9f && std::abs(iy) < 1.0e9f;
    const int cx = inRange ? (int)ix : 0, cy = inRange ? (int)iy : 0;
    float a = hwLatticeRandom(cx, cy);
    float b = hwLatticeRandom(cx + 1, cy);
    float c = hwLatticeRandom(cx, cy + 1);
    float d = hwLatticeRandom(cx + 1, cy + 1);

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
    LayerChannel r, g, b;
    int w = 0, h = 0;
    // Overscan: a layer may be larger than the frame, with more of the
    // picture on every side, for the tube's curvature, which looks beyond the
    // frame's edges. The frame's u in 0..1 is then u0 .. u0 + uScale of the
    // layer, and its v in 0..1 is v0 .. v0 + vScale. Without it (1), looking
    // beyond an edge repeats the edge.
    float u0 = 0.0f, uScale = 1.0f, v0 = 0.0f, vScale = 1.0f;

    void resize(int width, int height) { w = width; h = height; r.resize(w * h, 0.0f); g.resize(w * h, 0.0f); b.resize(w * h, 0.0f); }
    // Sized for a pass that writes every value: what is there is not cleared.
    void resizeForOverwrite(int width, int height) { w = width; h = height; r.resize(w * h); g.resize(w * h); b.resize(w * h); }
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

    static float channel(const LayerChannel& c, const Tap& tap)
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

inline int renderThreadCount(int maxThreads);
template <typename RowFn> void runRowsParallel(const RowFn& fn, int height, int numThreads);

// The most threads the render on this thread may use (0: all), for work that
// is not handed a count (clearing a new layer image, the aurora's rays). A
// render sets it while it runs (ScopedThreadCap): without it, that work used
// every core even with the export's CPU share or the preview's four threads.
inline int& threadCap()
{
    static thread_local int cap = 0;
    return cap;
}
struct ScopedThreadCap
{
    explicit ScopedThreadCap(int maxThreads) : previous(threadCap()) { threadCap() = juce::jmax(0, maxThreads); }
    ~ScopedThreadCap() { threadCap() = previous; }
    ScopedThreadCap(const ScopedThreadCap&) = delete;
    ScopedThreadCap& operator=(const ScopedThreadCap&) = delete;
    const int previous;
};

// The image as a layer, with `pad` empty columns added on each side and
// `rows` empty rows above and below it (see FloatRgb's overscan; the caller
// says what they are). Rows on up to `numThreads` threads (0: all).
inline void textImageToFloatRgb(const juce::Image& img, FloatRgb& out, int pad = 0, int rows = 0, int numThreads = 0)
{
    const int w = img.getWidth(), h = img.getHeight(), ow = w + 2 * pad;
    out.w = ow;
    out.h = h + 2 * rows;
    out.setOverscan(0);
    const size_t size = (size_t)ow * (size_t)out.h;
    for (auto* channel : { &out.r, &out.g, &out.b })
        if (channel->size() != size)
        {
            channel->clear(); // (Nothing kept to copy: every value is written below.)
            channel->resize(size);
        }
    // One bitmap lock and direct rows, instead of a lock per getPixelAt call.
    const juce::Image::BitmapData pixels(img, juce::Image::BitmapData::readOnly);
    jassert(pixels.pixelFormat == juce::Image::ARGB);
    runRowsParallel([&](int y)
    {
        const size_t start = (size_t)y * (size_t)ow;
        float* r = out.r.data() + start;
        float* g = out.g.data() + start;
        float* b = out.b.data() + start;
        std::fill(r, r + ow, 0.0f);
        std::fill(g, g + ow, 0.0f);
        std::fill(b, b + ow, 0.0f);
        const int imageRow = y - rows;
        if (imageRow < 0 || imageRow >= h) return;
        const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(imageRow));
        for (int x = 0; x < w; ++x)
        {
            // Most of a light layer is dark: nothing to convert there.
            if (row[x].getRed() == 0 && row[x].getGreen() == 0 && row[x].getBlue() == 0) continue;
            const auto c = row[x].getUnpremultiplied(); // As Colour/getPixelAt reports it.
            r[x + pad] = (float)c.getRed() / 255.0f;
            g[x + pad] = (float)c.getGreen() / 255.0f;
            b[x + pad] = (float)c.getBlue() / 255.0f;
        }
    }, out.h, renderThreadCount(numThreads));
}

// Box-filter downsample used to compute preview glow/bloom cheaply.
inline void downsampleBox(const FloatRgb& src, FloatRgb& dst, int factor, int numThreads = 0)
{
    if (factor < 1) factor = 1;
    if (src.w <= 0 || src.h <= 0) { dst.resize(0, 0); return; }
    if (factor <= 1) { dst = src; return; }
    int dw = (src.w + factor - 1) / factor;
    int dh = (src.h + factor - 1) / factor;
    dst.resizeForOverwrite(dw, dh);
    dst.setOverscanOf(src);
    runRowsParallel([&](int y)
    {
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
    }, dh, renderThreadCount(numThreads));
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
        // Several chunks a thread: rows differ in cost (the lyric's rows
        // against empty sky), and with one chunk each the threads given the
        // cheap rows sat waiting for the one given the dearest.
        batch->rowsPerChunk = juce::jmax(1, height / (numThreads * chunksPerThread));
        batch->chunks = (height + batch->rowsPerChunk - 1) / batch->rowsPerChunk;
        const int helpers = std::min({ batch->chunks - 1, numThreads - 1, maximumWorkers() });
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

    static constexpr int chunksPerThread = 8;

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

// A frame's working images, from LayerMemory (see there): JUCE's own software
// images take fresh memory each time, which Windows faults in page by page.
// Drawn into and read as SoftwareImageType's are; clearing a reused block
// is shared among the render threads.
class LayerImageType : public juce::ImageType
{
public:
    juce::ImagePixelData::Ptr create(juce::Image::PixelFormat format, int width, int height, bool clearImage) const override
    {
        return *new PixelData(format, width, height, clearImage);
    }
    int getTypeID() const override { return 0x4c61794c; } // ("LayL")

private:
    class PixelData : public juce::ImagePixelData
    {
    public:
        PixelData(juce::Image::PixelFormat format, int w, int h, bool clearImage)
            : juce::ImagePixelData(format, w, h),
              pixelStride(format == juce::Image::RGB ? 3 : (format == juce::Image::ARGB ? 4 : 1)),
              lineStride((pixelStride * juce::jmax(1, w) + 3) & ~3),
              bytes((size_t)lineStride * (size_t)juce::jmax(1, h)),
              data(static_cast<juce::uint8*>(LayerMemory::take(bytes)))
        {
            if (clearImage)
            {
                const int rows = juce::jmax(1, h);
                const auto clear = [this](int row) { std::memset(data + (size_t)row * (size_t)lineStride, 0, (size_t)lineStride); };
                if (bytes >= LayerMemory::smallest)
                    runRowsParallel(clear, rows, renderThreadCount(threadCap()));
                else
                    for (int row = 0; row < rows; ++row) clear(row);
            }
        }
        ~PixelData() override { LayerMemory::give(data, bytes); }

        std::unique_ptr<juce::LowLevelGraphicsContext> createLowLevelContext() override
        {
            sendDataChangeMessage();
            return std::make_unique<juce::LowLevelGraphicsSoftwareRenderer>(juce::Image(*this));
        }
        void initialiseBitmapData(juce::Image::BitmapData& bitmap, int x, int y, juce::Image::BitmapData::ReadWriteMode mode) override
        {
            const auto offset = (size_t)x * (size_t)pixelStride + (size_t)y * (size_t)lineStride;
            bitmap.data = data + offset;
            bitmap.size = bytes - offset;
            bitmap.pixelFormat = pixelFormat;
            bitmap.lineStride = lineStride;
            bitmap.pixelStride = pixelStride;
            if (mode != juce::Image::BitmapData::readOnly) sendDataChangeMessage();
        }
        Ptr clone() override
        {
            auto* copy = new PixelData(pixelFormat, width, height, false);
            std::memcpy(copy->data, data, bytes);
            return *copy;
        }
        std::unique_ptr<juce::ImageType> createType() const override { return std::make_unique<LayerImageType>(); }

    private:
        const int pixelStride, lineStride;
        const size_t bytes;
        juce::uint8* const data;
    };
};

// A blank working image of a frame (see LayerImageType).
inline juce::Image layerImage(juce::Image::PixelFormat format, int width, int height, bool clearImage)
{
    return juce::Image(format, width, height, clearImage, LayerImageType());
}

// Draws into `image` with JUCE's software renderer in horizontal bands at
// once: `draw` runs once per band, on the render threads, clipped to its
// band. The renderer fills pixels on one thread, and the visualizations'
// many large gradients (skyline towers, aurora rays) made it most of a
// frame's wait. `draw` must draw the same thing each time it is called.
inline void drawInBands(juce::Image& image, const std::function<void(juce::Graphics&)>& draw, int numThreads)
{
    const int height = image.getHeight();
    const int bands = juce::jlimit(1, 16, juce::jmin(numThreads, height / 48));
    if (bands < 2)
    {
        juce::Graphics g(image);
        draw(g);
        return;
    }
    const int bandHeight = (height + bands - 1) / bands;
    runRowsParallel([&](int band)
    {
        const juce::Rectangle<int> area(0, band * bandHeight, image.getWidth(), juce::jmin(bandHeight, height - band * bandHeight));
        if (area.isEmpty()) return;
        juce::Graphics g(image); // (Its own context: the bands only share the pixels, each its own rows.)
        g.reduceClipRegion(area);
        const ScopedThreadCap oneThread(1); // (The bands are the threads.)
        draw(g);
    }, bands, numThreads);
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
        downsampleBox(src, small, factor, numThreads);
        separableBlur(small, dst, frameReachX, frameReachY, weight, numThreads);
        return;
    }
    const int sw = src.w, sh = src.h;
    dst.resizeForOverwrite(sw, sh);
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
    // The horizontal taps depend only on the width, the reach and the
    // weights: kept per calling thread and built again only when one of
    // those changes (the same glow and bloom every frame of an export).
    struct XTable { int width = -1, taps = 0; float reach = 0.0f; std::vector<float> weights; std::vector<Tap> taps_; };
    static thread_local XTable table[2]; // (Glow and bloom alternate in one frame: two kept.)
    static thread_local int nextTable = 0;
    XTable* found = nullptr;
    for (auto& t : table)
        if (t.width == sw && t.taps == nx && t.reach == reachX && t.weights == wx) found = &t;
    if (found == nullptr)
    {
        found = &table[nextTable];
        nextTable = 1 - nextTable;
        found->width = sw;
        found->taps = nx;
        found->reach = reachX;
        found->weights = wx;
        found->taps_.resize((size_t)sw * (size_t)nx);
        for (int px = 0; px < sw; ++px)
            for (int i = -kx; i <= kx; ++i)
                found->taps_[(size_t)px * nx + (size_t)(i + kx)] = makeTap((float)px / (float)sw + reachX * (float)i / (float)kx,
                                                                           sw, wx[(size_t)(i + kx)] / sumX);
    }
    const auto& xTaps = found->taps_;
    FloatRgb rows;
    rows.resizeForOverwrite(sw, sh);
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
        static thread_local std::vector<Tap> yTaps; // (Reused by each worker: no allocation per row.)
        yTaps.resize((size_t)ny);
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

// A Gaussian blur of a picture in place (premultiplied ARGB; another format
// is made ARGB), of standard deviation `sigma` pixels: three box blurs each
// way (Wells' boxes for a Gaussian), edges held. Rows, then strips of
// columns, on the render threads (at most `maxThreads`, 0: all).
inline void gaussianBlur(juce::Image& image, float sigma, int maxThreads)
{
    if (!image.isValid() || !(sigma >= 0.3f)) return;
    if (image.getFormat() != juce::Image::ARGB) image = image.convertedToFormat(juce::Image::ARGB);
    const int w = image.getWidth(), h = image.getHeight();
    const int threads = renderThreadCount(maxThreads);
    // The three boxes' radii.
    const float wanted = std::sqrt(12.0f * sigma * sigma / 3.0f + 1.0f);
    int lower = (int)std::floor(wanted);
    if (lower % 2 == 0) --lower;
    const int upper = lower + 2;
    const int lowerCount = juce::roundToInt((12.0f * sigma * sigma - 3.0f * (float)(lower * lower) - 12.0f * (float)lower - 9.0f)
                                            / (-4.0f * (float)lower - 4.0f));
    int radii[3];
    for (int i = 0; i < 3; ++i) radii[i] = ((i < lowerCount ? lower : upper) - 1) / 2;
    std::vector<juce::uint8> a((size_t)w * (size_t)h * 4), b(a.size());
    {
        const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < h; ++y) std::memcpy(a.data() + (size_t)y * (size_t)w * 4, pixels.getLinePointer(y), (size_t)w * 4);
    }
    const auto across = [&](const juce::uint8* from, juce::uint8* to, int r)
    {
        runRowsParallel([&](int y)
        {
            const auto* in = from + (size_t)y * (size_t)w * 4;
            auto* out = to + (size_t)y * (size_t)w * 4;
            const int span = 2 * r + 1, half = span / 2;
            int sum[4] { 0, 0, 0, 0 };
            const auto at = [&](int x, int c) { return (int)in[(size_t)juce::jlimit(0, w - 1, x) * 4 + (size_t)c]; };
            for (int i = -r; i <= r; ++i)
                for (int c = 0; c < 4; ++c) sum[c] += at(i, c);
            for (int x = 0; x < w; ++x)
            {
                for (int c = 0; c < 4; ++c)
                {
                    out[(size_t)x * 4 + (size_t)c] = (juce::uint8)((sum[c] + half) / span);
                    sum[c] += at(x + r + 1, c) - at(x - r, c);
                }
            }
        }, h, threads);
    };
    constexpr int strip = 32;
    const auto down = [&](const juce::uint8* from, juce::uint8* to, int r)
    {
        runRowsParallel([&](int s)
        {
            const int x0 = s * strip, count = juce::jmin(strip, w - x0);
            const int span = 2 * r + 1, half = span / 2;
            int sum[strip * 4];
            std::fill(sum, sum + count * 4, 0);
            const auto line = [&](int y) { return from + ((size_t)juce::jlimit(0, h - 1, y) * (size_t)w + (size_t)x0) * 4; };
            for (int i = -r; i <= r; ++i)
            {
                const auto* in = line(i);
                for (int k = 0; k < count * 4; ++k) sum[k] += in[k];
            }
            for (int y = 0; y < h; ++y)
            {
                auto* out = to + ((size_t)y * (size_t)w + (size_t)x0) * 4;
                const auto* ahead = line(y + r + 1);
                const auto* behind = line(y - r);
                for (int k = 0; k < count * 4; ++k)
                {
                    out[k] = (juce::uint8)((sum[k] + half) / span);
                    sum[k] += ahead[k] - behind[k];
                }
            }
        }, (w + strip - 1) / strip, threads);
    };
    for (const int r : radii)
    {
        if (r < 1) continue;
        across(a.data(), b.data(), r);
        down(b.data(), a.data(), r);
    }
    juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) std::memcpy(pixels.getLinePointer(y), a.data() + (size_t)y * (size_t)w * 4, (size_t)w * 4);
}

// An unsharp mask of a picture in place (premultiplied ARGB): each pixel
// pushed away from a Gaussian blur of it (`sigma` pixels) by `strength`
// times the difference, kept within its alpha.
inline void sharpenImage(juce::Image& image, float strength, float sigma, int maxThreads)
{
    if (!image.isValid() || !(strength > 1.0e-3f)) return;
    if (image.getFormat() != juce::Image::ARGB) image = image.convertedToFormat(juce::Image::ARGB);
    auto soft = image.createCopy();
    gaussianBlur(soft, sigma, maxThreads);
    const int w = image.getWidth(), h = image.getHeight();
    juce::Image::BitmapData out(image, juce::Image::BitmapData::readWrite);
    const juce::Image::BitmapData blurred(soft, juce::Image::BitmapData::readOnly);
    runRowsParallel([&](int y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(y));
        const auto* smooth = reinterpret_cast<const juce::PixelARGB*>(blurred.getLinePointer(y));
        for (int x = 0; x < w; ++x)
        {
            const auto o = row[x], b = smooth[x];
            const auto push = [strength](int value, int around) { return (float)value + strength * (float)(value - around); };
            const float a = juce::jlimit(0.0f, 255.0f, push(o.getAlpha(), b.getAlpha()));
            const auto channel = [a](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, a, value)); };
            row[x].setARGB((juce::uint8)juce::roundToInt(a), channel(push(o.getRed(), b.getRed())), channel(push(o.getGreen(), b.getGreen())),
                           channel(push(o.getBlue(), b.getBlue())));
        }
    }, h, renderThreadCount(maxThreads));
}

// What a look's Sharpen amount (0..1) does to a picture `height` pixels tall:
// how strongly, and how wide the detail it finds (about a pixel at 1080).
inline float sharpenStrength(float amount) { return juce::jlimit(0.0f, 1.0f, amount) * 2.0f; }
inline float sharpenSigma(int height) { return juce::jmax(0.6f, (float)height / 1080.0f); }

// The blur a look's Blur amount (0..1) gives a picture `height` pixels tall.
inline float blurSigma(float amount, int height) { return juce::jlimit(0.0f, 1.0f, amount) * 0.02f * (float)height; }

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
