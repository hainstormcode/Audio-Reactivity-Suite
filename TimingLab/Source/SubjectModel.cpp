#include "SubjectModel.h"
#include "Edition.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>

#if TIMINGLAB_HAS_ONNXRUNTIME
 // The runtime is loaded when needed (not linked): its functions come from OrtGetApiBase.
 #define ORT_API_MANUAL_INIT
 #include <onnxruntime_cxx_api.h>
#endif

namespace Roto::Model
{
bool platformSupported()
{
   #if JUCE_MAC
    // Both slices of the bundled ONNX Runtime require macOS 13.4.
    if (__builtin_available(macOS 13.4, *)) return true;
    return false;
   #else
    return true;
   #endif
}

namespace
{
std::atomic<bool> wanted { true };
#if TIMINGLAB_HAS_ONNXRUNTIME
// How loading the runtime and the model went: 0 not tried yet (or under
// way), 1 it runs, -1 it does not (Runtime::problem says why). Read without
// loading it, so masking can plan with it on any thread.
std::atomic<int> loaded { 0 };
#endif

// Resampling one way with a tent as wide as the reduction (antialiased, as
// the resize SAM 2 was trained with): for each output sample, its taps.
struct Taps
{
    std::vector<int> first, count;
    std::vector<float> weights; // count[i] weights from first[i], at i * span.
    int span = 0;
};

Taps tapsFor(int from, int to)
{
    Taps taps;
    const double scale = (double)from / (double)to;
    const double support = juce::jmax(1.0, scale);
    taps.span = (int)std::ceil(support) * 2 + 2;
    taps.first.resize((size_t)to);
    taps.count.resize((size_t)to);
    taps.weights.assign((size_t)to * (size_t)taps.span, 0.0f);
    for (int o = 0; o < to; ++o)
    {
        const double centre = ((double)o + 0.5) * scale;
        const int lo = juce::jmax(0, (int)std::floor(centre - support));
        const int hi = juce::jmin(from, (int)std::ceil(centre + support));
        double sum = 0.0;
        int n = 0;
        for (int i = lo; i < hi && n < taps.span; ++i, ++n)
        {
            const double w = juce::jmax(0.0, 1.0 - std::abs((double)i + 0.5 - centre) / support);
            taps.weights[(size_t)o * (size_t)taps.span + (size_t)n] = (float)w;
            sum += w;
        }
        if (sum <= 0.0)
        {
            // (Upsampling past the last sample: the nearest.)
            n = 1;
            taps.weights[(size_t)o * (size_t)taps.span] = 1.0f;
            sum = 1.0;
            taps.first[(size_t)o] = juce::jlimit(0, from - 1, (int)centre);
        }
        else
            taps.first[(size_t)o] = lo;
        taps.count[(size_t)o] = n;
        for (int k = 0; k < n; ++k) taps.weights[(size_t)o * (size_t)taps.span + (size_t)k] /= (float)sum;
    }
    return taps;
}

// A frame as the encoder takes it: side x side, planar RGB, 0..1.
std::vector<float> squeezed(const juce::Image& frame)
{
    const int w = frame.getWidth(), h = frame.getHeight();
    std::vector<float> planar((size_t)3 * side * side, 0.0f);
    if (w <= 0 || h <= 0) return planar;
    // Rows first (each row to `side` across), then columns.
    std::vector<float> rows((size_t)h * side * 3);
    const auto across = tapsFor(w, side), down = tapsFor(h, side);
    const juce::Image::BitmapData pixels(frame, juce::Image::BitmapData::readOnly);
    std::vector<float> line((size_t)w * 3);
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            line[(size_t)x * 3] = c.getFloatRed();
            line[(size_t)x * 3 + 1] = c.getFloatGreen();
            line[(size_t)x * 3 + 2] = c.getFloatBlue();
        }
        for (int o = 0; o < side; ++o)
        {
            float r = 0, g = 0, b = 0;
            const float* wt = &across.weights[(size_t)o * (size_t)across.span];
            for (int k = 0; k < across.count[(size_t)o]; ++k)
            {
                const float* p = &line[(size_t)(across.first[(size_t)o] + k) * 3];
                r += wt[k] * p[0];
                g += wt[k] * p[1];
                b += wt[k] * p[2];
            }
            float* out = &rows[((size_t)y * side + (size_t)o) * 3];
            out[0] = r;
            out[1] = g;
            out[2] = b;
        }
    }
    const size_t plane = (size_t)side * side;
    for (int o = 0; o < side; ++o)
    {
        const float* wt = &down.weights[(size_t)o * (size_t)down.span];
        for (int x = 0; x < side; ++x)
        {
            float r = 0, g = 0, b = 0;
            for (int k = 0; k < down.count[(size_t)o]; ++k)
            {
                const float* p = &rows[((size_t)(down.first[(size_t)o] + k) * side + (size_t)x) * 3];
                r += wt[k] * p[0];
                g += wt[k] * p[1];
                b += wt[k] * p[2];
            }
            const size_t i = (size_t)o * side + (size_t)x;
            planar[i] = juce::jlimit(0.0f, 1.0f, r);
            planar[plane + i] = juce::jlimit(0.0f, 1.0f, g);
            planar[plane * 2 + i] = juce::jlimit(0.0f, 1.0f, b);
        }
    }
    return planar;
}

#if TIMINGLAB_HAS_ONNXRUNTIME
struct Runtime
{
    juce::String problem;
    std::unique_ptr<juce::DynamicLibrary> library;
    std::unique_ptr<Ort::Env> env;
    std::unique_ptr<Ort::MemoryInfo> cpu;
    std::unique_ptr<Ort::Session> encoder, decoder, attention, memoryEncoder;
    bool ready = false;
    // Core ML's (the Mac), set once prepared; until then, and if they fail, the processor's.
    std::unique_ptr<Ort::Session> fastEncoder, fastAttention;
    std::atomic<bool> fast { false };
};

juce::File executableFolder() { return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory(); }

juce::Array<juce::File> runtimePlaces()
{
    const auto folder = executableFolder();
#if JUCE_MAC
    return { folder.getSiblingFile("Frameworks").getChildFile("libonnxruntime.dylib"), folder.getChildFile("libonnxruntime.dylib") };
#elif JUCE_WINDOWS
    return { folder.getChildFile("onnxruntime.dll") };
#else
    return { folder.getChildFile("libonnxruntime.so") };
#endif
}

juce::Array<juce::File> modelPlaces()
{
    const auto folder = executableFolder();
    return { folder.getSiblingFile("Resources").getChildFile("SubjectModel"), folder.getChildFile("SubjectModel") };
}

const char* const modelNames[] { "encoder.onnx", "decoder.onnx", "memory_attention.onnx", "memory_encoder.onnx" };

// Where the runtime and the models are (empty: not installed).
struct Installation
{
    juce::File library, models;
    bool complete() const { return library != juce::File() && models != juce::File(); }
};

const Installation& installation()
{
    static const Installation found = []
    {
        Installation install;
        for (const auto& file : runtimePlaces())
            if (file.existsAsFile()) { install.library = file; break; }
        for (const auto& folder : modelPlaces())
            if (std::all_of(std::begin(modelNames), std::end(modelNames), [&](const char* name) { return folder.getChildFile(name).existsAsFile(); }))
            {
                install.models = folder;
                break;
            }
        return install;
    }();
    return found;
}

// Why the installation cannot run the model ("" when it is all there).
juce::String installationProblem(const Installation& install)
{
    if (!platformSupported()) return "smart masking requires macOS 13.4 or later";
    if (install.library == juce::File()) return "ONNX Runtime is not installed with the app";
    if (install.models == juce::File()) return "the masking model is not installed with the app";
    return {};
}

Runtime* load()
{
    auto* runtime = new Runtime(); // Kept for the program's life (the runtime is never unloaded).
    const auto& install = installation();
    const auto libraryFile = install.library, models = install.models;
    runtime->problem = installationProblem(install);
    if (runtime->problem.isNotEmpty()) return runtime;
    runtime->library = std::make_unique<juce::DynamicLibrary>();
    if (!runtime->library->open(libraryFile.getFullPathName()))
    {
        runtime->problem = "ONNX Runtime did not load (" + libraryFile.getFullPathName() + ")";
        return runtime;
    }
    using GetApiBase = const OrtApiBase*(ORT_API_CALL*)();
    const auto getApiBase = (GetApiBase)runtime->library->getFunction("OrtGetApiBase");
    const OrtApi* api = getApiBase != nullptr ? getApiBase()->GetApi(ORT_API_VERSION) : nullptr;
    if (api == nullptr) { runtime->problem = "this ONNX Runtime is too old"; return runtime; }
    Ort::InitApi(api);
    try
    {
        runtime->env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_ERROR, "Timing Lab masking");
        runtime->cpu = std::make_unique<Ort::MemoryInfo>(Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault));
        Ort::SessionOptions options;
        // Two trackings (on and back) can run at once: each takes half the cores.
        options.SetIntraOpNumThreads(juce::jmax(1, juce::SystemStats::getNumPhysicalCpus() / 2));
        options.SetInterOpNumThreads(1);
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        // Threads rest between frames rather than spin (the app plays video meanwhile).
        options.AddConfigEntry("session.intra_op.allow_spinning", "0");
        const auto open = [&](const char* name)
        {
            const auto path = models.getChildFile(name).getFullPathName();
#if JUCE_WINDOWS
            return std::make_unique<Ort::Session>(*runtime->env, path.toWideCharPointer(), options);
#else
            return std::make_unique<Ort::Session>(*runtime->env, path.toRawUTF8(), options);
#endif
        };
        runtime->encoder = open("encoder.onnx");
        runtime->decoder = open("decoder.onnx");
        runtime->attention = open("memory_attention.onnx");
        runtime->memoryEncoder = open("memory_encoder.onnx");
        runtime->ready = true;
    }
    catch (const std::exception& e)
    {
        runtime->problem = juce::String("the masking model did not load: ") + e.what();
    }
#if JUCE_MAC
    // Core ML, prepared in the background (masking meanwhile on the processor).
    if (runtime->ready && models.getChildFile("memory_attention_fixed.onnx").existsAsFile()
        && juce::SystemStats::getEnvironmentVariable("TIMINGLAB_MODEL_CPU", {}).isEmpty())
        std::thread([runtime, models]
        {
            // (Core ML keeps what it prepared by the model's path: a folder of
            // its own for each model installed, so another one there is not
            // run as the one prepared before. Prepared all through, it is
            // marked so: a folder left half written (the app quit while it
            // prepared) is cleared and prepared again, as is one that fails.)
            juce::String which;
            for (const auto* name : { "encoder.onnx", "memory_attention_fixed.onnx" })
                which << juce::String::toHexString(models.getChildFile(name).getSize()) << "-";
            const auto cache = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                   .getChildFile("Caches/Hainstorm").getChildFile(Edition::productName).getChildFile("CoreML")
                                   .getChildFile(which.dropLastCharacters(1));
            const auto prepared = cache.getChildFile("prepared");
            // (What was prepared for models no longer installed goes.)
            for (const auto& old : cache.getParentDirectory().findChildFiles(juce::File::findFilesAndDirectories, false))
                if (old != cache) old.deleteRecursively();
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (attempt > 0 || !prepared.existsAsFile()) cache.deleteRecursively();
                cache.createDirectory();
                try
                {
                    Ort::SessionOptions options;
                    options.SetIntraOpNumThreads(2);
                    options.SetInterOpNumThreads(1);
                    options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
                    options.AddConfigEntry("session.intra_op.allow_spinning", "0");
                    options.AppendExecutionProvider("CoreML", { { "ModelFormat", "MLProgram" }, { "MLComputeUnits", "CPUAndGPU" },
                                                                { "ModelCacheDirectory", cache.getFullPathName().toStdString() } });
                    auto encoder = std::make_unique<Ort::Session>(*runtime->env, models.getChildFile("encoder.onnx").getFullPathName().toRawUTF8(), options);
                    auto attention = std::make_unique<Ort::Session>(*runtime->env, models.getChildFile("memory_attention_fixed.onnx").getFullPathName().toRawUTF8(), options);
                    prepared.replaceWithText("ok");
                    runtime->fastEncoder = std::move(encoder);
                    runtime->fastAttention = std::move(attention);
                    runtime->fast = true;
                    return;
                }
                catch (const std::exception& e)
                {
                    DBG("Masking model: Core ML not used: " << e.what());
                }
            }
        }).detach();
#endif
    return runtime;
}

Runtime& runtime()
{
    static Runtime* once = []
    {
        auto* runtime = load();
        loaded = runtime->ready ? 1 : -1;
        return runtime;
    }();
    return *once;
}

Ort::Value tensor(const std::vector<float>& data, std::initializer_list<int64_t> shape)
{
    std::vector<int64_t> dims(shape);
    return Ort::Value::CreateTensor<float>(*runtime().cpu, const_cast<float*>(data.data()), data.size(), dims.data(), dims.size());
}

Ort::Value tensor(const std::vector<int64_t>& data, std::initializer_list<int64_t> shape)
{
    std::vector<int64_t> dims(shape);
    return Ort::Value::CreateTensor<int64_t>(*runtime().cpu, const_cast<int64_t*>(data.data()), data.size(), dims.data(), dims.size());
}

bool run(Ort::Session& session, const std::vector<const char*>& inputNames, std::vector<Ort::Value>& inputs,
         const std::vector<const char*>& outputNames, std::vector<Ort::Value>& outputs)
{
    try
    {
        outputs = session.Run(Ort::RunOptions { nullptr }, inputNames.data(), inputs.data(), inputs.size(), outputNames.data(),
                              outputNames.size());
        return outputs.size() == outputNames.size();
    }
    catch (const std::exception& e)
    {
        DBG("Masking model: " << e.what());
        return false;
    }
}

void copyOut(const Ort::Value& value, std::vector<float>& out)
{
    const auto count = value.GetTensorTypeAndShapeInfo().GetElementCount();
    const float* data = value.GetTensorData<float>();
    out.assign(data, data + count);
}
#endif
}

bool installed()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    return wanted.load() && installation().complete();
#else
    return false;
#endif
}

void prepare()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    static std::once_flag started;
    if (usable())
        std::call_once(started, [] { std::thread([] { runtime(); }).detach(); });
#endif
}

bool usable()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    return platformSupported() && installed() && loaded.load() >= 0;
#else
    return false;
#endif
}

bool available()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    return usable() && runtime().ready;
#else
    return false;
#endif
}

juce::String problem()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    if (!wanted.load()) return "turned off";
    if (const auto missing = installationProblem(installation()); missing.isNotEmpty()) return missing;
    // (Still loading, or not asked for yet: nothing is known to be wrong, and
    // asking does not load it.)
    if (loaded.load() == 0) return {};
    return runtime().problem;
#else
    return "built without ONNX Runtime";
#endif
}

void setEnabled(bool enabled) { wanted = enabled; }
bool enabled() { return wanted.load(); }

bool accelerated()
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    return available() && runtime().fast.load();
#else
    return false;
#endif
}

float stability(const Logits& mask)
{
    size_t inside = 0, around = 0;
    for (const float v : mask)
    {
        inside += v > 0.05f ? 1 : 0;
        around += v > -0.05f ? 1 : 0;
    }
    return around > 0 ? (float)inside / (float)around : 1.0f;
}

bool encode(const juce::Image& frame, Features& out)
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    if (!available() || !frame.isValid()) return false;
    const auto image = squeezed(frame);
    std::vector<Ort::Value> inputs;
    inputs.push_back(tensor(image, { 1, 3, side, side }));
    std::vector<Ort::Value> outputs;
    auto& rt = runtime();
    bool done = false;
    if (rt.fast.load())
    {
        done = run(*rt.fastEncoder, { "image" }, inputs, { "features", "high0", "high1" }, outputs);
        if (!done) rt.fast = false; // (Core ML failed: the processor from now on.)
    }
    if (!done && !run(*rt.encoder, { "image" }, inputs, { "features", "high0", "high1" }, outputs)) return false;
    copyOut(outputs[0], out.top);
    copyOut(outputs[1], out.high0);
    copyOut(outputs[2], out.high1);
    return out.top.size() == (size_t)channels * featureSide * featureSide;
#else
    juce::ignoreUnused(frame, out);
    return false;
#endif
}

bool decode(const std::vector<float>& features, bool conditioned, const Features& frame, const std::vector<juce::Point<float>>& points,
            const std::vector<float>& labels, const Logits* maskInput, Decoded& out)
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    if (!available() || features.size() != (size_t)channels * featureSide * featureSide) return false;
    // No points: one that is none (tracking).
    std::vector<float> xy, kinds;
    for (size_t i = 0; i < points.size() && i < labels.size(); ++i)
    {
        xy.push_back(points[i].x * (float)side);
        xy.push_back(points[i].y * (float)side);
        kinds.push_back(labels[i]);
    }
    if (kinds.empty())
    {
        xy = { 0.0f, 0.0f };
        kinds = { -1.0f };
    }
    const std::vector<float> noMask((size_t)maskSide * maskSide, 0.0f);
    const std::vector<float> hasMask { maskInput != nullptr ? 1.0f : 0.0f }, withMemory { conditioned ? 1.0f : 0.0f };
    std::vector<Ort::Value> inputs;
    const auto n = (int64_t)kinds.size();
    inputs.push_back(tensor(features, { 1, channels, featureSide, featureSide }));
    inputs.push_back(tensor(frame.high0, { 1, 32, featureSide * 4, featureSide * 4 }));
    inputs.push_back(tensor(frame.high1, { 1, 64, featureSide * 2, featureSide * 2 }));
    inputs.push_back(tensor(xy, { 1, n, 2 }));
    inputs.push_back(tensor(kinds, { 1, n }));
    inputs.push_back(tensor(maskInput != nullptr ? *maskInput : noMask, { 1, 1, maskSide, maskSide }));
    inputs.push_back(tensor(hasMask, { 1 }));
    inputs.push_back(tensor(withMemory, { 1 }));
    std::vector<Ort::Value> outputs;
    if (!run(*runtime().decoder, { "features", "high0", "high1", "points", "labels", "mask_input", "has_mask", "with_memory" }, inputs,
             { "masks", "iou", "pointers", "object_score" }, outputs))
        return false;
    std::vector<float> masks, iou, pointers, score;
    copyOut(outputs[0], masks);
    copyOut(outputs[1], iou);
    copyOut(outputs[2], pointers);
    copyOut(outputs[3], score);
    const size_t area = (size_t)maskSide * maskSide;
    if (masks.size() != area * maskCount || iou.size() != maskCount || pointers.size() != (size_t)channels * maskCount || score.empty())
        return false;
    for (int k = 0; k < maskCount; ++k)
    {
        out.masks[(size_t)k].assign(masks.begin() + (std::ptrdiff_t)(area * (size_t)k), masks.begin() + (std::ptrdiff_t)(area * (size_t)(k + 1)));
        out.iou[(size_t)k] = iou[(size_t)k];
        out.pointers[(size_t)k].assign(pointers.begin() + (std::ptrdiff_t)((size_t)channels * (size_t)k),
                                       pointers.begin() + (std::ptrdiff_t)((size_t)channels * (size_t)(k + 1)));
    }
    out.objectScore = score[0];
    return true;
#else
    juce::ignoreUnused(features, conditioned, frame, points, labels, maskInput, out);
    return false;
#endif
}

bool remember(const Features& frame, const Logits& mask, bool prompted, float objectScore, std::vector<float>& memory)
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    if (!available() || mask.size() != (size_t)maskSide * maskSide) return false;
    const std::vector<float> binarize { prompted ? 1.0f : 0.0f }, score { objectScore };
    std::vector<Ort::Value> inputs;
    inputs.push_back(tensor(frame.top, { 1, channels, featureSide, featureSide }));
    inputs.push_back(tensor(mask, { 1, 1, maskSide, maskSide }));
    inputs.push_back(tensor(binarize, { 1 }));
    inputs.push_back(tensor(score, { 1, 1 }));
    std::vector<Ort::Value> outputs;
    if (!run(*runtime().memoryEncoder, { "features", "mask", "binarize", "object_score" }, inputs, { "memory" }, outputs)) return false;
    copyOut(outputs[0], memory);
    return memory.size() == (size_t)memoryChannels * featureSide * featureSide;
#else
    juce::ignoreUnused(frame, mask, prompted, objectScore, memory);
    return false;
#endif
}

bool condition(const Features& frame, const std::vector<Recalled>& memories, const std::vector<Pointer>& pointers, std::vector<float>& out)
{
#if TIMINGLAB_HAS_ONNXRUNTIME
    if (!available() || memories.empty() || pointers.empty()) return false;
    const size_t memorySize = (size_t)memoryChannels * featureSide * featureSide;
    std::vector<float> memory;
    memory.reserve(memorySize * memories.size());
    std::vector<int64_t> slots;
    for (const auto& recalled : memories)
    {
        if (recalled.memory == nullptr || recalled.memory->size() != memorySize) return false;
        memory.insert(memory.end(), recalled.memory->begin(), recalled.memory->end());
        slots.push_back(juce::jlimit(0, memoryFrames - 1, recalled.slot));
    }
    std::vector<float> pointerData, offsets;
    for (const auto& pointer : pointers)
    {
        if (pointer.pointer == nullptr || pointer.pointer->size() != (size_t)channels) return false;
        pointerData.insert(pointerData.end(), pointer.pointer->begin(), pointer.pointer->end());
        offsets.push_back(pointer.offset);
    }
    std::vector<Ort::Value> outputs;
    auto& rt = runtime();
    bool done = false;
    if (rt.fast.load() && memories.size() <= (size_t)fixedMemories && pointers.size() <= (size_t)fixedPointers)
    {
        // Core ML's fixed shapes: padded, the padding masked out.
        std::vector<float> memoryValid((size_t)fixedMemories, 0.0f), pointerValid((size_t)fixedPointers, 0.0f);
        std::fill(memoryValid.begin(), memoryValid.begin() + (std::ptrdiff_t)memories.size(), 1.0f);
        std::fill(pointerValid.begin(), pointerValid.begin() + (std::ptrdiff_t)pointers.size(), 1.0f);
        auto paddedMemory = memory;
        paddedMemory.resize(memorySize * (size_t)fixedMemories, 0.0f);
        auto paddedSlots = slots;
        paddedSlots.resize((size_t)fixedMemories, 0);
        auto paddedPointers = pointerData;
        paddedPointers.resize((size_t)channels * (size_t)fixedPointers, 0.0f);
        auto paddedOffsets = offsets;
        paddedOffsets.resize((size_t)fixedPointers, 0.0f);
        std::vector<Ort::Value> inputs;
        inputs.push_back(tensor(frame.top, { 1, channels, featureSide, featureSide }));
        inputs.push_back(tensor(paddedMemory, { fixedMemories, memoryChannels, featureSide, featureSide }));
        inputs.push_back(tensor(paddedSlots, { fixedMemories }));
        inputs.push_back(tensor(memoryValid, { fixedMemories }));
        inputs.push_back(tensor(paddedPointers, { fixedPointers, channels }));
        inputs.push_back(tensor(paddedOffsets, { fixedPointers }));
        inputs.push_back(tensor(pointerValid, { fixedPointers }));
        done = run(*rt.fastAttention, { "features", "memory", "memory_slot", "memory_valid", "pointers", "pointer_offsets", "pointer_valid" },
                   inputs, { "conditioned" }, outputs);
        if (!done) rt.fast = false;
    }
    if (!done)
    {
        std::vector<Ort::Value> inputs;
        inputs.push_back(tensor(frame.top, { 1, channels, featureSide, featureSide }));
        inputs.push_back(tensor(memory, { (int64_t)memories.size(), memoryChannels, featureSide, featureSide }));
        inputs.push_back(tensor(slots, { (int64_t)slots.size() }));
        inputs.push_back(tensor(pointerData, { (int64_t)pointers.size(), channels }));
        inputs.push_back(tensor(offsets, { (int64_t)offsets.size() }));
        if (!run(*rt.attention, { "features", "memory", "memory_slot", "pointers", "pointer_offsets" }, inputs, { "conditioned" }, outputs))
            return false;
    }
    copyOut(outputs[0], out);
    return out.size() == (size_t)channels * featureSide * featureSide;
#else
    juce::ignoreUnused(frame, memories, pointers, out);
    return false;
#endif
}
}
