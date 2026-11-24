#include "SubjectTracker.h"
#include "Edition.h"
#include "SubjectModel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <numeric>
#include <functional>
#include <map>

namespace Roto
{
namespace
{
// Bumped when the cut changes: older cache files are not used.
constexpr int algorithmVersion = 5;
// The cut is made at most this many pixels across: thin outlines (drawn
// animation, hair) survive it, and a frame takes some 30-60 ms.
constexpr int gridSide = 640;

// --- Hashing (names the cache files) -------------------------------------------------------------------

struct Hasher
{
    juce::uint64 value = 1469598103934665603ull;
    void bytes(const void* data, size_t size)
    {
        const auto* p = static_cast<const juce::uint8*>(data);
        for (size_t i = 0; i < size; ++i) value = (value ^ p[i]) * 1099511628211ull;
    }
    template <typename T> void add(T v) { bytes(&v, sizeof v); }
    void add(const juce::String& text) { bytes(text.toRawUTF8(), text.getNumBytesAsUTF8()); }
    void add(const std::vector<Stroke>& strokes)
    {
        add((int)strokes.size());
        for (const auto& stroke : strokes)
        {
            add((int)stroke.keep);
            add(stroke.radius);
            add((int)stroke.points.size());
            for (const auto& point : stroke.points)
            {
                add(point.x);
                add(point.y);
            }
        }
    }
};

// --- Distances (Felzenszwalb and Huttenlocher's exact transform) -----------------------------------------

void distance1d(const float* f, int n, float* d, int* v, float* z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -1.0e20f;
    z[1] = 1.0e20f;
    for (int q = 1; q < n; ++q)
    {
        float s = ((f[q] + (float)q * q) - (f[v[k]] + (float)v[k] * v[k])) / (2.0f * (float)(q - v[k]));
        while (s <= z[k] && k > 0)
        {
            --k;
            s = ((f[q] + (float)q * q) - (f[v[k]] + (float)v[k] * v[k])) / (2.0f * (float)(q - v[k]));
        }
        if (s <= z[k]) { v[k] = q; z[k + 1] = 1.0e20f; continue; }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = 1.0e20f;
    }
    k = 0;
    for (int q = 0; q < n; ++q)
    {
        while (z[k + 1] < (float)q) ++k;
        const float dq = (float)(q - v[k]);
        d[q] = dq * dq + f[v[k]];
    }
}

// Each pixel's distance (in pixels) to the nearest one that is set.
std::vector<float> distanceTo(const std::vector<juce::uint8>& set, int width, int height)
{
    const int n = juce::jmax(width, height);
    std::vector<float> grid((size_t)width * (size_t)height), f((size_t)n), d((size_t)n), z((size_t)n + 1);
    std::vector<int> v((size_t)n);
    for (size_t i = 0; i < grid.size(); ++i) grid[i] = set[i] != 0 ? 0.0f : 1.0e20f;
    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y) f[(size_t)y] = grid[(size_t)y * (size_t)width + (size_t)x];
        distance1d(f.data(), height, d.data(), v.data(), z.data());
        for (int y = 0; y < height; ++y) grid[(size_t)y * (size_t)width + (size_t)x] = d[(size_t)y];
    }
    for (int y = 0; y < height; ++y)
    {
        float* row = grid.data() + (size_t)y * (size_t)width;
        std::copy(row, row + width, f.begin());
        distance1d(f.data(), width, d.data(), v.data(), z.data());
        for (int x = 0; x < width; ++x) row[x] = std::sqrt(juce::jmin(d[(size_t)x], 1.0e12f));
    }
    return grid;
}

// --- Colour models (Gaussian mixtures, as GrabCut has) -------------------------------------------------

class Mixture
{
public:
    // From samples (three a colour), `parts` Gaussians at most.
    void fit(const std::vector<float>& samples, int wanted, juce::uint32 seed)
    {
        parts.clear();
        const int n = (int)(samples.size() / 3);
        if (n < 8)
        {
            Part broad;
            for (int c = 0; c < 3; ++c) broad.mean[c] = n > 0 ? samples[(size_t)c] : 128.0;
            setCovariance(broad, { 2500.0, 0, 0, 0, 2500.0, 0, 0, 0, 2500.0 });
            broad.logWeight = 0.0;
            parts.push_back(broad);
            return;
        }
        const int k = juce::jlimit(1, wanted, n / 12);
        // k-means++ seeds, then a few rounds of k-means.
        juce::Random random((juce::int64)seed);
        std::vector<std::array<double, 3>> centres;
        const auto at = [&](int i) { return &samples[(size_t)i * 3]; };
        {
            const int first = random.nextInt(n);
            centres.push_back({ at(first)[0], at(first)[1], at(first)[2] });
        }
        std::vector<double> nearest((size_t)n, 1.0e30);
        while ((int)centres.size() < k)
        {
            double total = 0.0;
            const auto& last = centres.back();
            for (int i = 0; i < n; ++i)
            {
                const auto* s = at(i);
                const double d = sq(s[0] - last[0]) + sq(s[1] - last[1]) + sq(s[2] - last[2]);
                nearest[(size_t)i] = juce::jmin(nearest[(size_t)i], d);
                total += nearest[(size_t)i];
            }
            if (total <= 1.0e-9) break;
            double pick = random.nextDouble() * total;
            int chosen = n - 1;
            for (int i = 0; i < n; ++i)
                if ((pick -= nearest[(size_t)i]) <= 0.0) { chosen = i; break; }
            centres.push_back({ at(chosen)[0], at(chosen)[1], at(chosen)[2] });
        }
        std::vector<int> label((size_t)n, 0);
        for (int round = 0; round < 6; ++round)
        {
            for (int i = 0; i < n; ++i)
            {
                const auto* s = at(i);
                double best = 1.0e30;
                for (size_t c = 0; c < centres.size(); ++c)
                {
                    const double d = sq(s[0] - centres[c][0]) + sq(s[1] - centres[c][1]) + sq(s[2] - centres[c][2]);
                    if (d < best) { best = d; label[(size_t)i] = (int)c; }
                }
            }
            std::vector<std::array<double, 4>> sums(centres.size(), { 0, 0, 0, 0 });
            for (int i = 0; i < n; ++i)
            {
                auto& sum = sums[(size_t)label[(size_t)i]];
                for (int c = 0; c < 3; ++c) sum[(size_t)c] += at(i)[c];
                sum[3] += 1.0;
            }
            for (size_t c = 0; c < centres.size(); ++c)
                if (sums[c][3] > 0.0)
                    for (int j = 0; j < 3; ++j) centres[c][(size_t)j] = sums[c][(size_t)j] / sums[c][3];
        }
        // Each cluster a Gaussian.
        for (size_t c = 0; c < centres.size(); ++c)
        {
            double count = 0.0;
            std::array<double, 9> cov {};
            for (int i = 0; i < n; ++i)
            {
                if (label[(size_t)i] != (int)c) continue;
                const auto* s = at(i);
                const double d[3] { s[0] - centres[c][0], s[1] - centres[c][1], s[2] - centres[c][2] };
                for (int r = 0; r < 3; ++r)
                    for (int q = 0; q < 3; ++q) cov[(size_t)(r * 3 + q)] += d[r] * d[q];
                count += 1.0;
            }
            if (count < 1.0) continue;
            for (auto& value : cov) value /= count;
            for (int r = 0; r < 3; ++r) cov[(size_t)(r * 4)] += 16.0; // At least 4 levels of spread.
            Part part;
            for (int j = 0; j < 3; ++j) part.mean[j] = centres[c][(size_t)j];
            setCovariance(part, cov);
            part.logWeight = std::log(count / n);
            parts.push_back(part);
        }
    }

    // log p(colour).
    float logLikelihood(const float* colour) const
    {
        double best = -1.0e30;
        double terms[8];
        int count = 0;
        for (const auto& part : parts)
        {
            const double d0 = colour[0] - part.mean[0], d1 = colour[1] - part.mean[1], d2 = colour[2] - part.mean[2];
            const auto& m = part.inverse;
            const double q = d0 * (m[0] * d0 + m[1] * d1 + m[2] * d2) + d1 * (m[3] * d0 + m[4] * d1 + m[5] * d2)
                           + d2 * (m[6] * d0 + m[7] * d1 + m[8] * d2);
            const double value = part.logWeight + part.logNorm - 0.5 * q;
            terms[count++] = value;
            best = juce::jmax(best, value);
        }
        double sum = 0.0;
        for (int i = 0; i < count; ++i) sum += std::exp(terms[i] - best);
        return (float)juce::jmax(-80.0, best + std::log(juce::jmax(1.0e-300, sum)));
    }

private:
    struct Part
    {
        double mean[3] {};
        std::array<double, 9> inverse {};
        double logNorm = 0.0, logWeight = 0.0;
    };
    std::vector<Part> parts;

    static double sq(double v) { return v * v; }
    static void setCovariance(Part& part, const std::array<double, 9>& c)
    {
        const double det = c[0] * (c[4] * c[8] - c[5] * c[7]) - c[1] * (c[3] * c[8] - c[5] * c[6]) + c[2] * (c[3] * c[7] - c[4] * c[6]);
        const double safe = juce::jmax(det, 1.0e-6);
        auto& m = part.inverse;
        m[0] = (c[4] * c[8] - c[5] * c[7]) / safe;
        m[1] = (c[2] * c[7] - c[1] * c[8]) / safe;
        m[2] = (c[1] * c[5] - c[2] * c[4]) / safe;
        m[3] = (c[5] * c[6] - c[3] * c[8]) / safe;
        m[4] = (c[0] * c[8] - c[2] * c[6]) / safe;
        m[5] = (c[2] * c[3] - c[0] * c[5]) / safe;
        m[6] = (c[3] * c[7] - c[4] * c[6]) / safe;
        m[7] = (c[1] * c[6] - c[0] * c[7]) / safe;
        m[8] = (c[0] * c[4] - c[1] * c[3]) / safe;
        part.logNorm = -0.5 * (3.0 * std::log(juce::MathConstants<double>::twoPi) + std::log(safe));
    }
};

// Up to `wanted` colours of the pixels a mask picks (evenly spread).
std::vector<float> samplesOf(const Picture& picture, const std::vector<juce::uint8>& pick, int wanted)
{
    size_t count = 0;
    for (const auto value : pick) count += value != 0 ? 1 : 0;
    std::vector<float> samples;
    if (count == 0) return samples;
    const size_t stride = juce::jmax<size_t>(1, count / (size_t)wanted);
    samples.reserve((count / stride + 1) * 3);
    size_t seen = 0;
    for (size_t i = 0; i < pick.size(); ++i)
        if (pick[i] != 0 && (seen++ % stride) == 0)
            for (int c = 0; c < 3; ++c) samples.push_back(picture.rgb[i * 3 + (size_t)c]);
    return samples;
}

// --- Max flow (Boykov and Kolmogorov's algorithm, as their maxflow library has it) --------------------

class Graph
{
public:
    explicit Graph(int nodeCount) : nodes((size_t)nodeCount) { arcs.reserve((size_t)nodeCount * 8); }

    // > 0: towards the source (the subject); < 0: towards the sink.
    void addTerminal(int i, int capacity) { nodes[(size_t)i].terminal += capacity; }
    void addEdge(int i, int j, int capacity, int reverse)
    {
        const int a = (int)arcs.size();
        arcs.push_back({ j, nodes[(size_t)i].first, a + 1, capacity });
        nodes[(size_t)i].first = a;
        arcs.push_back({ i, nodes[(size_t)j].first, a, reverse });
        nodes[(size_t)j].first = a + 1;
    }

    juce::int64 solve()
    {
        juce::int64 flow = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            auto& node = nodes[i];
            node.active = false;
            node.stamp = 0;
            if (node.terminal != 0)
            {
                node.sink = node.terminal < 0;
                node.parent = terminalArc;
                node.distance = 1;
                activate((int)i);
            }
            else
                node.parent = noArc;
        }
        int current = -1;
        for (;;)
        {
            int i = current;
            if (i >= 0 && nodes[(size_t)i].parent == noArc) i = -1;
            if (i < 0 && (i = nextActive()) < 0) break;
            int joining = -1;
            auto& n = nodes[(size_t)i];
            if (!n.sink)
            {
                for (int a = n.first; a >= 0; a = arcs[(size_t)a].next)
                    if (arcs[(size_t)a].capacity > 0)
                    {
                        auto& j = nodes[(size_t)arcs[(size_t)a].head];
                        if (j.parent == noArc)
                        {
                            j.sink = false;
                            j.parent = arcs[(size_t)a].sister;
                            j.stamp = n.stamp;
                            j.distance = n.distance + 1;
                            activate(arcs[(size_t)a].head);
                        }
                        else if (j.sink) { joining = a; break; }
                        else if (j.stamp <= n.stamp && j.distance > n.distance)
                        {
                            j.parent = arcs[(size_t)a].sister;
                            j.stamp = n.stamp;
                            j.distance = n.distance + 1;
                        }
                    }
            }
            else
            {
                for (int a = n.first; a >= 0; a = arcs[(size_t)a].next)
                    if (arcs[(size_t)arcs[(size_t)a].sister].capacity > 0)
                    {
                        auto& j = nodes[(size_t)arcs[(size_t)a].head];
                        if (j.parent == noArc)
                        {
                            j.sink = true;
                            j.parent = arcs[(size_t)a].sister;
                            j.stamp = n.stamp;
                            j.distance = n.distance + 1;
                            activate(arcs[(size_t)a].head);
                        }
                        else if (!j.sink) { joining = arcs[(size_t)a].sister; break; }
                        else if (j.stamp <= n.stamp && j.distance > n.distance)
                        {
                            j.parent = arcs[(size_t)a].sister;
                            j.stamp = n.stamp;
                            j.distance = n.distance + 1;
                        }
                    }
            }
            ++time;
            if (joining >= 0)
            {
                current = i;
                flow += augment(joining);
                while (!orphans.empty())
                {
                    const int orphan = orphans.front();
                    orphans.pop_front();
                    adopt(orphan, nodes[(size_t)orphan].sink);
                }
            }
            else
                current = -1;
        }
        return flow;
    }

    // In the source's tree after solve(): the subject.
    bool isSubject(int i) const { return nodes[(size_t)i].parent != noArc && !nodes[(size_t)i].sink; }

private:
    static constexpr int noArc = -1, terminalArc = -2, orphanArc = -3;
    static constexpr int infiniteDistance = std::numeric_limits<int>::max() / 2;
    struct Node
    {
        int first = -1, parent = noArc, stamp = 0, distance = 0, terminal = 0;
        bool sink = false, active = false;
    };
    struct Arc
    {
        int head, next, sister, capacity;
    };
    std::vector<Node> nodes;
    std::vector<Arc> arcs;
    std::deque<int> queue, orphans;
    int time = 0;

    void activate(int i)
    {
        if (nodes[(size_t)i].active) return;
        nodes[(size_t)i].active = true;
        queue.push_back(i);
    }
    int nextActive()
    {
        while (!queue.empty())
        {
            const int i = queue.front();
            queue.pop_front();
            nodes[(size_t)i].active = false;
            if (nodes[(size_t)i].parent != noArc) return i;
        }
        return -1;
    }
    void orphanFront(int i)
    {
        nodes[(size_t)i].parent = orphanArc;
        orphans.push_front(i);
    }
    void orphanRear(int i)
    {
        nodes[(size_t)i].parent = orphanArc;
        orphans.push_back(i);
    }

    int augment(int middle)
    {
        int bottleneck = arcs[(size_t)middle].capacity;
        int i = arcs[(size_t)arcs[(size_t)middle].sister].head;
        for (;;)
        {
            const int p = nodes[(size_t)i].parent;
            if (p == terminalArc) break;
            bottleneck = juce::jmin(bottleneck, arcs[(size_t)arcs[(size_t)p].sister].capacity);
            i = arcs[(size_t)p].head;
        }
        bottleneck = juce::jmin(bottleneck, nodes[(size_t)i].terminal);
        i = arcs[(size_t)middle].head;
        for (;;)
        {
            const int p = nodes[(size_t)i].parent;
            if (p == terminalArc) break;
            bottleneck = juce::jmin(bottleneck, arcs[(size_t)p].capacity);
            i = arcs[(size_t)p].head;
        }
        bottleneck = juce::jmin(bottleneck, -nodes[(size_t)i].terminal);

        arcs[(size_t)arcs[(size_t)middle].sister].capacity += bottleneck;
        arcs[(size_t)middle].capacity -= bottleneck;
        i = arcs[(size_t)arcs[(size_t)middle].sister].head;
        for (;;)
        {
            const int p = nodes[(size_t)i].parent;
            if (p == terminalArc) break;
            arcs[(size_t)p].capacity += bottleneck;
            arcs[(size_t)arcs[(size_t)p].sister].capacity -= bottleneck;
            if (arcs[(size_t)arcs[(size_t)p].sister].capacity == 0) orphanFront(i);
            i = arcs[(size_t)p].head;
        }
        nodes[(size_t)i].terminal -= bottleneck;
        if (nodes[(size_t)i].terminal == 0) orphanFront(i);
        i = arcs[(size_t)middle].head;
        for (;;)
        {
            const int p = nodes[(size_t)i].parent;
            if (p == terminalArc) break;
            arcs[(size_t)arcs[(size_t)p].sister].capacity += bottleneck;
            arcs[(size_t)p].capacity -= bottleneck;
            if (arcs[(size_t)p].capacity == 0) orphanFront(i);
            i = arcs[(size_t)p].head;
        }
        nodes[(size_t)i].terminal += bottleneck;
        if (nodes[(size_t)i].terminal == 0) orphanFront(i);
        return bottleneck;
    }

    // An orphan finds a new parent in its tree, or becomes free.
    void adopt(int i, bool sinkTree)
    {
        int best = noArc, bestDistance = infiniteDistance;
        for (int a = nodes[(size_t)i].first; a >= 0; a = arcs[(size_t)a].next)
        {
            const bool open = sinkTree ? arcs[(size_t)a].capacity > 0 : arcs[(size_t)arcs[(size_t)a].sister].capacity > 0;
            if (!open) continue;
            int j = arcs[(size_t)a].head;
            if (nodes[(size_t)j].sink != sinkTree || nodes[(size_t)j].parent == noArc) continue;
            // How far j is from its terminal (through no orphan).
            int d = 0;
            for (;;)
            {
                if (nodes[(size_t)j].stamp == time) { d += nodes[(size_t)j].distance; break; }
                const int p = nodes[(size_t)j].parent;
                ++d;
                if (p == terminalArc)
                {
                    nodes[(size_t)j].stamp = time;
                    nodes[(size_t)j].distance = 1;
                    break;
                }
                if (p == orphanArc) { d = infiniteDistance; break; }
                j = arcs[(size_t)p].head;
            }
            if (d >= infiniteDistance) continue;
            if (d < bestDistance) { best = a; bestDistance = d; }
            for (j = arcs[(size_t)a].head; nodes[(size_t)j].stamp != time; j = arcs[(size_t)nodes[(size_t)j].parent].head)
            {
                nodes[(size_t)j].stamp = time;
                nodes[(size_t)j].distance = d--;
            }
        }
        if (best != noArc)
        {
            nodes[(size_t)i].parent = best;
            nodes[(size_t)i].stamp = time;
            nodes[(size_t)i].distance = bestDistance + 1;
            return;
        }
        nodes[(size_t)i].parent = noArc;
        for (int a = nodes[(size_t)i].first; a >= 0; a = arcs[(size_t)a].next)
        {
            const int j = arcs[(size_t)a].head;
            auto& nj = nodes[(size_t)j];
            if (nj.sink != sinkTree || nj.parent == noArc) continue;
            const bool open = sinkTree ? arcs[(size_t)a].capacity > 0 : arcs[(size_t)arcs[(size_t)a].sister].capacity > 0;
            if (open) activate(j);
            if (nj.parent != terminalArc && nj.parent != orphanArc && arcs[(size_t)nj.parent].head == i) orphanRear(j);
        }
    }
};

// --- The cut of one frame ---------------------------------------------------------------------------------

// What a pixel costs as the subject and as not (in nats), and the pixels held either way.
struct Costs
{
    juce::Rectangle<int> area;            // The pixels cut (the rest: not the subject).
    std::vector<float> subject, other;    // Per pixel of `area`.
    std::vector<juce::uint8> hold;        // Per pixel of the whole frame: 1 the subject, 2 not.
    // Per pixel of the whole frame (or none): how much a cut beside it costs
    // (1 as the picture says; less along the edge the shape expects where the
    // colours cannot show it, so the cut can follow it there).
    std::vector<float> ease;
};

constexpr float edgeWeight = 30.0f;
constexpr float rimLean = 2.0f; // How much a stroke's rim leans its way (nats). // How much a cut costs between two like pixels (GrabCut's gamma, scaled to the grid).
constexpr int scale = 64;           // Nats to the graph's whole numbers.
constexpr int held = 1 << 24;

Matte graphCut(const Picture& picture, const Costs& costs)
{
    const int width = picture.width, height = picture.height;
    Matte matte((size_t)width * (size_t)height, 0);
    const auto area = costs.area.getIntersection({ 0, 0, width, height });
    if (area.isEmpty()) return matte;
    const int aw = area.getWidth(), ah = area.getHeight();
    const auto colour = [&](int x, int y) { return &picture.rgb[((size_t)y * (size_t)width + (size_t)x) * 3]; };
    const auto difference = [&](int x1, int y1, int x2, int y2)
    {
        const float* a = colour(x1, y1);
        const float* b = colour(x2, y2);
        return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
    };
    // beta: the inverse of twice the mean squared difference of neighbours.
    double sum = 0.0;
    juce::int64 count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            if (x + 1 < area.getRight()) { sum += difference(x, y, x + 1, y); ++count; }
            if (y + 1 < area.getBottom()) { sum += difference(x, y, x, y + 1); ++count; }
        }
    // (At least about 9 levels a channel: on flat colours, drawn animation,
    // the mean is near nothing, and every speck of encoding noise would be an
    // edge the cut could run along.)
    const double meanSquared = count > 0 ? juce::jmax(250.0, sum / (double)count) : 250.0;
    const float beta = (float)(1.0 / (2.0 * meanSquared));

    Graph graph(aw * ah);
    const auto node = [&](int x, int y) { return (y - area.getY()) * aw + (x - area.getX()); };
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const size_t full = (size_t)y * (size_t)width + (size_t)x;
            const size_t local = (size_t)node(x, y);
            int terminal = 0;
            if (costs.hold[full] == 1) terminal = held;
            else if (costs.hold[full] == 2) terminal = -held;
            else
                terminal = juce::roundToInt(juce::jlimit(-2.0e5f, 2.0e5f, (costs.other[local] - costs.subject[local]) * (float)scale));
            graph.addTerminal(node(x, y), terminal);
            const auto link = [&](int x2, int y2, float distanceFactor)
            {
                float w = edgeWeight * distanceFactor * std::exp(-beta * difference(x, y, x2, y2));
                if (!costs.ease.empty())
                    w *= juce::jmin(costs.ease[full], costs.ease[(size_t)y2 * (size_t)width + (size_t)x2]);
                const int capacity = juce::roundToInt(w * (float)scale);
                if (capacity > 0) graph.addEdge(node(x, y), node(x2, y2), capacity, capacity);
            };
            if (x + 1 < area.getRight()) link(x + 1, y, 1.0f);
            if (y + 1 < area.getBottom())
            {
                link(x, y + 1, 1.0f);
                if (x + 1 < area.getRight()) link(x + 1, y + 1, 0.7071f);
                if (x > area.getX()) link(x - 1, y + 1, 0.7071f);
            }
        }
    graph.solve();
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (graph.isSubject(node(x, y))) matte[(size_t)y * (size_t)width + (size_t)x] = 255;
    return matte;
}

// Pieces of the subject touching none of `anchor` go (stray specks), as do
// tiny ones, unless they touch `held` (what was painted, or what the model is
// sure of: a small thing apart from the subject, painted on, is the subject
// however small); small holes in it fill (unless `keepOpen` marks them).
void tidy(Matte& matte, int width, int height, const std::vector<juce::uint8>& anchor, const std::vector<juce::uint8>* keepOpen,
          const std::vector<juce::uint8>* held = nullptr)
{
    const size_t n = matte.size();
    std::vector<int> label(n, -1);
    std::vector<int> stack;
    size_t subjectArea = 0;
    for (const auto value : matte) subjectArea += value > 127 ? 1 : 0;
    if (subjectArea == 0) return;
    const size_t tinyPiece = juce::jmax<size_t>(6, subjectArea / 400);
    const size_t smallHole = juce::jmax<size_t>(10, subjectArea / 300);
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool pieces = pass == 0;
        std::fill(label.begin(), label.end(), -1);
        for (size_t seed = 0; seed < n; ++seed)
        {
            if (label[seed] >= 0 || (matte[seed] > 127) != pieces) continue;
            std::vector<size_t> members;
            bool anchored = false, border = false, open = false, kept = false;
            stack.assign(1, (int)seed);
            label[seed] = 1;
            while (!stack.empty())
            {
                const auto i = (size_t)stack.back();
                stack.pop_back();
                members.push_back(i);
                anchored = anchored || anchor[i] != 0;
                open = open || (keepOpen != nullptr && (*keepOpen)[i] != 0);
                kept = kept || (held != nullptr && (*held)[i] != 0);
                const int x = (int)(i % (size_t)width), y = (int)(i / (size_t)width);
                if (x == 0 || y == 0 || x == width - 1 || y == height - 1) border = true;
                const int nx[4] { x - 1, x + 1, x, x };
                const int ny[4] { y, y, y - 1, y + 1 };
                for (int k = 0; k < 4; ++k)
                {
                    if (nx[k] < 0 || ny[k] < 0 || nx[k] >= width || ny[k] >= height) continue;
                    const size_t j = (size_t)ny[k] * (size_t)width + (size_t)nx[k];
                    if (label[j] >= 0 || (matte[j] > 127) != pieces) continue;
                    label[j] = 1;
                    stack.push_back((int)j);
                }
            }
            if (pieces && (!anchored || (members.size() < tinyPiece && !kept)))
                for (const auto i : members) matte[i] = 0;
            if (!pieces && !border && !open && members.size() < smallHole)
                for (const auto i : members) matte[i] = 255;
        }
    }
}

// --- Motion (pyramidal Lucas-Kanade, on a grid of points around the subject) ----------------------------

struct Pyramid
{
    std::vector<std::vector<float>> levels;
    std::vector<int> widths, heights;
    explicit Pyramid(const Picture& picture, int count)
    {
        levels.push_back(picture.grey);
        widths.push_back(picture.width);
        heights.push_back(picture.height);
        for (int level = 1; level < count; ++level)
        {
            const int w = juce::jmax(1, widths.back() / 2), h = juce::jmax(1, heights.back() / 2);
            const auto& from = levels.back();
            const int fw = widths.back(), fh = heights.back();
            std::vector<float> next((size_t)w * (size_t)h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const int x0 = juce::jmin(fw - 1, x * 2), x1 = juce::jmin(fw - 1, x * 2 + 1);
                    const int y0 = juce::jmin(fh - 1, y * 2), y1 = juce::jmin(fh - 1, y * 2 + 1);
                    next[(size_t)y * (size_t)w + (size_t)x] = 0.25f * (from[(size_t)y0 * (size_t)fw + (size_t)x0] + from[(size_t)y0 * (size_t)fw + (size_t)x1]
                                                                     + from[(size_t)y1 * (size_t)fw + (size_t)x0] + from[(size_t)y1 * (size_t)fw + (size_t)x1]);
                }
            levels.push_back(std::move(next));
            widths.push_back(w);
            heights.push_back(h);
        }
    }
    float at(int level, float x, float y) const
    {
        const int w = widths[(size_t)level], h = heights[(size_t)level];
        x = juce::jlimit(0.0f, (float)(w - 1), x);
        y = juce::jlimit(0.0f, (float)(h - 1), y);
        const int x0 = (int)x, y0 = (int)y;
        const int x1 = juce::jmin(w - 1, x0 + 1), y1 = juce::jmin(h - 1, y0 + 1);
        const float fx = x - (float)x0, fy = y - (float)y0;
        const auto& p = levels[(size_t)level];
        const float a = p[(size_t)y0 * (size_t)w + (size_t)x0], b = p[(size_t)y0 * (size_t)w + (size_t)x1];
        const float c = p[(size_t)y1 * (size_t)w + (size_t)x0], d = p[(size_t)y1 * (size_t)w + (size_t)x1];
        return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
    }
};

// For each pixel of `area` (in `next`), where it was in `previous`: the
// offset (dx, dy) so that next(x, y) ~ previous(x + dx, y + dy).
struct Motion
{
    juce::Rectangle<int> area;
    int step = 4, columns = 0, rows = 0;
    std::vector<float> dx, dy; // On the grid of points.
    juce::Point<float> at(float x, float y) const
    {
        if (columns == 0 || rows == 0) return {};
        const float gx = juce::jlimit(0.0f, (float)(columns - 1), (x - (float)area.getX()) / (float)step);
        const float gy = juce::jlimit(0.0f, (float)(rows - 1), (y - (float)area.getY()) / (float)step);
        const int x0 = (int)gx, y0 = (int)gy;
        const int x1 = juce::jmin(columns - 1, x0 + 1), y1 = juce::jmin(rows - 1, y0 + 1);
        const float fx = gx - (float)x0, fy = gy - (float)y0;
        const auto blend = [&](const std::vector<float>& v)
        {
            const float a = v[(size_t)(y0 * columns + x0)], b = v[(size_t)(y0 * columns + x1)];
            const float c = v[(size_t)(y1 * columns + x0)], d = v[(size_t)(y1 * columns + x1)];
            return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
        };
        return { blend(dx), blend(dy) };
    }
};

Motion motionBetween(const Picture& previous, const Picture& next, juce::Rectangle<int> area, const Matte& previousMatte)
{
    Motion motion;
    motion.area = area;
    motion.columns = juce::jmax(1, area.getWidth() / motion.step + 1);
    motion.rows = juce::jmax(1, area.getHeight() / motion.step + 1);
    const size_t points = (size_t)motion.columns * (size_t)motion.rows;
    motion.dx.assign(points, 0.0f);
    motion.dy.assign(points, 0.0f);
    std::vector<float> confidence(points, 0.0f);
    const int levels = juce::jmin(next.width, next.height) >= 200 ? 4 : 3;
    const Pyramid from(next, levels), to(previous, levels);
    constexpr int radius = 4;
    for (int row = 0; row < motion.rows; ++row)
        for (int column = 0; column < motion.columns; ++column)
        {
            const float px = (float)(area.getX() + column * motion.step), py = (float)(area.getY() + row * motion.step);
            float ux = 0.0f, uy = 0.0f, eigen = 0.0f;
            for (int level = levels - 1; level >= 0; --level)
            {
                const float s = 1.0f / (float)(1 << level);
                const float cx = px * s, cy = py * s;
                ux *= level == levels - 1 ? 1.0f : 2.0f;
                uy *= level == levels - 1 ? 1.0f : 2.0f;
                float ixx = 0, ixy = 0, iyy = 0;
                float values[(2 * radius + 1) * (2 * radius + 1)], gx[(2 * radius + 1) * (2 * radius + 1)], gy[(2 * radius + 1) * (2 * radius + 1)];
                int k = 0;
                for (int v = -radius; v <= radius; ++v)
                    for (int u = -radius; u <= radius; ++u, ++k)
                    {
                        const float x = cx + (float)u, y = cy + (float)v;
                        values[k] = from.at(level, x, y);
                        gx[k] = 0.5f * (from.at(level, x + 1.0f, y) - from.at(level, x - 1.0f, y));
                        gy[k] = 0.5f * (from.at(level, x, y + 1.0f) - from.at(level, x, y - 1.0f));
                        ixx += gx[k] * gx[k];
                        ixy += gx[k] * gy[k];
                        iyy += gy[k] * gy[k];
                    }
                const float det = ixx * iyy - ixy * ixy;
                const float trace = ixx + iyy;
                eigen = 0.5f * (trace - std::sqrt(juce::jmax(0.0f, trace * trace - 4.0f * det))) / (float)k;
                if (det < 1.0e-3f) continue;
                for (int iteration = 0; iteration < 8; ++iteration)
                {
                    float bx = 0, by = 0;
                    k = 0;
                    for (int v = -radius; v <= radius; ++v)
                        for (int u = -radius; u <= radius; ++u, ++k)
                        {
                            const float e = values[k] - to.at(level, cx + (float)u + ux, cy + (float)v + uy);
                            bx += gx[k] * e;
                            by += gy[k] * e;
                        }
                    const float stepX = (iyy * bx - ixy * by) / det, stepY = (ixx * by - ixy * bx) / det;
                    ux += stepX;
                    uy += stepY;
                    if (std::abs(stepX) + std::abs(stepY) < 0.02f) break;
                }
            }
            const size_t index = (size_t)(row * motion.columns + column);
            motion.dx[index] = juce::jlimit(-80.0f, 80.0f, ux);
            motion.dy[index] = juce::jlimit(-80.0f, 80.0f, uy);
            confidence[index] = eigen;
        }
    // Which side of the subject's edge each point came from: the subject
    // moves apart from what is behind it (a leg walking past the scenery), so
    // points take their motion only from their own side's.
    std::vector<juce::uint8> side(points, 0);
    for (int row = 0; row < motion.rows; ++row)
        for (int column = 0; column < motion.columns; ++column)
        {
            const size_t index = (size_t)(row * motion.columns + column);
            const int sx = juce::jlimit(0, next.width - 1, juce::roundToInt((float)(area.getX() + column * motion.step) + motion.dx[index]));
            const int sy = juce::jlimit(0, next.height - 1, juce::roundToInt((float)(area.getY() + row * motion.step) + motion.dy[index]));
            side[index] = previousMatte[(size_t)sy * (size_t)next.width + (size_t)sx] > 127 ? 1 : 0;
        }
    // Smoothed: a median of each 3 x 3 (outliers go), then each point an
    // average of its neighbours weighted by how sure they are (flat parts of
    // the picture, where the motion cannot be seen, take their neighbours').
    const auto median = [&](std::vector<float>& field)
    {
        auto copy = field;
        for (int row = 0; row < motion.rows; ++row)
            for (int column = 0; column < motion.columns; ++column)
            {
                float window[9];
                int n = 0;
                const auto own = side[(size_t)(row * motion.columns + column)];
                for (int v = -1; v <= 1; ++v)
                    for (int u = -1; u <= 1; ++u)
                    {
                        const int r = juce::jlimit(0, motion.rows - 1, row + v), c = juce::jlimit(0, motion.columns - 1, column + u);
                        if (side[(size_t)(r * motion.columns + c)] == own) window[n++] = copy[(size_t)(r * motion.columns + c)];
                    }
                std::nth_element(window, window + n / 2, window + n);
                field[(size_t)(row * motion.columns + column)] = window[n / 2];
            }
    };
    median(motion.dx);
    median(motion.dy);
    std::vector<float> weights(points);
    for (size_t i = 0; i < points; ++i) weights[i] = confidence[i] / (confidence[i] + 4.0f) + 1.0e-4f;
    auto sx = motion.dx, sy = motion.dy;
    for (int row = 0; row < motion.rows; ++row)
        for (int column = 0; column < motion.columns; ++column)
        {
            float total = 0.0f, ax = 0.0f, ay = 0.0f;
            for (int v = -2; v <= 2; ++v)
                for (int u = -2; u <= 2; ++u)
                {
                    const int r = row + v, c = column + u;
                    if (r < 0 || c < 0 || r >= motion.rows || c >= motion.columns) continue;
                    const size_t j = (size_t)(r * motion.columns + c);
                    const float w = weights[j] * std::exp(-(float)(u * u + v * v) / 4.0f)
                                  * (side[j] == side[(size_t)(row * motion.columns + column)] ? 1.0f : 0.02f);
                    total += w;
                    ax += w * motion.dx[j];
                    ay += w * motion.dy[j];
                }
            const size_t index = (size_t)(row * motion.columns + column);
            sx[index] = ax / total;
            sy[index] = ay / total;
        }
    motion.dx = std::move(sx);
    motion.dy = std::move(sy);

    // The subject's motion as a whole (an affine fit to its own points'
    // motion, the outliers dropped): where a point's own motion disagrees with
    // it, whichever explains the picture better there is kept. Flow alone
    // sides with what is behind the subject wherever the two look alike (a
    // green sleeve over a green hedge), and the edge is left behind there.
    {
        std::vector<size_t> members;
        for (size_t i = 0; i < points; ++i)
            if (side[i] != 0 && weights[i] > 0.3f) members.push_back(i);
        double a[6] {};
        bool fitted = false;
        for (int round = 0; round < 3 && members.size() >= 12; ++round)
        {
            // Least squares: d = (a0 x + a1 y + a2, a3 x + a4 y + a5), x and y about the area's centre.
            double m[3][3] {}, bx[3] {}, by[3] {};
            for (const auto i : members)
            {
                const double x = (double)(i % (size_t)motion.columns) * motion.step, y = (double)(i / (size_t)motion.columns) * motion.step;
                const double v[3] { x, y, 1.0 };
                for (int r = 0; r < 3; ++r)
                {
                    for (int c = 0; c < 3; ++c) m[r][c] += v[r] * v[c];
                    bx[r] += v[r] * motion.dx[i];
                    by[r] += v[r] * motion.dy[i];
                }
            }
            const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                             + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
            if (std::abs(det) < 1.0e-6) break;
            const auto solve = [&](const double* b, double* out)
            {
                for (int k = 0; k < 3; ++k)
                {
                    double n[3][3];
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c) n[r][c] = c == k ? b[r] : m[r][c];
                    out[k] = (n[0][0] * (n[1][1] * n[2][2] - n[1][2] * n[2][1]) - n[0][1] * (n[1][0] * n[2][2] - n[1][2] * n[2][0])
                              + n[0][2] * (n[1][0] * n[2][1] - n[1][1] * n[2][0])) / det;
                }
            };
            solve(bx, a);
            solve(by, a + 3);
            fitted = true;
            std::vector<size_t> kept;
            for (const auto i : members)
            {
                const double x = (double)(i % (size_t)motion.columns) * motion.step, y = (double)(i / (size_t)motion.columns) * motion.step;
                const double ex = a[0] * x + a[1] * y + a[2] - motion.dx[i], ey = a[3] * x + a[4] * y + a[5] - motion.dy[i];
                if (ex * ex + ey * ey < 2.5 * 2.5) kept.push_back(i);
            }
            if (kept.size() == members.size()) break;
            members = std::move(kept);
        }
        if (fitted)
        {
            const Pyramid nextLevels(next, 1), previousLevels(previous, 1);
            constexpr int patch = 3;
            const auto mismatch = [&](float px, float py, float ux, float uy)
            {
                float sum = 0.0f;
                for (int v = -patch; v <= patch; ++v)
                    for (int u = -patch; u <= patch; ++u)
                    {
                        const float e = nextLevels.at(0, px + (float)u, py + (float)v) - previousLevels.at(0, px + (float)u + ux, py + (float)v + uy);
                        sum += e * e;
                    }
                return sum;
            };
            for (size_t i = 0; i < points; ++i)
            {
                const float gx = (float)(i % (size_t)motion.columns) * (float)motion.step, gy = (float)(i / (size_t)motion.columns) * (float)motion.step;
                const float ax = (float)(a[0] * gx + a[1] * gy + a[2]), ay = (float)(a[3] * gx + a[4] * gy + a[5]);
                const float ox = motion.dx[i], oy = motion.dy[i];
                if ((ax - ox) * (ax - ox) + (ay - oy) * (ay - oy) < 1.0f) continue;
                const float px = (float)area.getX() + gx, py = (float)area.getY() + gy;
                // Only where the subject would be by its own motion.
                const int sx = juce::jlimit(0, next.width - 1, juce::roundToInt(px + ax)), sy = juce::jlimit(0, next.height - 1, juce::roundToInt(py + ay));
                if (previousMatte[(size_t)sy * (size_t)next.width + (size_t)sx] <= 127) continue;
                if (mismatch(px, py, ax, ay) < 0.9f * mismatch(px, py, ox, oy))
                {
                    motion.dx[i] = ax;
                    motion.dy[i] = ay;
                }
            }
        }
    }
    return motion;
}

juce::Rectangle<int> boundsOf(const std::vector<juce::uint8>& mask, int width, int height)
{
    int x1 = width, y1 = height, x2 = -1, y2 = -1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (mask[(size_t)y * (size_t)width + (size_t)x] != 0)
            {
                x1 = juce::jmin(x1, x);
                x2 = juce::jmax(x2, x);
                y1 = juce::jmin(y1, y);
                y2 = juce::jmax(y2, y);
            }
    return x2 < 0 ? juce::Rectangle<int>() : juce::Rectangle<int>(x1, y1, x2 - x1 + 1, y2 - y1 + 1);
}

float meanRadius(const std::vector<Stroke>& strokes, int height)
{
    float sum = 0.0f;
    int count = 0;
    for (const auto& stroke : strokes)
        if (stroke.keep) { sum += stroke.radius * (float)height; ++count; }
    return count > 0 ? juce::jmax(1.0f, sum / (float)count) : 4.0f;
}

// --- Local colours along the edge (Video SnapCut's local classifiers) -------------------------------------

// A colour no model of the subject has seen, just outside its edge (an ink
// outline, a dark rim): how likely (log) it is as the subject anyway. Unlike
// the background beside it, it goes with the subject.
constexpr float rimNovelty = -22.0f;

// Overlapping windows along the subject's edge, each with colour models of
// its own (the subject's and the background's just there, from a frame
// already cut), so colours that are both somewhere in the frame are still
// told apart where they meet. Each pixel near the edge: the subject's share
// by them (`probability`), how well they told the two apart on the frame
// they came from (`confidence`), and how much window covers it (`weight`).
struct LocalColours
{
    std::vector<float> probability, confidence, weight;
};

// `from` and `fromMatte`: a frame cut already; `to`: the frame to cut, and
// `shape` the subject's shape there as it is so far (the previous cut moved
// along the motion, or the cut being refined); `motion` (or null: the same
// frame) takes a window's centre back to where it was. `rim`: how far outside
// the shape a colour unlike the background is taken in.
LocalColours localColours(const Picture& from, const Matte& fromMatte, const Picture& to, const std::vector<juce::uint8>& shape,
                          const Motion* motion, int window, float rim)
{
    const int width = to.width, height = to.height;
    const size_t n = (size_t)width * (size_t)height;
    LocalColours out;
    out.probability.assign(n, 0.0f);
    out.confidence.assign(n, 0.0f);
    out.weight.assign(n, 0.0f);
    std::vector<juce::uint8> fromInside(n), fromOutside(n), shapeOutside(n);
    for (size_t i = 0; i < n; ++i)
    {
        fromInside[i] = fromMatte[i] > 127 ? 1 : 0;
        fromOutside[i] = fromInside[i] != 0 ? 0 : 1;
        shapeOutside[i] = shape[i] != 0 ? 0 : 1;
    }
    const auto depth = distanceTo(fromOutside, width, height);   // Inside the cut: how far from its edge.
    const auto beyond = distanceTo(fromInside, width, height);   // Outside it: how far.
    const auto outsideShape = distanceTo(shape, width, height);  // Outside the shape: how far from it.
    const auto insideShape = distanceTo(shapeOutside, width, height);
    const int half = juce::jmax(4, window / 2);
    const int spacing = juce::jmax(3, window / 3);
    // The windows' centres: along the shape's edge, about a third of a window apart.
    std::vector<juce::Point<int>> centres;
    {
        const int cellsX = width / spacing + 1, cellsY = height / spacing + 1;
        std::vector<juce::uint8> taken((size_t)cellsX * (size_t)cellsY, 0);
        for (int y = 1; y < height - 1; ++y)
            for (int x = 1; x < width - 1; ++x)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                if (shape[i] == 0) continue;
                if (shape[i - 1] != 0 && shape[i + 1] != 0 && shape[i - (size_t)width] != 0 && shape[i + (size_t)width] != 0) continue;
                auto& cell = taken[(size_t)(y / spacing) * (size_t)cellsX + (size_t)(x / spacing)];
                if (cell != 0) continue;
                cell = 1;
                centres.push_back({ x, y });
            }
    }
    const float sigmaWindow = (float)half * 0.6f, sigmaConfidence = (float)half * 0.5f;
    std::vector<float> fgSamples, bgSamples;
    for (const auto& centre : centres)
    {
        juce::Point<float> was = centre.toFloat();
        if (motion != nullptr) was += motion->at((float)centre.x, (float)centre.y);
        const int fx = juce::roundToInt(was.x), fy = juce::roundToInt(was.y);
        const juce::Rectangle<int> fromArea = juce::Rectangle<int>(fx - half, fy - half, half * 2 + 1, half * 2 + 1).getIntersection({ 0, 0, width, height });
        if (fromArea.isEmpty()) continue;
        // The subject's colours here (not its very edge, which is half the
        // background), and the background's beyond the rim (so a rim the cut
        // left out is not learnt as background).
        fgSamples.clear();
        bgSamples.clear();
        int fgCount = 0, bgCount = 0;
        for (int y = fromArea.getY(); y < fromArea.getBottom(); ++y)
            for (int x = fromArea.getX(); x < fromArea.getRight(); ++x)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                if (fromInside[i] != 0 ? depth[i] >= 1.5f : beyond[i] >= rim + 1.0f) (fromInside[i] != 0 ? fgCount : bgCount)++;
            }
        if (fgCount < 12 || bgCount < 12) continue;
        const int fgStride = juce::jmax(1, fgCount / 300), bgStride = juce::jmax(1, bgCount / 300);
        int fgSeen = 0, bgSeen = 0;
        for (int y = fromArea.getY(); y < fromArea.getBottom(); ++y)
            for (int x = fromArea.getX(); x < fromArea.getRight(); ++x)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                const float* c = &from.rgb[i * 3];
                if (fromInside[i] != 0 && depth[i] >= 1.5f)
                {
                    if ((fgSeen++ % fgStride) == 0) fgSamples.insert(fgSamples.end(), c, c + 3);
                }
                else if (fromInside[i] == 0 && beyond[i] >= rim + 1.0f && (bgSeen++ % bgStride) == 0)
                    bgSamples.insert(bgSamples.end(), c, c + 3);
            }
        Mixture fg, bg;
        fg.fit(fgSamples, 3, 71u);
        bg.fit(bgSamples, 3, 73u);
        // How well they tell the two apart where they were learnt, most of all near the edge.
        float wrong = 0.0f, total = 0.0f;
        for (int y = fromArea.getY(); y < fromArea.getBottom(); ++y)
            for (int x = fromArea.getX(); x < fromArea.getRight(); ++x)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                const bool inside = fromInside[i] != 0;
                const float d = inside ? depth[i] : beyond[i];
                const float w = std::exp(-d * d / (sigmaConfidence * sigmaConfidence));
                const float* c = &from.rgb[i * 3];
                const float p = 1.0f / (1.0f + std::exp(juce::jlimit(-60.0f, 60.0f, bg.logLikelihood(c) - fg.logLikelihood(c))));
                wrong += w * (inside ? 1.0f - p : p);
                total += w;
            }
        const float confidence = total > 0.0f ? 1.0f - wrong / total : 0.0f;
        // On the frame being cut.
        const juce::Rectangle<int> toArea = juce::Rectangle<int>(centre.x - half, centre.y - half, half * 2 + 1, half * 2 + 1).getIntersection({ 0, 0, width, height });
        for (int y = toArea.getY(); y < toArea.getBottom(); ++y)
            for (int x = toArea.getX(); x < toArea.getRight(); ++x)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                const float* c = &to.rgb[i * 3];
                float subjectLog = fg.logLikelihood(c);
                const float backgroundLog = bg.logLikelihood(c);
                // Near the edge, on either side: a colour unlike the background is the subject's.
                if ((shape[i] == 0 ? outsideShape[i] : insideShape[i]) <= rim)
                    subjectLog = juce::jmax(subjectLog, rimNovelty) + std::log1p(std::exp(-std::abs(subjectLog - rimNovelty)));
                const float p = 1.0f / (1.0f + std::exp(juce::jlimit(-60.0f, 60.0f, backgroundLog - subjectLog)));
                const float dx = (float)(x - centre.x), dy = (float)(y - centre.y);
                const float w = std::exp(-(dx * dx + dy * dy) / (2.0f * sigmaWindow * sigmaWindow));
                out.probability[i] += w * p;
                out.confidence[i] += w * confidence;
                out.weight[i] += w;
            }
    }
    for (size_t i = 0; i < n; ++i)
        if (out.weight[i] > 0.0f)
        {
            out.probability[i] /= out.weight[i];
            out.confidence[i] /= out.weight[i];
        }
    return out;
}

// The local colours and the shape together (Video SnapCut's integration):
// where the local colours told the subject from the background well, they
// decide the edge (and as far as the window reaches); where they did not,
// the shape does, but for the pixels right at its edge. Over the costs
// already there (`global`), as far as windows cover.
void addLocalCosts(Costs& costs, int width, const LocalColours& local, const std::vector<juce::uint8>& shape,
                   const std::vector<float>& toOutside, const std::vector<float>& toInside, int window)
{
    constexpr float strength = 2.5f, cutoff = 0.75f, sigmaLeast = 1.5f;
    const float sigmaMost = juce::jmax(sigmaLeast + 1.0f, (float)window * 1.0f);
    size_t k = 0;
    for (int y = costs.area.getY(); y < costs.area.getBottom(); ++y)
        for (int x = costs.area.getX(); x < costs.area.getRight(); ++x, ++k)
        {
            const size_t i = (size_t)y * (size_t)width + (size_t)x;
            const float cover = juce::jmin(1.0f, local.weight[i] / 0.6f);
            if (cover <= 0.02f) continue;
            const float fc = local.confidence[i];
            const float sure = fc > cutoff ? (fc - cutoff) / (1.0f - cutoff) : 0.0f;
            const float sigma = sigmaLeast + (sigmaMost - sigmaLeast) * sure * sure;
            const bool inside = shape[i] != 0;
            const float d = inside ? toOutside[i] : toInside[i];
            const float shapeShare = 1.0f - std::exp(-d * d / (sigma * sigma));
            // The shape, soft at its edge (so the edge can settle on the picture's within a pixel).
            const float shapeP = 1.0f / (1.0f + std::exp(-(inside ? d : -d) / 0.75f));
            // Colours that could not tell the two apart are not trusted even
            // at the edge (else it wanders a pixel a frame, and drifts away).
            const float trust = juce::jlimit(0.0f, 1.0f, (fc - 0.5f) / 0.3f);
            const float colourP = trust * local.probability[i] + (1.0f - trust) * shapeP;
            const float p = juce::jlimit(0.005f, 0.995f, shapeShare * shapeP + (1.0f - shapeShare) * colourP);
            costs.subject[k] = cover * (-std::log(p) * strength) + (1.0f - cover) * costs.subject[k];
            costs.other[k] = cover * (-std::log(1.0f - p) * strength) + (1.0f - cover) * costs.other[k];
        }
}

int windowFor(int width, int height) { return juce::jlimit(12, 64, juce::roundToInt(0.05f * (float)juce::jmax(width, height))); }
float rimFor(int width, int height) { return juce::jmax(1.5f, 0.004f * (float)juce::jmax(width, height)); }

// --- The model's cut (SAM 2) ------------------------------------------------------------------------------

// The model's logits (over the whole frame, squeezed square) at the grid's pixels.
std::vector<float> logitsOnGrid(const Model::Logits& logits, int width, int height)
{
    const int s = Model::maskSide;
    std::vector<float> out((size_t)width * (size_t)height, -32.0f);
    if (logits.size() != (size_t)s * (size_t)s) return out;
    const auto axis = [s](int count, std::vector<int>& lo, std::vector<int>& hi, std::vector<float>& t)
    {
        lo.resize((size_t)count);
        hi.resize((size_t)count);
        t.resize((size_t)count);
        for (int i = 0; i < count; ++i)
        {
            const float at = juce::jlimit(0.0f, (float)(s - 1), ((float)i + 0.5f) * (float)s / (float)count - 0.5f);
            lo[(size_t)i] = (int)at;
            hi[(size_t)i] = juce::jmin(s - 1, lo[(size_t)i] + 1);
            t[(size_t)i] = at - (float)lo[(size_t)i];
        }
    };
    std::vector<int> x0, x1, y0, y1;
    std::vector<float> fx, fy;
    axis(width, x0, x1, fx);
    axis(height, y0, y1, fy);
    for (int y = 0; y < height; ++y)
    {
        const float* a = &logits[(size_t)y0[(size_t)y] * (size_t)s];
        const float* b = &logits[(size_t)y1[(size_t)y] * (size_t)s];
        const float v = fy[(size_t)y];
        for (int x = 0; x < width; ++x)
        {
            const float u = fx[(size_t)x];
            const float top = a[x0[(size_t)x]] + (a[x1[(size_t)x]] - a[x0[(size_t)x]]) * u;
            const float bottom = b[x0[(size_t)x]] + (b[x1[(size_t)x]] - b[x0[(size_t)x]]) * u;
            out[(size_t)y * (size_t)width + (size_t)x] = top + (bottom - top) * v;
        }
    }
    return out;
}

// A cut as the model's logits (each cell the share of it cut, sure either way
// away from the edge): a mask for the model to refine, or to remember.
Model::Logits logitsFromMatte(const Matte& matte, int width, int height)
{
    const int s = Model::maskSide;
    Model::Logits out((size_t)s * (size_t)s, -8.0f);
    if (matte.size() != (size_t)width * (size_t)height) return out;
    for (int v = 0; v < s; ++v)
    {
        const int ya = v * height / s, yb = juce::jmax(ya + 1, (v + 1) * height / s);
        for (int u = 0; u < s; ++u)
        {
            const int xa = u * width / s, xb = juce::jmax(xa + 1, (u + 1) * width / s);
            float sum = 0.0f;
            int count = 0;
            for (int y = ya; y < juce::jmin(height, yb); ++y)
                for (int x = xa; x < juce::jmin(width, xb); ++x, ++count)
                    sum += (float)matte[(size_t)y * (size_t)width + (size_t)x];
            const float share = count > 0 ? sum / (255.0f * (float)count) : 0.0f;
            out[(size_t)v * (size_t)s + (size_t)u] = (share - 0.5f) * 16.0f;
        }
    }
    return out;
}

// Where the model's logits are cut (0 as it says): the spread moves it a
// little (lower: in, higher: out).
float thresholdFor(float spread) { return (0.5f - juce::jlimit(0.0f, 1.0f, spread)) * 4.0f; }

// Points along strokes (in shares of the frame), as clicks for the model:
// each stroke's ends and every few brush widths along it; at most a handful
// of each kind, spread out (each the farthest from those chosen).
void promptOf(const std::vector<Stroke>& strokes, int width, int height, std::vector<juce::Point<float>>& points,
              std::vector<float>& labels)
{
    std::vector<juce::Point<float>> keeps, removes; // In grid pixels.
    for (const auto& stroke : strokes)
    {
        if (stroke.points.empty()) continue;
        auto& into = stroke.keep ? keeps : removes;
        const auto at = [&](juce::Point<float> p) { return juce::Point<float>(p.x * (float)width, p.y * (float)height); };
        const float radius = juce::jmax(1.0f, stroke.radius * (float)height);
        const float step = juce::jmax(3.0f * radius, 0.05f * (float)juce::jmax(width, height));
        auto last = at(stroke.points[0]);
        into.push_back(last);
        float since = 0.0f;
        for (size_t i = 1; i < stroke.points.size(); ++i)
        {
            const auto next = at(stroke.points[i]);
            const float length = last.getDistanceFrom(next);
            float along = step - since;
            while (along <= length)
            {
                into.push_back(last + (next - last) * (along / juce::jmax(1.0e-6f, length)));
                along += step;
            }
            since = length - (along - step);
            last = next;
        }
        if (stroke.points.size() > 1 && into.back().getDistanceFrom(last) > step * 0.4f) into.push_back(last);
    }
    const auto spreadOut = [](std::vector<juce::Point<float>>& set, size_t most)
    {
        if (set.size() <= most) return;
        std::vector<juce::Point<float>> chosen { set.front() };
        std::vector<float> nearest(set.size(), std::numeric_limits<float>::max());
        while (chosen.size() < most)
        {
            size_t far = 0;
            for (size_t i = 0; i < set.size(); ++i)
            {
                nearest[i] = juce::jmin(nearest[i], set[i].getDistanceFrom(chosen.back()));
                if (nearest[i] > nearest[far]) far = i;
            }
            chosen.push_back(set[far]);
        }
        set = std::move(chosen);
    };
    spreadOut(keeps, 8);
    spreadOut(removes, 6);
    for (const auto& p : keeps)
    {
        points.push_back({ juce::jlimit(0.0f, 1.0f, p.x / (float)width), juce::jlimit(0.0f, 1.0f, p.y / (float)height) });
        labels.push_back(1.0f);
    }
    for (const auto& p : removes)
    {
        points.push_back({ juce::jlimit(0.0f, 1.0f, p.x / (float)width), juce::jlimit(0.0f, 1.0f, p.y / (float)height) });
        labels.push_back(0.0f);
    }
}

// How well a mask keeps to the strokes: the share of their middles (what
// was surely painted) it takes in, and of the Option strokes' it takes in too.
struct Fit
{
    float covered = 1.0f, leaked = 0.0f;
    size_t area = 0;
    float score() const { return covered - leaked; }
};

Fit fitOf(const std::vector<float>& logits, float threshold, const std::vector<juce::uint8>& keep, const std::vector<juce::uint8>& remove)
{
    size_t keepAll = 0, keepIn = 0, removeAll = 0, removeIn = 0;
    Fit fit;
    for (size_t i = 0; i < logits.size(); ++i)
    {
        const bool in = logits[i] > threshold;
        fit.area += in ? 1 : 0;
        if (keep[i] == 2) { ++keepAll; keepIn += in ? 1 : 0; }
        if (remove[i] == 2) { ++removeAll; removeIn += in ? 1 : 0; }
    }
    fit.covered = keepAll > 0 ? (float)keepIn / (float)keepAll : 1.0f;
    fit.leaked = removeAll > 0 ? (float)removeIn / (float)removeAll : 0.0f;
    return fit;
}

// The middle of the largest piece of a set (its pixel furthest inside), as a
// share of the frame; false: the set is empty.
bool middleOfLargest(const std::vector<juce::uint8>& set, int width, int height, juce::Point<float>& out)
{
    const size_t n = set.size();
    std::vector<int> label(n, -1);
    std::vector<size_t> stack, members, largest;
    for (size_t seed = 0; seed < n; ++seed)
    {
        if (set[seed] == 0 || label[seed] >= 0) continue;
        members.clear();
        stack.assign(1, seed);
        label[seed] = 1;
        while (!stack.empty())
        {
            const auto i = stack.back();
            stack.pop_back();
            members.push_back(i);
            const int x = (int)(i % (size_t)width), y = (int)(i / (size_t)width);
            const int nx[4] { x - 1, x + 1, x, x }, ny[4] { y, y, y - 1, y + 1 };
            for (int k = 0; k < 4; ++k)
            {
                if (nx[k] < 0 || ny[k] < 0 || nx[k] >= width || ny[k] >= height) continue;
                const size_t j = (size_t)ny[k] * (size_t)width + (size_t)nx[k];
                if (set[j] == 0 || label[j] >= 0) continue;
                label[j] = 1;
                stack.push_back(j);
            }
        }
        if (members.size() > largest.size()) largest = members;
    }
    if (largest.empty()) return false;
    std::vector<juce::uint8> outside(n, 1);
    for (const auto i : largest) outside[i] = 0;
    const auto depth = distanceTo(outside, width, height);
    size_t best = largest.front();
    for (const auto i : largest)
        if (depth[i] > depth[best]) best = i;
    out = { ((float)(best % (size_t)width) + 0.5f) / (float)width, ((float)(best / (size_t)width) + 0.5f) / (float)height };
    return true;
}

// The model's answer for a painted frame.
struct Answer
{
    Model::Logits logits;
    std::vector<float> pointer;
    float objectScore = 0.0f;
    float iou = 0.0f; // How good the model thinks it is.
    Fit fit;          // How well it keeps to the strokes.
    bool ok = false;
};

int likeliestOfThree(const Model::Decoded& decoded)
{
    int best = 1;
    for (int k = 2; k < Model::maskCount; ++k)
        if (decoded.iou[(size_t)k] > decoded.iou[(size_t)best]) best = k;
    return best;
}

// SAM 2's own choice: for one click (or none, tracking) the likeliest of its
// three answers; for more, its one answer unless it is unsure of it.
int ownChoice(const Model::Decoded& decoded, bool three)
{
    if (three) return likeliestOfThree(decoded);
    return Model::stability(decoded.masks[0]) >= 0.98f ? 0 : likeliestOfThree(decoded);
}

// Of the model's answers, the one that keeps to the strokes: its own choice,
// unless another takes in clearly more of what was painted (less of what
// was painted out), or more of it and no more besides (an answer that
// covers the strokes better while smaller is the subject more nearly; one
// that covers them a little better only by taking in more of the frame is
// a stroke gone over the subject's edge, and does not win; nor does one
// many times larger that the model itself thinks much less of: the
// background around the subject, taking in a sliver of stroke more).
int keptToStrokes(const Model::Decoded& decoded, bool three, const std::array<Fit, Model::maskCount>& fits)
{
    int chosen = ownChoice(decoded, three);
    for (int k = 0; k < Model::maskCount; ++k)
    {
        const auto& a = fits[(size_t)k];
        const auto& b = fits[(size_t)chosen];
        const bool farLarger = (double)a.area > 3.0 * (double)juce::jmax<size_t>(1, b.area)
                            && decoded.iou[(size_t)k] < decoded.iou[(size_t)chosen] - 0.2f && b.covered >= 0.5f;
        if ((a.score() > b.score() + 0.05f && !farLarger) || (a.score() > b.score() + 0.01f && a.area <= b.area && a.area > 0)) chosen = k;
    }
    return chosen;
}

// The strokes as clicks, answered by the model; then, as a person using it
// would, another click where its answer most misses what was painted (in
// the middle of the largest piece missed), until it keeps to the strokes.
// `conditioned`: the frame's features with what is remembered (null: the
// frame alone); `arrived`: the mask tracked to it (or null), refined by the clicks.
Answer answerStrokes(const Model::Features& frame, const std::vector<float>* conditioned, const Model::Logits* arrived,
                     const std::vector<Stroke>& strokes, int width, int height, float spread)
{
    Answer answer;
    std::vector<juce::uint8> keep, remove;
    rasterise(strokes, width, height, keep, remove);
    std::vector<juce::Point<float>> points;
    std::vector<float> labels;
    promptOf(strokes, width, height, points, labels);
    if (points.empty()) return answer;
    const float threshold = thresholdFor(spread);
    const auto& features = conditioned != nullptr ? *conditioned : frame.top;
    const auto clamped = [](Model::Logits logits)
    {
        for (auto& v : logits) v = juce::jlimit(-32.0f, 32.0f, v);
        return logits;
    };
    Model::Logits input;
    if (arrived != nullptr) input = clamped(*arrived);
    const bool three = points.size() <= 1;
    Model::Decoded decoded;
    if (!Model::decode(features, conditioned != nullptr, frame, points, labels, arrived != nullptr ? &input : nullptr, decoded)) return answer;
    std::array<std::vector<float>, Model::maskCount> grids;
    std::array<Fit, Model::maskCount> fits;
    for (size_t k = 0; k < (size_t)Model::maskCount; ++k)
    {
        grids[k] = logitsOnGrid(decoded.masks[k], width, height);
        fits[k] = fitOf(grids[k], threshold, keep, remove);
    }
    int chosen = keptToStrokes(decoded, three, fits);
    // The spread: of the answers that keep to the strokes as well, a smaller
    // one (lower: the part painted on) or a larger (higher: all of it).
    {
        const auto asWell = [&](int k)
        {
            return fits[(size_t)k].score() >= fits[(size_t)chosen].score() - 0.03f && decoded.iou[(size_t)k] >= 0.5f
                && fits[(size_t)k].area > 0;
        };
        int pick = chosen;
        for (int k = 0; k < Model::maskCount; ++k)
        {
            if (k == chosen || !asWell(k)) continue;
            const auto area = (double)fits[(size_t)k].area, best = (double)fits[(size_t)pick].area, own = (double)fits[(size_t)chosen].area;
            if (spread < 0.4f && area < own * 0.9 && (pick == chosen || area < best)) pick = k;
            if (spread > 0.6f && area > own * 1.1 && (pick == chosen || area > best)) pick = k;
        }
        chosen = pick;
    }
    answer.logits = decoded.masks[(size_t)chosen];
    answer.pointer = decoded.pointers[(size_t)chosen];
    answer.objectScore = decoded.objectScore;
    answer.iou = decoded.iou[(size_t)chosen];
    answer.ok = true;
    auto grid = grids[(size_t)chosen];
    auto fit = fits[(size_t)chosen];
    for (int round = 0; round < 3 && points.size() < 16; ++round)
    {
        if (fit.covered >= 0.97f && fit.leaked <= 0.03f) break;
        const bool missed = 1.0f - fit.covered >= fit.leaked;
        std::vector<juce::uint8> wrong(grid.size(), 0);
        for (size_t i = 0; i < grid.size(); ++i)
            wrong[i] = missed ? (keep[i] == 2 && grid[i] <= threshold) : (remove[i] == 2 && grid[i] > threshold);
        juce::Point<float> click;
        if (!middleOfLargest(wrong, width, height, click)) break;
        points.push_back(click);
        labels.push_back(missed ? 1.0f : 0.0f);
        const auto previous = clamped(answer.logits);
        Model::Decoded again;
        if (!Model::decode(features, conditioned != nullptr, frame, points, labels, &previous, again)) break;
        std::array<std::vector<float>, Model::maskCount> againGrids;
        std::array<Fit, Model::maskCount> againFits;
        for (size_t c = 0; c < (size_t)Model::maskCount; ++c)
        {
            againGrids[c] = logitsOnGrid(again.masks[c], width, height);
            againFits[c] = fitOf(againGrids[c], threshold, keep, remove);
        }
        const int k = keptToStrokes(again, false, againFits);
        auto kGrid = std::move(againGrids[(size_t)k]);
        const auto kFit = againFits[(size_t)k];
        if (kFit.score() <= fit.score() + 0.01f) break;
        answer.logits = again.masks[(size_t)k];
        answer.pointer = again.pointers[(size_t)k];
        answer.objectScore = again.objectScore;
        answer.iou = again.iou[(size_t)k];
        grid = std::move(kGrid);
        fit = kFit;
    }
    answer.fit = fit;
    return answer;
}

// The model's mask (logits on the grid) with its edge settled on the
// picture's: where the model is sure it stands (more than a band from its
// edge it is held); along its edge, where it is not, the colours either side
// of it there (local colours, as the tracking without the model uses) and
// the picture's edges decide, by graph cut. A painted frame's strokes are held.
Matte settle(const Picture& picture, const std::vector<float>& logits, float threshold, const std::vector<juce::uint8>* keep,
             const std::vector<juce::uint8>* remove)
{
    const int width = picture.width, height = picture.height;
    const size_t n = (size_t)width * (size_t)height;
    std::vector<juce::uint8> shape(n), outside(n);
    for (size_t i = 0; i < n; ++i)
    {
        shape[i] = logits[i] > threshold ? 1 : 0;
        outside[i] = shape[i] != 0 ? 0 : 1;
    }
    auto bounds = boundsOf(shape, width, height);
    if (keep != nullptr)
    {
        std::vector<juce::uint8> core(n);
        for (size_t i = 0; i < n; ++i) core[i] = (*keep)[i] == 2 ? 1 : 0;
        const auto painted = boundsOf(core, width, height);
        bounds = bounds.isEmpty() ? painted : painted.isEmpty() ? bounds : bounds.getUnion(painted);
    }
    if (bounds.isEmpty()) return Matte(n, 0);
    const float band = juce::jmax(4.0f, 0.025f * (float)juce::jmax(width, height));
    const auto toOutside = distanceTo(outside, width, height), toInside = distanceTo(shape, width, height);
    Costs costs;
    costs.area = bounds.expanded(juce::roundToInt(band) + 2).getIntersection({ 0, 0, width, height });
    costs.hold.assign(n, 0);
    for (size_t i = 0; i < n; ++i)
    {
        if (shape[i] != 0 && toOutside[i] > band) costs.hold[i] = 1;
        else if (shape[i] == 0 && toInside[i] > band) costs.hold[i] = 2;
        if (keep != nullptr && (*keep)[i] == 2) costs.hold[i] = 1;
        if (remove != nullptr && (*remove)[i] == 2) costs.hold[i] = 2;
    }
    Matte modelMatte(n);
    for (size_t i = 0; i < n; ++i) modelMatte[i] = shape[i] != 0 ? 255 : 0;
    const auto local = localColours(picture, modelMatte, picture, shape, nullptr, windowFor(width, height), rimFor(width, height));
    constexpr float strength = 2.5f;
    const size_t areaCount = (size_t)costs.area.getWidth() * (size_t)costs.area.getHeight();
    costs.subject.resize(areaCount);
    costs.other.resize(areaCount);
    size_t k = 0;
    for (int y = costs.area.getY(); y < costs.area.getBottom(); ++y)
        for (int x = costs.area.getX(); x < costs.area.getRight(); ++x, ++k)
        {
            const size_t i = (size_t)y * (size_t)width + (size_t)x;
            const float sure = 1.0f / (1.0f + std::exp(-juce::jlimit(-30.0f, 30.0f, logits[i] - threshold)));
            float p = sure;
            if (local.weight[i] > 0.0f)
            {
                const float cover = juce::jmin(1.0f, local.weight[i] / 0.6f);
                const float trust = juce::jlimit(0.0f, 1.0f, (local.confidence[i] - 0.5f) / 0.3f);
                const float unsure = 1.0f - std::abs(2.0f * sure - 1.0f);
                p += cover * trust * unsure * (local.probability[i] - sure);
            }
            p = juce::jlimit(0.01f, 0.99f, p);
            costs.subject[k] = -std::log(p) * strength;
            costs.other[k] = -std::log(1.0f - p) * strength;
        }
    auto matte = graphCut(picture, costs);
    // (Pieces kept: those on the model's mask or on what was painted; however
    // small, those on what was painted or where the model is sure.)
    auto anchor = shape;
    std::vector<juce::uint8> held(n, 0);
    for (size_t i = 0; i < n; ++i)
    {
        const bool painted = keep != nullptr && (*keep)[i] == 2;
        if (painted) anchor[i] = 1;
        held[i] = painted || logits[i] > threshold + 4.0f ? 1 : 0;
    }
    tidy(matte, width, height, anchor, remove, &held);
    return matte;
}

// A painted frame's cut (logits on the grid), as edits: what arrived (the
// cut tracked to it: kept as it is) or, with nothing, the model's answer to
// all its strokes; then each stroke the cut leaves out adds the thing it is
// on (a piece of its own, however far from the rest: a stroke on a floating
// rock takes that rock), and each Option stroke the cut takes in removes
// the thing under it near the stroke. So a small correction changes what is
// around it only, never the good cut that arrived.
struct PaintedCut
{
    std::vector<float> grid;
    std::vector<float> pointer;
    float objectScore = 0.0f;
    bool ok = false;
};

PaintedCut paintedCut(const Model::Features& frame, const std::vector<float>* conditioned, const std::vector<float>* arrivedGrid,
                      const std::vector<float>* arrivedPointer, float arrivedScore, const std::vector<Stroke>& strokes, int width, int height,
                      float spread)
{
    PaintedCut cut;
    const float threshold = thresholdFor(spread);
    const size_t n = (size_t)width * (size_t)height;
    if (arrivedGrid != nullptr && arrivedGrid->size() == n)
    {
        cut.grid = *arrivedGrid;
        if (arrivedPointer != nullptr) cut.pointer = *arrivedPointer;
        cut.objectScore = arrivedScore;
        cut.ok = true;
    }
    else
    {
        // The strokes in groups (those within an eighth of the frame of each
        // other: one subject painted in several strokes); groups apart are
        // things apart, each answered on its own (answered together, the
        // model takes what lies between them too).
        std::vector<Stroke> keeps, removesOnly;
        for (const auto& stroke : strokes)
            if (!stroke.points.empty()) (stroke.keep ? keeps : removesOnly).push_back(stroke);
        std::vector<int> group(keeps.size());
        std::iota(group.begin(), group.end(), 0);
        const std::function<int(int)> root = [&](int i) { return group[(size_t)i] == i ? i : group[(size_t)i] = root(group[(size_t)i]); };
        {
            const float reach = 0.125f * (float)juce::jmax(width, height);
            std::vector<std::vector<juce::uint8>> painted(keeps.size());
            std::vector<juce::uint8> unused;
            for (size_t a = 0; a < keeps.size(); ++a)
            {
                rasterise({ keeps[a] }, width, height, painted[a], unused);
                for (auto& v : painted[a]) v = v != 0 ? 1 : 0;
            }
            for (size_t a = 0; a < keeps.size(); ++a)
            {
                const auto near = distanceTo(painted[a], width, height);
                for (size_t b = a + 1; b < keeps.size(); ++b)
                    for (size_t i = 0; i < n; ++i)
                        if (painted[b][i] != 0 && near[i] <= reach)
                        {
                            group[(size_t)root((int)b)] = root((int)a);
                            break;
                        }
            }
        }
        std::map<int, std::vector<Stroke>> groups;
        for (size_t a = 0; a < keeps.size(); ++a) groups[root((int)a)].push_back(keeps[a]);
        if (groups.empty()) groups[0] = {};
        size_t biggest = 0;
        for (auto& [id, members] : groups)
        {
            members.insert(members.end(), removesOnly.begin(), removesOnly.end());
            auto answer = answerStrokes(frame, conditioned, nullptr, members, width, height, spread);
            if (conditioned != nullptr)
            {
                // Also the frame on its own (as the live cut while painting): the better.
                const auto alone = answerStrokes(frame, nullptr, nullptr, members, width, height, spread);
                if (alone.ok && (!answer.ok || alone.fit.score() > answer.fit.score() + 0.03f
                                 || (alone.fit.score() >= answer.fit.score() - 0.03f && alone.iou > answer.iou + 0.05f)))
                    answer = alone;
            }
            if (!answer.ok) continue;
            const auto grid = logitsOnGrid(answer.logits, width, height);
            if (!cut.ok)
                cut.grid = grid;
            else
                for (size_t i = 0; i < n; ++i) cut.grid[i] = juce::jmax(cut.grid[i], grid[i]);
            if (!cut.ok || answer.fit.area > biggest)
            {
                // (Remembered by the largest's pointer.)
                biggest = answer.fit.area;
                cut.pointer = answer.pointer;
                cut.objectScore = answer.objectScore;
            }
            cut.ok = true;
        }
        if (!cut.ok) return cut;
    }
    std::vector<Stroke> removes;
    for (const auto& stroke : strokes)
        if (!stroke.keep && !stroke.points.empty()) removes.push_back(stroke);
    std::vector<juce::uint8> keep, remove;
    for (const auto& stroke : strokes)
    {
        if (stroke.points.empty()) continue;
        rasterise({ stroke }, width, height, keep, remove);
        const auto& mine = stroke.keep ? keep : remove;
        size_t core = 0, inside = 0;
        for (size_t i = 0; i < n; ++i)
            if (mine[i] == 2)
            {
                ++core;
                inside += cut.grid[i] > threshold ? 1 : 0;
            }
        if (core == 0) continue;
        const float share = (float)inside / (float)core;
        if (stroke.keep && share < 0.6f)
        {
            // Left out: the thing it is on, added.
            auto ask = removes;
            ask.insert(ask.begin(), stroke);
            const auto piece = answerStrokes(frame, nullptr, nullptr, ask, width, height, spread);
            if (!piece.ok) continue;
            const auto grid = logitsOnGrid(piece.logits, width, height);
            for (size_t i = 0; i < n; ++i) cut.grid[i] = juce::jmax(cut.grid[i], grid[i]);
        }
        else if (!stroke.keep && share > 0.2f)
        {
            // Taken in: the thing under it, taken out.
            auto asKeep = stroke;
            asKeep.keep = true;
            const auto piece = answerStrokes(frame, nullptr, nullptr, { asKeep }, width, height, spread);
            if (!piece.ok) continue;
            const auto grid = logitsOnGrid(piece.logits, width, height);
            std::vector<juce::uint8> painted(n);
            for (size_t i = 0; i < n; ++i) painted[i] = remove[i] != 0 ? 1 : 0;
            const auto away = distanceTo(painted, width, height);
            // All of it, if as much as a quarter of the cut is left (a piece,
            // a part); if it is nearly all the cut (the model took the whole
            // subject for it), only near the stroke.
            size_t cutArea = 0, left = 0;
            for (size_t i = 0; i < n; ++i)
                if (cut.grid[i] > threshold)
                {
                    ++cutArea;
                    left += grid[i] > threshold ? 0 : 1;
                }
            const bool whole = cutArea > 0 && (double)left >= 0.25 * (double)cutArea;
            const float reach = whole ? std::numeric_limits<float>::max()
                                      : juce::jmax(4.0f * stroke.radius * (float)height, 0.06f * (float)juce::jmax(width, height));
            for (size_t i = 0; i < n; ++i)
                if (grid[i] > threshold && away[i] <= reach) cut.grid[i] = juce::jmin(cut.grid[i], threshold - 4.0f);
        }
    }
    return cut;
}

// --- Cache files of tracked frames ------------------------------------------------------------------------

// A matte as runs: (value, length as a varint)...
std::vector<juce::uint8> compress(const Matte& matte)
{
    std::vector<juce::uint8> out;
    size_t i = 0;
    while (i < matte.size())
    {
        const auto value = matte[i];
        size_t run = 1;
        while (i + run < matte.size() && matte[i + run] == value) ++run;
        out.push_back(value);
        auto length = run;
        do
        {
            auto byte = (juce::uint8)(length & 0x7f);
            length >>= 7;
            if (length > 0) byte |= 0x80;
            out.push_back(byte);
        } while (length > 0);
        i += run;
    }
    return out;
}

std::shared_ptr<Matte> decompress(const std::vector<juce::uint8>& runs, size_t size)
{
    auto matte = std::make_shared<Matte>(size, 0);
    size_t at = 0, i = 0;
    while (i < runs.size() && at < size)
    {
        const auto value = runs[i++];
        size_t length = 0;
        int shift = 0;
        while (i < runs.size())
        {
            const auto byte = runs[i++];
            length |= (size_t)(byte & 0x7f) << shift;
            shift += 7;
            if ((byte & 0x80) == 0) break;
        }
        const size_t end = juce::jmin(size, at + length);
        std::fill(matte->begin() + (std::ptrdiff_t)at, matte->begin() + (std::ptrdiff_t)end, value);
        at = end;
    }
    return matte;
}

juce::File& testingFolder()
{
    static juce::File folder;
    return folder;
}

const char fileMagic[4] { 'R', 'T', 'O', '2' };
}

// --- The brush ---------------------------------------------------------------------------------------------

bool Brush::empty() const
{
    for (const auto& key : keys)
        for (const auto& stroke : key.strokes)
            if (stroke.keep && !stroke.points.empty()) return false;
    return true;
}

const Key* Brush::keyNear(double time, double fps) const
{
    const auto frame = frameAt(time, fps);
    for (const auto& key : keys)
        if (frameAt(key.time, fps) == frame) return &key;
    return nullptr;
}

juce::uint64 cutSignature(const std::vector<Stroke>& strokes, float spread, int width, int height)
{
    Hasher h;
    h.add(strokes);
    h.add(juce::jlimit(0.0f, 1.0f, spread));
    h.add(width);
    h.add(height);
    return h.value;
}

juce::String cutToString(const std::vector<juce::uint8>& matte)
{
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream gzip(packed, 6);
        gzip.write(matte.data(), matte.size());
        gzip.flush();
    }
    return juce::Base64::toBase64(packed.getData(), packed.getDataSize());
}

std::shared_ptr<const std::vector<juce::uint8>> cutFromString(const juce::String& text, int width, int height)
{
    if (text.isEmpty() || width <= 0 || height <= 0 || width > 4096 || height > 4096) return nullptr;
    // (A project's snapshot is made again on every edit: the cuts read last are kept.)
    static std::mutex lock;
    static std::map<juce::uint64, std::shared_ptr<const std::vector<juce::uint8>>> recent;
    Hasher h;
    h.add(text);
    h.add(width);
    h.add(height);
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (const auto found = recent.find(h.value); found != recent.end()) return found->second;
    }
    juce::MemoryOutputStream packed;
    if (!juce::Base64::convertFromBase64(packed, text)) return nullptr;
    juce::MemoryInputStream in(packed.getData(), packed.getDataSize(), false);
    juce::GZIPDecompressorInputStream gzip(in);
    const size_t n = (size_t)width * (size_t)height;
    auto matte = std::make_shared<std::vector<juce::uint8>>(n);
    // (Exactly the grid's size: a damaged or foreign cut is not one.)
    juce::uint8 extra = 0;
    if (gzip.read(matte->data(), (int)n) != (int)n || gzip.read(&extra, 1) > 0) return nullptr;
    const std::lock_guard<std::mutex> guard(lock);
    if (recent.size() > 256) recent.clear();
    return recent[h.value] = matte;
}

juce::String Brush::strokeToString(const Stroke& stroke)
{
    juce::StringArray parts;
    for (const auto& point : stroke.points)
        parts.add(juce::String(point.x, 4) + "," + juce::String(point.y, 4));
    return parts.joinIntoString(" ");
}

Stroke Brush::strokeFromString(const juce::String& text)
{
    Stroke stroke;
    for (const auto& pair : juce::StringArray::fromTokens(text, " ", ""))
    {
        if (!pair.contains(",")) continue;
        const auto x = pair.upToFirstOccurrenceOf(",", false, false).getFloatValue();
        const auto y = pair.fromFirstOccurrenceOf(",", false, false).getFloatValue();
        if (std::isfinite(x) && std::isfinite(y)) stroke.points.push_back({ juce::jlimit(-1.0f, 2.0f, x), juce::jlimit(-1.0f, 2.0f, y) });
    }
    return stroke;
}

Grid gridFor(const VideoInfo& info)
{
    Grid grid;
    const int w = juce::jmax(1, info.width), h = juce::jmax(1, info.height);
    const float shrink = juce::jmin(1.0f, (float)gridSide / (float)juce::jmax(w, h));
    grid.width = juce::jmax(16, juce::roundToInt((float)w * shrink));
    grid.height = juce::jmax(16, juce::roundToInt((float)h * shrink));
    // Slots finer than any frame: 60 a second at least (more for a faster
    // file). A file's frames need not keep to its frame rate (drawn animation
    // holds drawings, variable frame rates): numbered by its nominal rate,
    // two drawings could share a number, the second shown with the first's
    // cut. Slots that fall on the same frame share its cut (it is cut once).
    const double nominal = info.frameRate > 1.0 && info.frameRate < 241.0 ? info.frameRate : 30.0;
    grid.fps = juce::jlimit(60.0, 240.0, std::ceil(nominal - 1.0e-3));
    return grid;
}

int Plan::spanOf(juce::int64 frame) const
{
    for (size_t i = 0; i < spans.size(); ++i)
        if (spans[i].contains(frame)) return (int)i;
    return -1;
}

std::shared_ptr<const Plan> makePlan(const juce::File& media, const VideoInfo& info, const Brush& brush, double inSeconds,
                                     double outSeconds)
{
    if (brush.empty()) return nullptr;
    auto plan = std::make_shared<Plan>();
    plan->media = media;
    plan->grid = gridFor(info);
    plan->spread = juce::jlimit(0.0f, 1.0f, brush.spread);
    plan->fileFps = info.frameRate > 1.0 && info.frameRate < 241.0 ? info.frameRate : 30.0;
    // The model, when it is installed and not known to fail (loading
    // meanwhile, off this thread). One that cannot run (its runtime or a
    // model did not load) leaves the plan to the colours and motion, and the
    // plan's cache says which it is (below): the snapshot is made again once
    // that is known (TimingProject::getSnapshot), so tracking moves to them.
    plan->model = Model::usable();
    if (plan->model) Model::prepare();
    const double fps = plan->grid.fps;
    // One key a frame (strokes on one frame together), in time order.
    auto sorted = brush.keys;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Key& a, const Key& b) { return a.time < b.time; });
    for (const auto& key : sorted)
    {
        if (key.strokes.empty()) continue;
        const auto frame = frameAt(key.time, fps);
        if (!plan->keyFrames.empty() && plan->keyFrames.back() == frame)
        {
            plan->keys.back().strokes.insert(plan->keys.back().strokes.end(), key.strokes.begin(), key.strokes.end());
            plan->keys.back().cut = nullptr; // (Kept for one key's strokes, not the two together.)
        }
        else
        {
            plan->keys.push_back(key);
            plan->keyFrames.push_back(frame);
        }
    }
    // A kept cut is used only at this grid's size.
    for (auto& key : plan->keys)
        if (key.cut != nullptr && (key.cutWidth != plan->grid.width || key.cutHeight != plan->grid.height
                                   || key.cut->size() != (size_t)plan->grid.width * (size_t)plan->grid.height))
            key.cut = nullptr;
    // The base: the key painted first (else the first with the subject in it).
    const auto baseFrame = brush.baseTime >= 0.0 ? frameAt(brush.baseTime, fps) : (juce::int64)-1;
    for (size_t i = 0; i < plan->keys.size(); ++i)
    {
        const bool keeps = std::any_of(plan->keys[i].strokes.begin(), plan->keys[i].strokes.end(),
                                       [](const Stroke& s) { return s.keep && !s.points.empty(); });
        if (!keeps) continue;
        if (plan->keyFrames[i] == baseFrame) { plan->base = (int)i; break; }
        if (plan->base < 0) plan->base = (int)i;
    }
    if (plan->base < 0) return nullptr;
    const double last = outSeconds > inSeconds ? outSeconds : inSeconds + 1.0 / fps;
    plan->firstFrame = juce::jmin(frameAt(juce::jmax(0.0, inSeconds), fps), plan->keyFrames.front());
    plan->lastFrame = juce::jmax(juce::jmax(plan->firstFrame, frameAt(last - 0.5 / fps, fps)), plan->keyFrames.back());

    Hasher media0;
    media0.add(media.getFullPathName());
    media0.add(media.getSize());
    media0.add(media.getLastModificationTime().toMilliseconds());
    media0.add(plan->grid.width);
    media0.add(plan->grid.height);
    media0.add(fps);
    media0.add(algorithmVersion);
    media0.add(juce::jlimit(0.0f, 1.0f, brush.spread));
    media0.add(plan->model ? 1 : 0);
    const int n = (int)plan->keys.size(), b = plan->base;
    const auto next = [](juce::uint64 previous, juce::int64 frame, const Key& key, int direction)
    {
        Hasher h;
        h.add(previous);
        h.add(frame);
        h.add(direction);
        h.add(key.strokes);
        // (A kept cut is what the frame is: the frames on from it depend on it.)
        if (key.cut != nullptr)
        {
            h.add(juce::String("cut"));
            h.bytes(key.cut->data(), key.cut->size());
        }
        return h.value;
    };
    // On from the base, and the keys after it.
    juce::uint64 hash = next(media0.value, plan->keyFrames[(size_t)b], plan->keys[(size_t)b], 0);
    const juce::uint64 baseHash = hash;
    for (int i = b; i < n; ++i)
    {
        if (i > b) hash = next(hash, plan->keyFrames[(size_t)i], plan->keys[(size_t)i], 1);
        Span span;
        span.hash = hash;
        span.start = plan->keyFrames[(size_t)i];
        span.direction = 1;
        span.length = (i + 1 < n ? plan->keyFrames[(size_t)i + 1] : plan->lastFrame + 1) - span.start;
        span.key = i;
        span.fromBase = i == b;
        plan->spans.push_back(span);
    }
    // Back from the base, and the keys before it.
    {
        Hasher h;
        h.add(baseHash);
        h.add(juce::String("back"));
        hash = h.value;
        Span span;
        span.hash = hash;
        span.start = plan->keyFrames[(size_t)b] - 1;
        span.direction = -1;
        span.length = span.start - (b > 0 ? plan->keyFrames[(size_t)b - 1] : plan->firstFrame - 1);
        plan->spans.push_back(span);
        for (int i = b - 1; i >= 0; --i)
        {
            hash = next(hash, plan->keyFrames[(size_t)i], plan->keys[(size_t)i], -1);
            Span back;
            back.hash = hash;
            back.start = plan->keyFrames[(size_t)i];
            back.direction = -1;
            back.length = back.start - (i > 0 ? plan->keyFrames[(size_t)i - 1] : plan->firstFrame - 1);
            back.key = i;
            plan->spans.push_back(back);
        }
    }
    Hasher whole;
    for (const auto& span : plan->spans)
    {
        whole.add(span.hash);
        whole.add(span.length);
    }
    plan->id = whole.value;
    return plan;
}

// --- Pictures and strokes ----------------------------------------------------------------------------------

Picture Picture::fromImage(const juce::Image& image, int width, int height)
{
    Picture picture;
    picture.width = width;
    picture.height = height;
    juce::Image small(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    {
        juce::Graphics g(small);
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(image, juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height), juce::RectanglePlacement::stretchToFit);
    }
    picture.rgb.resize((size_t)width * (size_t)height * 3);
    picture.grey.resize((size_t)width * (size_t)height);
    const juce::Image::BitmapData pixels(small, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < height; ++y)
    {
        const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
        for (int x = 0; x < width; ++x)
        {
            auto p = row[x];
            p.unpremultiply();
            const size_t i = (size_t)y * (size_t)width + (size_t)x;
            picture.rgb[i * 3] = p.getRed();
            picture.rgb[i * 3 + 1] = p.getGreen();
            picture.rgb[i * 3 + 2] = p.getBlue();
            picture.grey[i] = 0.299f * p.getRed() + 0.587f * p.getGreen() + 0.114f * p.getBlue();
        }
    }
    return picture;
}

void rasterise(const std::vector<Stroke>& strokes, int width, int height, std::vector<juce::uint8>& keep,
               std::vector<juce::uint8>& remove)
{
    const size_t n = (size_t)width * (size_t)height;
    keep.assign(n, 0);
    remove.assign(n, 0);
    // Later strokes over earlier ones (painting away part of what was painted
    // in). Each stroke's middle half (2) is held as it says; its rim (1)
    // leans that way but the colours can overrule it: strokes are painted
    // roughly, and their edge often goes over the subject's.
    juce::Image shape(juce::Image::SingleChannel, width, height, true, juce::SoftwareImageType());
    for (const auto& stroke : strokes)
    {
        if (stroke.points.empty()) continue;
        shape.clear(shape.getBounds());
        const float r = juce::jmax(0.75f, stroke.radius * (float)height);
        const auto at = [&](juce::Point<float> p) { return juce::Point<float>(p.x * (float)width, p.y * (float)height); };
        const auto pathOf = [&](float radius)
        {
            juce::Path path;
            if (stroke.points.size() == 1)
                path.addEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(at(stroke.points[0])));
            else
            {
                juce::Path line;
                line.startNewSubPath(at(stroke.points[0]));
                for (size_t i = 1; i < stroke.points.size(); ++i) line.lineTo(at(stroke.points[i]));
                juce::PathStrokeType(radius * 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(path, line);
            }
            return path;
        };
        {
            juce::Graphics g(shape);
            g.setColour(juce::Colour::greyLevel(0.5f));
            g.fillPath(pathOf(r));
            g.setColour(juce::Colours::white);
            g.fillPath(pathOf(juce::jmax(1.0f, r * 0.5f))); // (At least two pixels across: a thin stroke keeps a middle.)
        }
        const juce::Image::BitmapData pixels(shape, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < width; ++x)
            {
                const auto value = row[(size_t)x * (size_t)pixels.pixelStride];
                if (value < 64) continue;
                const juce::uint8 level = value > 191 ? 2 : 1;
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                keep[i] = stroke.keep ? level : 0;
                remove[i] = stroke.keep ? 0 : level;
            }
        }
    }
}

// --- The cut ---------------------------------------------------------------------------------------------

Matte cutFromStrokes(const Picture& picture, const std::vector<Stroke>& strokes, int passes, float spread)
{
    const int width = picture.width, height = picture.height;
    const size_t n = (size_t)width * (size_t)height;
    std::vector<juce::uint8> keep, remove;
    rasterise(strokes, width, height, keep, remove);
    if (std::none_of(keep.begin(), keep.end(), [](juce::uint8 v) { return v != 0; })) return Matte(n, 0);
    // How far each pixel is from what was painted in: the subject is near
    // it (it was painted roughly inside), the far parts of the frame are not.
    const auto distance = distanceTo(keep, width, height);
    const float radius = meanRadius(strokes, height);
    // The spread: how far from the strokes the subject may reach (a third as
    // far to three times as far), and how readily like colours are taken in.
    spread = juce::jlimit(0.0f, 1.0f, spread);
    const float reach = std::pow(3.0f, 2.0f * spread - 1.0f);
    const float bias = (0.5f - spread) * 3.0f;
    const float far = juce::jmax(4.0f * radius, 0.06f * (float)juce::jmax(width, height)) * reach;
    Costs costs;
    costs.area = { 0, 0, width, height };
    costs.hold.assign(n, 0);
    for (size_t i = 0; i < n; ++i) costs.hold[i] = keep[i] == 2 ? 1 : remove[i] == 2 ? 2 : 0;
    std::vector<juce::uint8> cores(n);
    for (size_t i = 0; i < n; ++i) cores[i] = keep[i] == 2 ? 1 : 0;
    // First guess: the strokes, and the far parts as not.
    Matte labels(n, 0);
    std::vector<juce::uint8> unsure(n, 0);
    for (size_t i = 0; i < n; ++i)
    {
        labels[i] = keep[i] == 2 ? 255 : 0;
        unsure[i] = keep[i] != 2 && remove[i] != 2 && distance[i] < far ? 1 : 0;
    }
    Matte matte(n, 0);
    for (int pass = 0; pass < juce::jmax(1, passes); ++pass)
    {
        std::vector<juce::uint8> subjectPick(n), otherPick(n);
        for (size_t i = 0; i < n; ++i)
        {
            subjectPick[i] = labels[i] > 127 ? 1 : 0;
            otherPick[i] = labels[i] <= 127 && (pass > 0 || unsure[i] == 0) ? 1 : 0;
        }
        Mixture subject, other;
        subject.fit(samplesOf(picture, subjectPick, 6000), 5, 17u + (juce::uint32)pass);
        other.fit(samplesOf(picture, otherPick, 8000), 6, 29u + (juce::uint32)pass);
        costs.subject.resize(n);
        costs.other.resize(n);
        for (size_t i = 0; i < n; ++i)
        {
            const float* c = &picture.rgb[i * 3];
            costs.subject[i] = -subject.logLikelihood(c) + 3.0f * juce::jmax(0.0f, distance[i] - radius) / far + bias
                             + (remove[i] == 1 ? rimLean : 0.0f);
            costs.other[i] = -other.logLikelihood(c) + (keep[i] == 1 ? rimLean : 0.0f);
        }
        matte = graphCut(picture, costs);
        tidy(matte, width, height, keep, &remove, &cores);
        labels = matte;
    }
    // Then along its edge with local colours: each stretch of the edge told
    // apart by what is on either side of it just there (a colour that is in
    // the subject here and in the background over there no longer confuses
    // it), and a rim unlike the background beside it (an ink outline, a dark
    // edge) taken in. Twice when there is time: the second learns what the first took in.
    const int window = windowFor(width, height);
    const float rim = rimFor(width, height);
    for (int refinement = 0; refinement < (passes >= 3 ? 2 : 1); ++refinement)
    {
        std::vector<juce::uint8> shape(n), outside(n);
        for (size_t i = 0; i < n; ++i)
        {
            shape[i] = matte[i] > 127 ? 1 : 0;
            outside[i] = shape[i] != 0 ? 0 : 1;
        }
        if (std::none_of(shape.begin(), shape.end(), [](juce::uint8 v) { return v != 0; })) break;
        const auto toOutside = distanceTo(outside, width, height), toInside = distanceTo(shape, width, height);
        const auto local = localColours(picture, matte, picture, shape, nullptr, window, rim);
        Costs refined = costs;
        addLocalCosts(refined, width, local, shape, toOutside, toInside, window);
        matte = graphCut(picture, refined);
        tidy(matte, width, height, keep, &remove, &cores);
    }
    return matte;
}

bool isHardCut(const Picture& previous, const Picture& next)
{
    // Another shot (a cut in the video): its frames are not the same scene
    // moved on, so the subject is not followed into it. Within a shot the
    // colours stay alike (their histograms overlap by about 0.9) and the
    // brightness changes by a few levels; across a cut the colours change
    // (an overlap under 0.8) or the brightness by 25 levels or more.
    if (previous.grey.size() != next.grey.size() || next.grey.empty()) return false;
    std::array<double, 64> a {}, b {};
    double difference = 0.0;
    size_t count = 0;
    const auto bin = [](const float* c) { return ((int)(c[0] / 64.0f) & 3) * 16 + ((int)(c[1] / 64.0f) & 3) * 4 + ((int)(c[2] / 64.0f) & 3); };
    for (size_t i = 0; i < next.grey.size(); i += 5)
    {
        a[(size_t)bin(&previous.rgb[i * 3])] += 1.0;
        b[(size_t)bin(&next.rgb[i * 3])] += 1.0;
        difference += std::abs(next.grey[i] - previous.grey[i]);
        ++count;
    }
    double overlap = 0.0;
    for (size_t k = 0; k < a.size(); ++k) overlap += juce::jmin(a[k], b[k]);
    overlap /= (double)count;
    difference /= (double)count;
    // (Strict: a flash or a quick turn of the camera is not another shot; a
    // false cut would lose the subject for the rest of the clip.)
    return overlap < 0.5 || (overlap < 0.8 && difference > 24.0);
}

std::vector<float> subjectColours(const Picture& picture, const Matte& matte)
{
    std::vector<juce::uint8> pick(matte.size());
    for (size_t i = 0; i < matte.size(); ++i) pick[i] = matte[i] > 127 ? 1 : 0;
    return samplesOf(picture, pick, 3000);
}

Matte cutFromPrevious(const Picture& previous, const Matte& previousMatte, const Picture& next, const std::vector<Stroke>* strokes,
                      const std::vector<float>* reference, float spread)
{
    const int width = next.width, height = next.height;
    const size_t n = (size_t)width * (size_t)height;
    std::vector<juce::uint8> keep(n, 0), remove(n, 0);
    if (strokes != nullptr) rasterise(*strokes, width, height, keep, remove);
    const auto before = boundsOf(previousMatte, width, height);
    if (before.isEmpty() || isHardCut(previous, next))
        return strokes != nullptr ? cutFromStrokes(next, *strokes, 3, spread) : Matte(n, 0);
    const int reach = juce::jmax(16, juce::roundToInt(0.1f * (float)juce::jmax(width, height)));
    const auto searched = before.expanded(reach).getIntersection({ 0, 0, width, height });
    const auto motion = motionBetween(previous, next, searched, previousMatte);

    // The previous cut, moved along the motion; with a key's strokes over it.
    std::vector<juce::uint8> moved(n, 0), entering(n, 0);
    for (int y = searched.getY(); y < searched.getBottom(); ++y)
        for (int x = searched.getX(); x < searched.getRight(); ++x)
        {
            const auto d = motion.at((float)x, (float)y);
            // Coming into the frame (from beyond its edge): nothing known of it.
            if ((float)x + d.x < -0.5f || (float)y + d.y < -0.5f || (float)x + d.x > (float)width - 0.5f
                || (float)y + d.y > (float)height - 0.5f)
            {
                entering[(size_t)y * (size_t)width + (size_t)x] = 1;
                continue;
            }
            const float sx = juce::jlimit(0.0f, (float)(width - 1), (float)x + d.x);
            const float sy = juce::jlimit(0.0f, (float)(height - 1), (float)y + d.y);
            const int x0 = (int)sx, y0 = (int)sy;
            const int x1 = juce::jmin(width - 1, x0 + 1), y1 = juce::jmin(height - 1, y0 + 1);
            const float fx = sx - (float)x0, fy = sy - (float)y0;
            const auto m = [&](int px, int py) { return (float)previousMatte[(size_t)py * (size_t)width + (size_t)px]; };
            const float value = (m(x0, y0) * (1 - fx) + m(x1, y0) * fx) * (1 - fy) + (m(x0, y1) * (1 - fx) + m(x1, y1) * fx) * fy;
            moved[(size_t)y * (size_t)width + (size_t)x] = value >= 127.5f ? 1 : 0;
        }
    for (size_t i = 0; i < n; ++i)
    {
        if (keep[i] != 0) moved[i] = 1;
        if (remove[i] != 0) moved[i] = 0;
    }
    auto shape = boundsOf(moved, width, height);
    if (shape.isEmpty()) return Matte(n, 0);
    // Signed distance from the moved edge (inside: positive).
    std::vector<juce::uint8> outside(n);
    for (size_t i = 0; i < n; ++i) outside[i] = moved[i] != 0 ? 0 : 1;
    const auto toOutside = distanceTo(outside, width, height);
    const auto toInside = distanceTo(moved, width, height);
    const float band = juce::jmax(6.0f, 0.03f * (float)juce::jmax(width, height));
    const float widerBand = strokes != nullptr ? band * 2.0f : band;

    // Colour models from the previous frame: the subject, and what is around it.
    std::vector<juce::uint8> subjectPick(n, 0), otherPick(n, 0);
    const auto around = before.expanded(juce::roundToInt(band * 4.0f)).getIntersection({ 0, 0, width, height });
    for (int y = around.getY(); y < around.getBottom(); ++y)
        for (int x = around.getX(); x < around.getRight(); ++x)
        {
            const size_t i = (size_t)y * (size_t)width + (size_t)x;
            (previousMatte[i] > 127 ? subjectPick : otherPick)[i] = 1;
        }
    for (size_t i = 0; i < n; ++i)
    {
        if (keep[i] == 2) subjectPick[i] = 1;
        if (remove[i] == 2) otherPick[i] = 1;
    }
    Mixture subject, other;
    auto subjectSamples = samplesOf(previous, subjectPick, reference != nullptr ? 3000 : 6000);
    if (reference != nullptr) subjectSamples.insert(subjectSamples.end(), reference->begin(), reference->end());
    subject.fit(subjectSamples, 5, 41u);
    other.fit(samplesOf(previous, otherPick, 8000), 6, 43u);
    // How well the colours told the subject from its surroundings on the
    // previous frame, near its edge: where they cannot, the moved shape decides.
    int right = 0, total = 0;
    {
        std::vector<juce::uint8> previousOutside(n);
        for (size_t i = 0; i < n; ++i) previousOutside[i] = previousMatte[i] > 127 ? 0 : 1;
        const auto inDistance = distanceTo(previousOutside, width, height);
        std::vector<juce::uint8> previousInside(n);
        for (size_t i = 0; i < n; ++i) previousInside[i] = previousMatte[i] > 127 ? 1 : 0;
        const auto outDistance = distanceTo(previousInside, width, height);
        for (int y = around.getY(); y < around.getBottom(); y += 2)
            for (int x = around.getX(); x < around.getRight(); x += 2)
            {
                const size_t i = (size_t)y * (size_t)width + (size_t)x;
                const bool inside = previousMatte[i] > 127;
                if ((inside ? inDistance[i] : outDistance[i]) > band) continue;
                const float* c = &previous.rgb[i * 3];
                right += (subject.logLikelihood(c) > other.logLikelihood(c)) == inside ? 1 : 0;
                ++total;
            }
    }
    const float accuracy = total > 0 ? (float)right / (float)total : 0.5f;
    const float colourWeight = juce::jlimit(0.15f, 1.0f, (accuracy - 0.55f) / 0.35f);

    Costs costs;
    costs.area = shape.expanded(juce::roundToInt(widerBand) + 2).getIntersection({ 0, 0, width, height });
    costs.hold.assign(n, 0);
    for (size_t i = 0; i < n; ++i) costs.hold[i] = keep[i] == 2 ? 1 : remove[i] == 2 ? 2 : 0;
    const size_t areaCount = (size_t)costs.area.getWidth() * (size_t)costs.area.getHeight();
    costs.subject.resize(areaCount);
    costs.other.resize(areaCount);
    // Each pixel leans to where the moved shape has it (a cut of like
    // pixels shrinks thin parts otherwise, frame after frame), more the
    // further from its edge.
    constexpr float tolerance = 0.5f, perPixel = 0.7f, lean = 0.6f;
    size_t k = 0;
    for (int y = costs.area.getY(); y < costs.area.getBottom(); ++y)
        for (int x = costs.area.getX(); x < costs.area.getRight(); ++x, ++k)
        {
            const size_t i = (size_t)y * (size_t)width + (size_t)x;
            const float* c = &next.rgb[i * 3];
            // > 0 inside the moved shape, < 0 outside it.
            const float signedDistance = moved[i] != 0 ? toOutside[i] : -toInside[i];
            if (entering[i] != 0 && keep[i] == 0 && remove[i] == 0)
            {
                // Just come into the frame: the colours alone decide (a little against).
                costs.subject[k] = -subject.logLikelihood(c) + lean * 0.5f;
                costs.other[k] = -other.logLikelihood(c);
                continue;
            }
            // A key's strokes correct the cut here: the spread says how far they carry.
            const float spreadBias = strokes != nullptr && signedDistance < 0.0f ? (0.5f - juce::jlimit(0.0f, 1.0f, spread)) * 3.0f : 0.0f;
            costs.subject[k] = -colourWeight * subject.logLikelihood(c) + spreadBias + perPixel * juce::jmax(0.0f, -signedDistance - tolerance)
                             * (strokes != nullptr ? std::pow(3.0f, 1.0f - 2.0f * juce::jlimit(0.0f, 1.0f, spread)) : 1.0f)
                             + (signedDistance < 0.0f ? lean : 0.0f) + (remove[i] == 1 ? rimLean : 0.0f);
            costs.other[k] = -colourWeight * other.logLikelihood(c) + perPixel * juce::jmax(0.0f, signedDistance - tolerance)
                           + (signedDistance > 0.0f ? lean : 0.0f) + (keep[i] == 1 ? rimLean : 0.0f);
        }
    // Along the edge, the local colours of the previous frame (as cut) decide
    // where they told the subject from its surroundings, the moved shape where not.
    {
        const int window = windowFor(width, height);
        const auto local = localColours(previous, previousMatte, next, moved, &motion, window, rimFor(width, height));
        addLocalCosts(costs, width, local, moved, toOutside, toInside, window);
        // The cut may follow the moved edge where the picture shows none (the
        // subject against something of its own colour), the more so where the
        // colours could not tell the two apart.
        costs.ease.assign(n, 1.0f);
        for (size_t i = 0; i < n; ++i)
        {
            if (local.weight[i] <= 0.0f) continue;
            const float d = moved[i] != 0 ? toOutside[i] : toInside[i];
            if (d > 1.5f) continue;
            const float trust = juce::jlimit(0.0f, 1.0f, (local.confidence[i] - 0.5f) / 0.3f);
            costs.ease[i] = 0.3f - 0.15f * (1.0f - trust);
        }
        if (strokes != nullptr)
        {
            size_t j = 0;
            for (int y = costs.area.getY(); y < costs.area.getBottom(); ++y)
                for (int x = costs.area.getX(); x < costs.area.getRight(); ++x, ++j)
                {
                    const size_t i = (size_t)y * (size_t)width + (size_t)x;
                    if (remove[i] == 1) costs.subject[j] += rimLean;
                    if (keep[i] == 1) costs.other[j] += rimLean;
                }
        }
    }
    auto matte = graphCut(next, costs);
    tidy(matte, width, height, moved, strokes != nullptr ? &remove : nullptr, &moved);
    // A frame's cut far from where the subject was carried to (half of it or
    // less in common), without strokes to say so, is a mistake of this frame
    // (a flash, a blur, the colours giving way), not the subject changing: the
    // moved shape stands, rather than a flicker of something else for a frame
    // that the next ones would follow. (What came in from the frame's edge is the cut's.)
    if (strokes == nullptr)
    {
        size_t both = 0, either = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (entering[i] != 0) continue;
            const bool a = matte[i] > 127, b = moved[i] != 0;
            both += a && b ? 1 : 0;
            either += a || b ? 1 : 0;
        }
        if (either > 0 && (double)both / (double)either < 0.5)
            for (size_t i = 0; i < n; ++i)
                if (entering[i] == 0) matte[i] = moved[i] != 0 ? 255 : 0;
    }
    return matte;
}

// --- The model's cut ------------------------------------------------------------------------------------------

juce::Point<int> readSizeFor(const Grid& grid, bool model)
{
    // (The model squeezes the frame to 512 square: read finer than the grid,
    // so that the way across the frame that the grid has fewer of is not blurred.)
    return model ? juce::Point<int>(grid.width * 2, grid.height * 2) : juce::Point<int>(grid.width, grid.height);
}

struct ModelFrame
{
    Model::Features features;
};

std::shared_ptr<const ModelFrame> encodeForModel(const juce::Image& frame)
{
    auto encoded = std::make_shared<ModelFrame>();
    if (!Model::encode(frame, encoded->features)) return nullptr;
    return encoded;
}

Matte modelCut(const ModelFrame& frame, const Picture& picture, const std::vector<Stroke>& strokes, const Matte* arrived, float spread)
{
    const int width = picture.width, height = picture.height;
    const size_t n = (size_t)width * (size_t)height;
    // What arrived, as logits on the grid (sure either side of its edge).
    std::vector<float> arrivedGrid;
    if (arrived != nullptr && arrived->size() == n && std::any_of(arrived->begin(), arrived->end(), [](juce::uint8 v) { return v > 127; }))
    {
        arrivedGrid.resize(n);
        for (size_t i = 0; i < n; ++i) arrivedGrid[i] = ((float)(*arrived)[i] / 255.0f - 0.5f) * 16.0f + thresholdFor(spread);
    }
    const auto answer = paintedCut(frame.features, nullptr, arrivedGrid.empty() ? nullptr : &arrivedGrid, nullptr, 1.0f, strokes, width, height, spread);
    std::vector<juce::uint8> keep, remove;
    rasterise(strokes, width, height, keep, remove);
    if (!answer.ok)
    {
        // (Only strokes saying what is not the subject, and nothing arrived: nothing.)
        Matte matte(n, 0);
        if (arrived != nullptr && arrived->size() == n)
            for (size_t i = 0; i < n; ++i) matte[i] = remove[i] != 0 ? 0 : (*arrived)[i];
        return matte;
    }
    return settle(picture, answer.grid, thresholdFor(spread), &keep, &remove);
}

// --- The tracker ---------------------------------------------------------------------------------------------

// A stretch's frames, compressed, and its cache file: "RTO2", the grid's
// width and height, then each frame (its size, its runs, and what the model
// kept of it: a count of floats, then them), appended as cut.
struct Tracker::SpanData
{
    juce::File file;
    int width = 0, height = 0;
    std::mutex lock;                             // frames, extras, out
    std::vector<std::vector<juce::uint8>> frames;
    std::vector<std::vector<float>> extras;      // The model's record of each frame (or empty).
    std::unique_ptr<juce::FileOutputStream> out;
    std::mutex work;                             // One job cuts it at a time.

    std::vector<float> extra(int index)
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (index < 0 || index >= (int)extras.size()) return {};
        return extras[(size_t)index];
    }

    int count()
    {
        const std::lock_guard<std::mutex> guard(lock);
        return (int)frames.size();
    }

    std::shared_ptr<const Matte> frame(int index)
    {
        std::vector<juce::uint8> runs;
        {
            const std::lock_guard<std::mutex> guard(lock);
            if (index < 0 || index >= (int)frames.size()) return nullptr;
            runs = frames[(size_t)index];
        }
        return decompress(runs, (size_t)width * (size_t)height);
    }

    void load()
    {
        if (!file.existsAsFile()) return;
        juce::FileInputStream in(file);
        char magic[4] {};
        bool good = in.openedOk() && in.read(magic, 4) == 4 && std::equal(magic, magic + 4, fileMagic)
                 && in.readInt() == width && in.readInt() == height;
        while (good && !in.isExhausted())
        {
            const int size = in.readInt();
            if (size <= 0 || size > width * height * 2 + 16) { good = false; break; }
            std::vector<juce::uint8> runs((size_t)size);
            if (in.read(runs.data(), size) != size) { good = false; break; }
            const int count = in.readInt();
            if (count < 0 || count > 4096 || in.getNumBytesRemaining() < (juce::int64)count * 4) { good = false; break; }
            std::vector<float> extra((size_t)count);
            for (auto& value : extra) value = in.readFloat();
            frames.push_back(std::move(runs));
            extras.push_back(std::move(extra));
        }
        if (!good)
        {
            // Damaged (cut short): what was read is kept, written out again.
            file.deleteFile();
            auto kept = std::move(frames);
            auto keptExtras = std::move(extras);
            frames.clear();
            extras.clear();
            for (size_t i = 0; i < kept.size(); ++i) appendRuns(std::move(kept[i]), std::move(keptExtras[i]));
        }
    }

    void append(const Matte& matte, std::vector<float> extra = {}) { appendRuns(compress(matte), std::move(extra)); }

private:
    void appendRuns(std::vector<juce::uint8> runs, std::vector<float> extra)
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (out == nullptr)
        {
            file.getParentDirectory().createDirectory();
            const bool fresh = !file.existsAsFile() || file.getSize() == 0;
            out = std::make_unique<juce::FileOutputStream>(file);
            if (!out->openedOk()) out.reset();
            else if (fresh)
            {
                out->write(fileMagic, 4);
                out->writeInt(width);
                out->writeInt(height);
            }
        }
        if (out != nullptr)
        {
            out->writeInt((int)runs.size());
            out->write(runs.data(), runs.size());
            out->writeInt((int)extra.size());
            for (const auto value : extra) out->writeFloat(value);
            out->flush();
        }
        frames.push_back(std::move(runs));
        extras.push_back(std::move(extra));
    }
};

struct Tracker::Job
{
    std::shared_ptr<const Plan> plan;
    std::atomic<bool> cancelled { false };
    std::atomic<int> running { 0 };
    std::atomic<bool> backQueued { false };
};

Tracker::Tracker() = default;

Tracker::~Tracker()
{
    {
        const std::lock_guard<std::mutex> guard(jobsLock);
        for (auto& [owner, job] : jobs) job->cancelled = true;
    }
    pool.removeAllJobs(true, 20000);
}

void Tracker::setCacheFolderForTesting(const juce::File& folder) { testingFolder() = folder; }

juce::File Tracker::cacheFolder()
{
    if (testingFolder() != juce::File()) return testingFolder();
#if JUCE_MAC
    const auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Caches");
#elif JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation(juce::File::windowsLocalAppData);
#else
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
#endif
    return base.getChildFile("Hainstorm").getChildFile(Edition::productName).getChildFile("Roto");
}

std::shared_ptr<Tracker::SpanData> Tracker::spanData(juce::uint64 hash, const Grid& grid)
{
    const std::lock_guard<std::mutex> guard(spansLock);
    auto& data = spans[hash];
    if (data == nullptr)
    {
        data = std::make_shared<SpanData>();
        data->width = grid.width;
        data->height = grid.height;
        data->file = cacheFolder().getChildFile(juce::String::toHexString((juce::int64)hash) + ".roto");
        data->load();
    }
    return data;
}

std::shared_ptr<const Matte> Tracker::matte(const Plan& plan, juce::int64 frame)
{
    frame = juce::jlimit(plan.firstFrame, plan.lastFrame, frame);
    const int index = plan.spanOf(frame);
    if (index < 0) return nullptr;
    const auto& span = plan.spans[(size_t)index];
    return spanData(span.hash, plan.grid)->frame((int)((frame - span.start) * span.direction));
}

std::vector<float> Tracker::record(const Plan& plan, juce::int64 frame)
{
    if (frame < plan.firstFrame || frame > plan.lastFrame) return {};
    const int index = plan.spanOf(frame);
    if (index < 0) return {};
    const auto& span = plan.spans[(size_t)index];
    return spanData(span.hash, plan.grid)->extra((int)((frame - span.start) * span.direction));
}

float Tracker::progress(const Plan& plan)
{
    juce::int64 done = 0, total = 0;
    for (const auto& span : plan.spans)
    {
        if (span.length <= 0) continue;
        total += span.length;
        done += juce::jmin<juce::int64>(span.length, spanData(span.hash, plan.grid)->count());
    }
    return total > 0 ? (float)((double)done / (double)total) : 1.0f;
}

void Tracker::track(const std::shared_ptr<const Plan>& plan, const juce::String& owner)
{
    if (plan == nullptr) { stop(owner); return; }
    std::shared_ptr<Job> job;
    {
        const std::lock_guard<std::mutex> guard(jobsLock);
        if (auto found = jobs.find(owner); found != jobs.end())
        {
            if (found->second->plan->id == plan->id && !found->second->cancelled) return;
            found->second->cancelled = true;
        }
        job = std::make_shared<Job>();
        job->plan = plan;
        jobs[owner] = job;
    }
    if (progress(*plan) >= 1.0f) return;
    job->running = 1;
    pool.addJob([this, job] { run(job, true); });
}

void Tracker::stop(const juce::String& owner)
{
    const std::lock_guard<std::mutex> guard(jobsLock);
    if (auto found = jobs.find(owner); found != jobs.end())
    {
        found->second->cancelled = true;
        jobs.erase(found);
    }
}

bool Tracker::isTracking(const juce::String& owner) const
{
    const std::lock_guard<std::mutex> guard(jobsLock);
    const auto found = jobs.find(owner);
    return found != jobs.end() && found->second->running.load() > 0;
}

bool Tracker::isTracking(const Plan& plan) const
{
    const std::lock_guard<std::mutex> guard(jobsLock);
    for (const auto& [owner, job] : jobs)
        if (job->plan->id == plan.id && !job->cancelled.load() && job->running.load() > 0) return true;
    return false;
}

bool Tracker::isBusy() const
{
    const std::lock_guard<std::mutex> guard(jobsLock);
    for (const auto& [owner, job] : jobs)
        if (job->running.load() > 0) return true;
    return false;
}

void Tracker::waitUntilIdle(int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32)timeoutMs;
    while (isBusy() && juce::Time::getMillisecondCounter() < until)
    {
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
            && juce::MessageManager::getInstance()->isThisTheMessageThread())
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        else
            juce::Thread::sleep(10);
    }
}

void Tracker::run(const std::shared_ptr<Job>& job, bool forward)
{
    const auto& plan = *job->plan;
    const auto& grid = plan.grid;
    struct Done
    {
        Tracker& tracker;
        Job& job;
        ~Done()
        {
            --job.running;
            ++tracker.version;
            tracker.sendChangeMessage();
        }
    } done { *this, *job };

    juce::String error;
    auto reader = VideoReader::open(plan.media, error);
    if (reader == nullptr) return;
    if (plan.model)
    {
        runModel(job, forward, *reader);
        return;
    }
    reader->setMaximumSize(grid.width, grid.height);
    // Frames read forward one by one; read backward in runs, each read
    // forward from a little before (a seek a run, not a frame).
    std::map<juce::int64, Picture> cached;
    const auto read = [&](juce::int64 frame, int direction)
    {
        if (const auto found = cached.find(frame); found != cached.end()) return found->second;
        juce::Image image;
        if (direction > 0)
        {
            cached.clear();
            reader->readFrame(readTime(frame, grid.fps), image);
            auto picture = Picture::fromImage(image, grid.width, grid.height);
            picture.time = reader->getFrameTime();
            return picture;
        }
        cached.clear();
        const auto from = juce::jmax(plan.firstFrame, frame - 15);
        for (auto f = from; f <= frame; ++f)
        {
            reader->readFrame(readTime(f, grid.fps), image);
            cached[f] = Picture::fromImage(image, grid.width, grid.height);
            cached[f].time = reader->getFrameTime();
        }
        return cached[frame];
    };
    const auto queueBack = [&]
    {
        if (job->backQueued.exchange(true)) return;
        ++job->running;
        auto shared = job;
        pool.addJob([this, shared] { run(shared, false); });
    };
    const auto cut = [&](const Span& span)
    {
        auto data = spanData(span.hash, grid);
        const std::lock_guard<std::mutex> working(data->work);
        int have = data->count();
        if (have >= span.length) return true;
        Picture previous;
        Matte previousMatte;
        std::vector<float> reference;
        if (have == 0)
        {
            auto picture = read(span.start, span.direction);
            Matte matte;
            if (span.key >= 0 && plan.keys[(size_t)span.key].cut != nullptr)
                matte = *plan.keys[(size_t)span.key].cut; // As it was shown when painted.
            else if (span.fromBase)
                matte = cutFromStrokes(picture, plan.keys[(size_t)span.key].strokes, 3, plan.spread);
            else
            {
                const auto before = span.start - span.direction;
                const auto beforeMatte = this->matte(plan, before);
                if (beforeMatte == nullptr) return false;
                const auto beforePicture = read(before, span.direction);
                matte = cutFromPrevious(beforePicture, *beforeMatte, picture,
                                        span.key >= 0 ? &plan.keys[(size_t)span.key].strokes : nullptr, nullptr, plan.spread);
            }
            data->append(matte);
            ++version;
            sendChangeMessage();
            reference = subjectColours(picture, matte);
            previous = std::move(picture);
            previousMatte = std::move(matte);
            have = 1;
        }
        else
        {
            reference = subjectColours(read(span.start, span.direction), *data->frame(0));
            previousMatte = *data->frame(have - 1);
            previous = read(span.start + (have - 1) * span.direction, span.direction);
        }
        if (span.fromBase) queueBack();
        for (juce::int64 i = have; i < span.length; ++i)
        {
            if (job->cancelled) return false;
            const auto frame = span.start + i * span.direction;
            auto picture = read(frame, span.direction);
            // The same frame of the file as the slot before (a held drawing,
            // a slot within one frame): the same cut.
            if (picture.time >= 0.0 && std::abs(picture.time - previous.time) < 1.0e-6)
            {
                data->append(previousMatte);
                ++version;
                sendChangeMessage();
                continue;
            }
            auto matte = cutFromPrevious(previous, previousMatte, picture, nullptr, &reference);
            data->append(matte);
            ++version;
            sendChangeMessage();
            previous = std::move(picture);
            previousMatte = std::move(matte);
        }
        return true;
    };
    for (const auto& span : plan.spans)
    {
        if (job->cancelled) return;
        if ((span.direction > 0) != forward || span.length <= 0) continue;
        if (!cut(span)) return;
        if (span.fromBase) queueBack();
    }
}

// --- Tracking with the model -----------------------------------------------------------------------------------

namespace
{
// What the model remembers of a frame it cut.
struct Recall
{
    juce::int64 frame = 0;
    std::vector<float> memory; // (Kept for the latest few only.)
    std::vector<float> pointer;
    float score = 0.0f;
};

// A frame's record in the cache: its object score, how it was cut (0: by
// the model; 1: the slot before's frame held; 2: between the model's
// frames, by motion and colours), then its object pointer.
constexpr size_t recordSize = 2 + (size_t)Model::channels;
constexpr float heldFrame = 1.0f, betweenFrame = 2.0f;

std::vector<float> makeRecord(float score, float how, const std::vector<float>& pointer)
{
    std::vector<float> record { score, how };
    record.insert(record.end(), pointer.begin(), pointer.end());
    record.resize(recordSize, 0.0f);
    return record;
}
}

// As SAM 2's video predictor tracks: the frame painted first (the base) is
// cut from its strokes alone; each frame after is found by what is
// remembered (the painted frames, and the six frames cut just before it,
// their memories and object pointers, with those of the fifteen before);
// a later painted frame is found so, then corrected by its strokes, and
// remembered as painted. Frames held (the slot before's frame again) share
// its cut and are not remembered twice. Each way from the base is a chain of
// its own (the backward one remembers the base, not the frames after it).
// The model runs on some fifteen of the file's frames a second (SAM 2 learnt
// from videos annotated six times a second): the frames between are carried
// on from the one before by motion and colours (cutFromPrevious), as the
// tracking without the model does, at a fraction of the cost.
void Tracker::runModel(const std::shared_ptr<Job>& job, bool forward, VideoReader& reader)
{
    const auto& plan = *job->plan;
    const auto& grid = plan.grid;
    const int width = grid.width, height = grid.height, direction = forward ? 1 : -1;
    const size_t n = (size_t)width * (size_t)height;
    const auto size = readSizeFor(grid, true);
    reader.setMaximumSize(size.x, size.y);
    if (!Model::available()) return;
    const float threshold = thresholdFor(plan.spread);
    const auto baseFrame = plan.keyFrames[(size_t)plan.base];
    // The file's frames to a slot; pointers' distances are counted in them (at most 15 of them: 1).
    const double perSlot = plan.fileFps / grid.fps;
    const float farthest = (float)juce::jmax(1, juce::jmin(Model::pointerFrames, (int)std::ceil((double)plan.frameCount() * perSlot)) - 1);
    const auto isKey = [&](juce::int64 frame) { return std::find(plan.keyFrames.begin(), plan.keyFrames.end(), frame) != plan.keyFrames.end(); };
    // The model on every this many of the file's frames.
    const int modelEvery = juce::jmax(1, juce::roundToInt(plan.fileFps / 15.0));

    struct Frame
    {
        juce::Image image;
        Picture picture;
    };
    std::map<juce::int64, Frame> cached;
    const auto load = [&](juce::int64 frame)
    {
        Frame f;
        reader.readFrame(readTime(frame, grid.fps), f.image);
        f.picture = Picture::fromImage(f.image, width, height);
        f.picture.time = reader.getFrameTime();
        return f;
    };
    // Forward one by one; backward in runs read forward from a little before.
    const auto read = [&](juce::int64 frame, int towards) -> Frame
    {
        if (const auto found = cached.find(frame); found != cached.end()) return found->second;
        cached.clear();
        if (towards > 0) return load(frame);
        for (auto f = juce::jmax(plan.firstFrame, frame - 7); f <= frame; ++f) cached[f] = load(f);
        return cached[frame];
    };

    std::vector<Recall> painted; // In the order reached.
    std::deque<Recall> recent;   // Cut since (not painted, not held), the newest last.
    auto reached = std::numeric_limits<juce::int64>::min();
    const auto forget = [&]
    {
        painted.clear();
        recent.clear();
        reached = std::numeric_limits<juce::int64>::min();
    };
    const auto remembered = [&](Recall recall)
    {
        recent.push_back(std::move(recall));
        if (recent.size() >= (size_t)Model::memoryFrames) recent[recent.size() - (size_t)Model::memoryFrames].memory.clear();
        while (recent.size() > (size_t)Model::pointerFrames - 1) recent.pop_front();
    };
    // The frame's features with what is remembered.
    const auto recall = [&](const Model::Features& features, juce::int64 frame, std::vector<float>& out)
    {
        std::vector<const Recall*> near;
        for (const auto& p : painted) near.push_back(&p);
        std::stable_sort(near.begin(), near.end(), [frame](const Recall* a, const Recall* b) { return std::abs(a->frame - frame) < std::abs(b->frame - frame); });
        if (near.size() > 8) near.resize(8);
        std::vector<Model::Recalled> memories;
        std::vector<Model::Pointer> pointers;
        for (const auto* p : near)
        {
            memories.push_back({ &p->memory, Model::memoryFrames - 1 });
            const float apart = (float)juce::jmax(1.0, std::round(std::abs((double)(p->frame - frame)) * perSlot));
            pointers.push_back({ &p->pointer, apart / farthest });
        }
        int t = 0;
        for (auto it = recent.rbegin(); it != recent.rend(); ++it, ++t)
        {
            if (t < Model::memoryFrames - 1 && !it->memory.empty()) memories.push_back({ &it->memory, t });
            if (t < Model::pointerFrames - 1) pointers.push_back({ &it->pointer, (float)(t + 1) / farthest });
        }
        return Model::condition(features, memories, pointers, out);
    };
    // A frame followed (not painted).
    const auto follow = [&](const Frame& f, juce::int64 frame, Matte& matte, std::vector<float>& record)
    {
        Model::Features features;
        std::vector<float> conditioned;
        Model::Decoded decoded;
        if (!Model::encode(f.image, features) || !recall(features, frame, conditioned)
            || !Model::decode(conditioned, true, features, {}, {}, nullptr, decoded))
            return false;
        const auto k = (size_t)ownChoice(decoded, true);
        auto logits = decoded.masks[k];
        const bool there = decoded.objectScore > 0.0f;
        if (!there) std::fill(logits.begin(), logits.end(), -1024.0f);
        Recall memory;
        memory.frame = frame;
        memory.pointer = decoded.pointers[k];
        memory.score = decoded.objectScore;
        if (!Model::remember(features, logits, false, decoded.objectScore, memory.memory)) return false;
        record = makeRecord(decoded.objectScore, 0.0f, memory.pointer);
        remembered(std::move(memory));
        matte = there ? settle(f.picture, logitsOnGrid(logits, width, height), threshold, nullptr, nullptr) : Matte(n, 0);
        reached = frame;
        return true;
    };
    // A painted frame.
    // (`given`: the frame's cut kept from when it was painted, used as it is.)
    const auto paint = [&](const Frame& f, juce::int64 frame, const std::vector<Stroke>& strokes, const Matte* given, Matte& matte,
                           std::vector<float>& record)
    {
        Model::Features features;
        if (!Model::encode(f.image, features)) return false;
        PaintedCut cut;
        if (painted.empty())
            cut = paintedCut(features, nullptr, nullptr, nullptr, 0.0f, strokes, width, height, plan.spread);
        else
        {
            // Found as any frame is, then the strokes edit that (if anything
            // arrived: the subject lost on the way here, they say what it is).
            std::vector<float> conditioned;
            Model::Decoded tracked;
            if (!recall(features, frame, conditioned) || !Model::decode(conditioned, true, features, {}, {}, nullptr, tracked)) return false;
            const auto k = (size_t)ownChoice(tracked, true);
            const auto& arrived = tracked.masks[k];
            const bool somethingArrived = tracked.objectScore > 0.0f
                                       && std::any_of(arrived.begin(), arrived.end(), [](float v) { return v > 0.0f; });
            const auto arrivedGrid = logitsOnGrid(arrived, width, height);
            cut = paintedCut(features, &conditioned, somethingArrived ? &arrivedGrid : nullptr, &tracked.pointers[k], tracked.objectScore,
                             strokes, width, height, plan.spread);
            if (!cut.ok)
            {
                cut.grid = arrivedGrid;
                cut.pointer = tracked.pointers[k];
                cut.objectScore = tracked.objectScore;
                cut.ok = true;
            }
        }
        if (!cut.ok && given == nullptr) return false;
        if (given != nullptr)
            matte = *given;
        else
        {
            std::vector<juce::uint8> keep, remove;
            rasterise(strokes, width, height, keep, remove);
            matte = settle(f.picture, cut.grid, threshold, &keep, &remove);
        }
        Recall memory;
        memory.frame = frame;
        memory.pointer = cut.pointer;
        memory.score = cut.objectScore;
        // Remembered as cut (pieces and edits too); painted: the subject is there, whatever the model thought.
        if (memory.pointer.size() != (size_t)Model::channels) memory.pointer.assign((size_t)Model::channels, 0.0f);
        if (!Model::remember(features, logitsFromMatte(matte, width, height), true, juce::jmax(0.5f, cut.objectScore), memory.memory)) return false;
        record = makeRecord(cut.objectScore, 0.0f, memory.pointer);
        painted.push_back(std::move(memory));
        reached = frame;
        return true;
    };
    // What is remembered at `frame`, worked out again from the frames cut
    // (their cache): the painted frames from the base to it, and the frames
    // cut just before it (their memories from their cuts, their pointers as kept).
    const auto rebuild = [&](juce::int64 frame)
    {
        forget();
        std::vector<juce::int64> keys;
        for (const auto k : plan.keyFrames)
            if ((k - baseFrame) * direction >= 0 && (frame - k) * direction >= 0) keys.push_back(k);
        std::sort(keys.begin(), keys.end(), [&](juce::int64 a, juce::int64 b) { return (a - b) * direction < 0; });
        for (const auto k : keys)
        {
            const auto matte = this->matte(plan, k);
            const auto kept = record(plan, k);
            Model::Features features;
            if (matte == nullptr || kept.size() != recordSize || !Model::encode(read(k, 1).image, features)) return false;
            Recall memory;
            memory.frame = k;
            memory.score = kept[0];
            memory.pointer.assign(kept.begin() + 2, kept.end());
            if (!Model::remember(features, logitsFromMatte(*matte, width, height), true, juce::jmax(0.5f, memory.score), memory.memory)) return false;
            painted.push_back(std::move(memory));
        }
        std::vector<juce::int64> before; // Newest first.
        for (auto f = frame; (f - baseFrame) * direction > 0 && before.size() < (size_t)Model::pointerFrames - 1; f -= direction)
        {
            if (isKey(f)) continue;
            const auto kept = record(plan, f);
            if (kept.size() != recordSize) return false;
            if (kept[1] < 0.5f) before.push_back(f);
        }
        for (size_t j = before.size(); j-- > 0;)
        {
            const auto f = before[j];
            const auto kept = record(plan, f);
            Recall memory;
            memory.frame = f;
            memory.score = kept[0];
            memory.pointer.assign(kept.begin() + 2, kept.end());
            if (j < (size_t)Model::memoryFrames - 1)
            {
                const auto matte = this->matte(plan, f);
                Model::Features features;
                if (matte == nullptr || !Model::encode(read(f, 1).image, features)) return false;
                const auto logits = memory.score > 0.0f ? logitsFromMatte(*matte, width, height)
                                                        : Model::Logits((size_t)Model::maskSide * Model::maskSide, -1024.0f);
                if (!Model::remember(features, logits, false, memory.score, memory.memory)) return false;
            }
            recent.push_back(std::move(memory));
        }
        reached = frame;
        return true;
    };

    const auto queueBack = [&]
    {
        if (job->backQueued.exchange(true)) return;
        ++job->running;
        auto shared = job;
        pool.addJob([this, shared] { run(shared, false); });
    };
    const auto cut = [&](const Span& span)
    {
        auto data = spanData(span.hash, grid);
        const std::lock_guard<std::mutex> working(data->work);
        const int have = data->count();
        if (have >= span.length)
        {
            forget(); // (Not carried on from here: the next stretch works it out again.)
            return true;
        }
        const auto resumeAt = span.start + (juce::int64)(have - 1) * span.direction;
        const bool fresh = have == 0 && span.fromBase;
        Matte previousMatte;
        std::vector<float> previousRecord;
        Picture previousPicture;
        double previousTime = -1.0;
        // Frames since the model's last (and that frame and its cut, the colours the frames between keep to).
        int sinceModel = 0;
        std::vector<float> modelColours;
        if (fresh)
            forget();
        else
        {
            if (reached != resumeAt && !rebuild(resumeAt)) return false;
            if (const auto m = this->matte(plan, resumeAt)) previousMatte = *m;
            previousRecord = record(plan, resumeAt);
            previousPicture = read(resumeAt, span.direction).picture;
            previousTime = previousPicture.time;
            for (auto f = resumeAt; sinceModel < modelEvery; f -= span.direction)
            {
                const auto kept = record(plan, f);
                if (kept.size() != recordSize || kept[1] == 0.0f) break;
                sinceModel += kept[1] == betweenFrame ? 1 : 0;
            }
            if (previousMatte.size() == n) modelColours = subjectColours(previousPicture, previousMatte);
        }
        for (juce::int64 i = have; i < span.length; ++i)
        {
            if (job->cancelled) return false;
            const auto frame = span.start + i * span.direction;
            const auto f = read(frame, span.direction);
            Matte matte;
            std::vector<float> kept;
            if (i == 0 && span.key >= 0)
            {
                if (!paint(f, frame, plan.keys[(size_t)span.key].strokes, plan.keys[(size_t)span.key].cut.get(), matte, kept)) return false;
            }
            else if (previousTime >= 0.0 && f.picture.time >= 0.0 && std::abs(f.picture.time - previousTime) < 1.0e-6
                     && previousRecord.size() == recordSize && previousMatte.size() == n)
            {
                // The same frame of the file as the slot before: the same cut.
                matte = previousMatte;
                kept = previousRecord;
                if (kept[1] == 0.0f) kept[1] = heldFrame;
                reached = frame;
            }
            else if (sinceModel + 1 < modelEvery && previousMatte.size() == n && previousRecord.size() == recordSize)
            {
                // Between the model's frames: carried on from the frame before.
                matte = previousRecord[0] > 0.0f ? cutFromPrevious(previousPicture, previousMatte, f.picture, nullptr,
                                                                  modelColours.empty() ? nullptr : &modelColours, plan.spread)
                                                 : Matte(n, 0);
                kept = previousRecord;
                kept[1] = betweenFrame;
                ++sinceModel;
                reached = frame;
            }
            else
            {
                if (!follow(f, frame, matte, kept)) return false;
                sinceModel = 0;
                modelColours = subjectColours(f.picture, matte);
            }
            if (i == 0 && span.key >= 0)
            {
                sinceModel = 0;
                modelColours = subjectColours(f.picture, matte);
            }
            data->append(matte, kept);
            ++version;
            sendChangeMessage();
            previousMatte = std::move(matte);
            previousRecord = std::move(kept);
            previousPicture = f.picture;
            previousTime = f.picture.time;
            if (span.fromBase && i == 0) queueBack();
        }
        return true;
    };
    for (const auto& span : plan.spans)
    {
        if (job->cancelled) return;
        if ((span.direction > 0) != forward || span.length <= 0) continue;
        if (!cut(span)) return;
        if (span.fromBase) queueBack();
    }
}
}
