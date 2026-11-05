#include "TimelineVisuals.h"
#include <cmath>
#include <limits>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;

// As AudioVisualFeed's (AudioVisual.cpp): the same filters and sums, so the
// visualizers look as they do from the feed.
float toLufs(double meanSquare)
{
    return meanSquare > 1.0e-12 ? (float)(-0.691 + 10.0 * std::log10(meanSquare)) : -70.0f;
}

float shown(float sample)
{
    return std::isfinite(sample) ? juce::jlimit(-64.0f, 64.0f, sample) : 0.0f;
}

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float process(float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float)y;
    }
};

// ITU-R BS.1770 K-weighting: high shelf then high pass.
void kWeighting(double rate, Biquad& shelf, Biquad& highPass)
{
    {
        const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan(pi * f0 / rate);
        const double vh = std::pow(10.0, gain / 20.0), vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        shelf.b0 = (vh + vb * k / q + k * k) / a0;
        shelf.b1 = 2.0 * (k * k - vh) / a0;
        shelf.b2 = (vh - vb * k / q + k * k) / a0;
        shelf.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf.a2 = (1.0 - k / q + k * k) / a0;
    }
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan(pi * f0 / rate);
        const double a0 = 1.0 + k / q + k * k;
        highPass.b0 = 1.0; highPass.b1 = -2.0; highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (k * k - 1.0) / a0;
        highPass.a2 = (1.0 - k / q + k * k) / a0;
    }
}
}

TimelineVisuals::TimelineVisuals(MakeSound make) : juce::Thread("Timeline visualizers"), makeSound(std::move(make)) {}

TimelineVisuals::~TimelineVisuals() { stopThread(4000); }

void TimelineVisuals::analyse(const juce::String& newKey, double length, double rate)
{
    if (newKey == key) return;
    key = newKey;
    stopThread(4000);
    pendingKey = newKey;
    pendingLength = juce::jmax(0.0, length);
    pendingRate = rate > 0.0 ? rate : 48000.0;
    reading.reset(); // (A new sound: read afresh.)
    startThread(juce::Thread::Priority::low);
}

void TimelineVisuals::waitUntilDone(int timeoutMs)
{
    for (int waited = 0; isThreadRunning() && waited < timeoutMs; waited += 10) juce::Thread::sleep(10);
}

void TimelineVisuals::run()
{
    auto sound = makeSound ? makeSound() : nullptr;
    if (sound == nullptr) return;
    auto result = std::make_shared<Tables>();
    const double rate = pendingRate;
    result->rate = rate;
    result->columnLength = juce::jmax(1, juce::roundToInt(rate / 100.0));
    result->blockLength = juce::jmax(1, juce::roundToInt(rate / 10.0));
    const float lowCoeff = (float)std::exp(-2.0 * pi * 200.0 / rate);
    const float highCoeff = (float)std::exp(-2.0 * pi * 2500.0 / rate);
    Biquad shelf[2], highPass[2];
    for (int c = 0; c < 2; ++c) kWeighting(rate, shelf[c], highPass[c]);
    const auto total = (juce::int64)std::ceil(pendingLength * rate);
    result->columns.reserve((size_t)(total / result->columnLength + 1));
    result->energies.reserve((size_t)(total / result->blockLength + 1));
    AudioVisualFrame::Column current;
    float lowState = 0.0f, highState = 0.0f;
    int columnFill = 0, blockFill = 0;
    double blockEnergy = 0.0;
    constexpr int chunk = 8192;
    juce::AudioBuffer<float> block(2, chunk);
    for (juce::int64 position = 0; position < total; position += chunk)
    {
        if (threadShouldExit()) return;
        const int count = (int)juce::jmin((juce::int64)chunk, total - position);
        sound->read(block, count, (double)position / rate, rate);
        const float* left = block.getReadPointer(0);
        const float* right = block.getReadPointer(1);
        for (int i = 0; i < count; ++i)
        {
            const float l = shown(left[i]), r = shown(right[i]);
            const float mono = 0.5f * (l + r);
            lowState = mono + (lowState - mono) * lowCoeff;
            highState = mono + (highState - mono) * highCoeff;
            const float high = mono - highState;
            const float mid = highState - lowState;
            current.peak = juce::jmax(current.peak, std::abs(mono));
            current.peakL = juce::jmax(current.peakL, std::abs(l));
            current.peakR = juce::jmax(current.peakR, std::abs(r));
            current.rmsL += l * l;
            current.rmsR += r * r;
            current.low += lowState * lowState;
            current.mid += mid * mid;
            current.high += high * high;
            if (++columnFill >= result->columnLength)
            {
                const float n = (float)columnFill;
                current.low = std::sqrt(current.low / n);
                current.mid = std::sqrt(current.mid / n);
                current.high = std::sqrt(current.high / n);
                current.rmsL = std::sqrt(current.rmsL / n);
                current.rmsR = std::sqrt(current.rmsR / n);
                result->columns.push_back(current);
                current = {};
                columnFill = 0;
            }
            const float kl = highPass[0].process(shelf[0].process(l));
            const float kr = highPass[1].process(shelf[1].process(r));
            blockEnergy += (double)kl * kl + (double)kr * kr;
            if (++blockFill >= result->blockLength)
            {
                result->energies.push_back(blockEnergy / (double)blockFill);
                blockEnergy = 0.0;
                blockFill = 0;
            }
        }
    }
    {
        const std::lock_guard<std::mutex> lock(tablesLock);
        tables = std::move(result);
    }
    ++version;
}

std::shared_ptr<const AudioVisualFrame> TimelineVisuals::frameAt(double seconds)
{
    std::shared_ptr<const Tables> t;
    {
        const std::lock_guard<std::mutex> lock(tablesLock);
        t = tables;
    }
    if (t == nullptr) return nullptr;
    seconds = juce::jmax(0.0, std::isfinite(seconds) ? seconds : 0.0);
    if (lastFrame != nullptr && lastTables == t.get() && std::abs(lastSeconds - seconds) < 1.0e-9) return lastFrame;

    auto frame = std::make_shared<AudioVisualFrame>();
    const double rate = t->rate;
    frame->sampleRate = rate;
    const auto heard = (juce::int64)std::llround(seconds * rate); // Samples heard by then.
    // The samples just before it (the scope, spectrum, stereometer).
    constexpr int scope = AudioVisualFeed::scopeSamples;
    frame->left.assign((size_t)scope, 0.0f);
    frame->right.assign((size_t)scope, 0.0f);
    {
        if (reading == nullptr && makeSound) reading = makeSound();
        const juce::int64 first = heard - scope;
        const int skip = (int)juce::jlimit((juce::int64)0, (juce::int64)scope, -first); // Before the start: silence.
        if (reading != nullptr && skip < scope)
        {
            juce::AudioBuffer<float> block(2, scope - skip);
            reading->read(block, scope - skip, (double)(first + skip) / rate, rate);
            for (int i = 0; i < scope - skip; ++i)
            {
                frame->left[(size_t)(skip + i)] = shown(block.getSample(0, i));
                frame->right[(size_t)(skip + i)] = shown(block.getSample(1, i));
            }
        }
    }
    // The last ten seconds of columns (silent past the analysed end).
    const auto columnsDone = (int)juce::jmin((juce::int64)std::numeric_limits<int>::max(), heard / t->columnLength);
    const int columnCount = juce::jmin(columnsDone, AudioVisualFeed::maxColumns);
    frame->columns.resize((size_t)columnCount);
    for (int i = 0; i < columnCount; ++i)
    {
        const int index = columnsDone - columnCount + i;
        frame->columns[(size_t)i] = index < (int)t->columns.size() ? t->columns[(size_t)index] : AudioVisualFrame::Column {};
    }
    // The loudness blocks from the start (as the feed keeps them: up to an hour).
    const auto blocksDone = (int)juce::jmin((juce::int64)36000 * 1000, heard / t->blockLength);
    frame->historyEnd = blocksDone;
    frame->historyPhase = (float)(heard % t->blockLength) / (float)t->blockLength;
    const int stored = juce::jmin(blocksDone, 36000);
    std::vector<double> energies((size_t)stored, 0.0);
    for (int i = 0; i < stored; ++i)
    {
        const int index = blocksDone - stored + i;
        energies[(size_t)i] = index < (int)t->energies.size() ? t->energies[(size_t)index] : 0.0;
    }
    // From here as AudioVisualFeed::snapshot.
    const auto meanOfLast = [&](int count)
    {
        count = juce::jmin(count, (int)energies.size());
        if (count <= 0) return 0.0;
        double sum = 0.0;
        for (int i = (int)energies.size() - count; i < (int)energies.size(); ++i) sum += energies[(size_t)i];
        return sum / count;
    };
    frame->momentary = toLufs(meanOfLast(4));
    {
        constexpr int historyBlocks = 600, window = 10;
        const int count = (int)energies.size();
        for (int i = juce::jmax(0, count - historyBlocks); i < count; ++i)
        {
            double sum = 0.0;
            int used = 0;
            for (int k = juce::jmax(0, i - window + 1); k <= i; ++k) { sum += energies[(size_t)k]; ++used; }
            frame->history.push_back(toLufs(used > 0 ? sum / used : 0.0));
        }
    }
    frame->shortTerm = toLufs(meanOfLast(30));
    std::vector<double> windows;
    for (size_t i = 3; i < energies.size(); ++i)
    {
        const double window = (energies[i] + energies[i - 1] + energies[i - 2] + energies[i - 3]) * 0.25;
        if (toLufs(window) > -70.0f) windows.push_back(window);
    }
    if (!windows.empty())
    {
        double sum = 0.0;
        for (auto w : windows) sum += w;
        const float relativeGate = toLufs(sum / (double)windows.size()) - 10.0f;
        double gated = 0.0;
        int kept = 0;
        for (auto w : windows)
            if (toLufs(w) > relativeGate) { gated += w; ++kept; }
        frame->integrated = kept > 0 ? toLufs(gated / kept) : -70.0f;
    }
    lastFrame = frame;
    lastSeconds = seconds;
    lastTables = t.get();
    return frame;
}
