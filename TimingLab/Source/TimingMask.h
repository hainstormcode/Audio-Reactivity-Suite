#pragma once

#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <cmath>
#include <vector>

// A rotoscoped outline of a subject on a video clip (Masking): a closed
// shape drawn at a few moments (keys); between two keys each point of it
// moves in a straight line. Times are seconds into the media file, and
// points are shares (0..1) of the upright frame, so a mask stays on its
// subject wherever the clip is moved or placed.
struct MaskKey
{
    double time = 0.0;
    std::vector<juce::Point<float>> points;
    bool operator==(const MaskKey& other) const { return time == other.time && points == other.points; }
};

struct Mask
{
    std::vector<MaskKey> keys; // In time order.
    float feather = 0.006f;    // The soft edge, as a share of the frame's height.
    float expand = 0.0f;       // Grows the outline (shrinks it below 0), as a share of the height.
    bool invert = false;       // Keep what is outside instead.
    bool smooth = true;        // Curves through the points (else straight lines between them).

    bool empty() const
    {
        return std::none_of(keys.begin(), keys.end(), [](const MaskKey& key) { return key.points.size() >= 3; });
    }
    bool operator==(const Mask& other) const
    {
        return keys == other.keys && feather == other.feather && expand == other.expand && invert == other.invert
            && smooth == other.smooth;
    }

    // Sets the outline at `time`, replacing a key within a hundredth of a
    // second of it.
    void setKey(double time, std::vector<juce::Point<float>> points)
    {
        for (auto& key : keys)
            if (std::abs(key.time - time) < 0.01)
            {
                key.points = std::move(points);
                return;
            }
        keys.push_back({ time, std::move(points) });
        std::sort(keys.begin(), keys.end(), [](const MaskKey& a, const MaskKey& b) { return a.time < b.time; });
    }

    // The outline at `time`: a key's own outline at it, held before the
    // first and after the last, moved point by point in between.
    std::vector<juce::Point<float>> outlineAt(double time) const
    {
        std::vector<const MaskKey*> usable;
        for (const auto& key : keys)
            if (key.points.size() >= 3) usable.push_back(&key);
        if (usable.empty()) return {};
        if (time <= usable.front()->time) return usable.front()->points;
        if (time >= usable.back()->time) return usable.back()->points;
        for (size_t i = 1; i < usable.size(); ++i)
            if (time < usable[i]->time)
            {
                const auto& a = *usable[i - 1];
                const auto& b = *usable[i];
                const float t = (float)((time - a.time) / juce::jmax(1.0e-9, b.time - a.time));
                auto from = a.points, to = b.points;
                if (from.size() != to.size())
                {
                    // Outlines with different numbers of points: both resampled
                    // evenly along their length to the larger number.
                    const size_t count = juce::jmax(from.size(), to.size());
                    from = resample(from, count);
                    to = resample(to, count);
                }
                std::vector<juce::Point<float>> result(from.size());
                for (size_t k = 0; k < from.size(); ++k) result[k] = from[k] + (to[k] - from[k]) * t;
                return result;
            }
        return usable.back()->points;
    }

    // `points` spread evenly along the closed outline they make, `count` of them.
    static std::vector<juce::Point<float>> resample(const std::vector<juce::Point<float>>& points, size_t count)
    {
        if (points.size() < 2 || count < 2) return points;
        std::vector<float> lengths { 0.0f };
        for (size_t i = 0; i < points.size(); ++i)
            lengths.push_back(lengths.back() + points[i].getDistanceFrom(points[(i + 1) % points.size()]));
        const float total = lengths.back();
        if (total <= 1.0e-9f) return std::vector<juce::Point<float>>(count, points.front());
        std::vector<juce::Point<float>> result;
        size_t segment = 0;
        for (size_t k = 0; k < count; ++k)
        {
            const float at = total * (float)k / (float)count;
            while (segment + 1 < lengths.size() - 1 && lengths[segment + 1] < at) ++segment;
            const float span = juce::jmax(1.0e-9f, lengths[segment + 1] - lengths[segment]);
            const float f = juce::jlimit(0.0f, 1.0f, (at - lengths[segment]) / span);
            const auto& a = points[segment];
            const auto& b = points[(segment + 1) % points.size()];
            result.push_back(a + (b - a) * f);
        }
        return result;
    }

    // For the project file: "x,y x,y ...".
    static juce::String pointsToString(const std::vector<juce::Point<float>>& points)
    {
        juce::StringArray parts;
        for (const auto& point : points)
            parts.add(juce::String(point.x, 5) + "," + juce::String(point.y, 5));
        return parts.joinIntoString(" ");
    }

    static std::vector<juce::Point<float>> pointsFromString(const juce::String& text)
    {
        std::vector<juce::Point<float>> points;
        for (const auto& pair : juce::StringArray::fromTokens(text, " ", ""))
        {
            const auto x = pair.upToFirstOccurrenceOf(",", false, false).getFloatValue();
            const auto y = pair.fromFirstOccurrenceOf(",", false, false).getFloatValue();
            if (pair.contains(",") && std::isfinite(x) && std::isfinite(y))
                points.push_back({ juce::jlimit(-1.0f, 2.0f, x), juce::jlimit(-1.0f, 2.0f, y) });
        }
        return points;
    }
};

// The outline as a path `width` x `height` pixels big: curved through its
// points (a Catmull-Rom spline, as cubic Beziers) when `smooth`.
inline juce::Path maskPath(const std::vector<juce::Point<float>>& points, float width, float height, bool smooth)
{
    juce::Path path;
    if (points.size() < 3) return path;
    const auto at = [&](size_t i)
    {
        const auto& p = points[i % points.size()];
        return juce::Point<float>(p.x * width, p.y * height);
    };
    path.startNewSubPath(at(0));
    const size_t n = points.size();
    for (size_t i = 0; i < n; ++i)
    {
        const auto p1 = at(i + 1);
        if (!smooth)
        {
            path.lineTo(p1);
            continue;
        }
        const auto p0 = at(i), previous = at(i + n - 1), next = at(i + 2);
        const auto c1 = p0 + (p1 - previous) / 6.0f;
        const auto c2 = p1 - (next - p0) / 6.0f;
        path.cubicTo(c1, c2, p1);
    }
    path.closeSubPath();
    return path;
}
