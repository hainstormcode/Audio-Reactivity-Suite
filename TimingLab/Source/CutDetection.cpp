#include "CutDetection.h"
#include "VideoDecoder.h"
#include <algorithm>
#include <cmath>

namespace CutDetection
{
Signature signatureOf(const uint8_t* bgra, int width, int height, size_t stride)
{
    Signature signature;
    if (bgra == nullptr || width <= 0 || height <= 0) return signature;
    constexpr int cellsCount = Signature::gridWidth * Signature::gridHeight;
    std::array<int, cellsCount> counts {};
    std::array<float, cellsCount> reds {}, greens {}, blues {};
    for (int y = 0; y < height; ++y)
    {
        const auto* row = bgra + (size_t)y * stride;
        const int gy = juce::jmin(Signature::gridHeight - 1, y * Signature::gridHeight / height);
        for (int x = 0; x < width; ++x)
        {
            const int gx = juce::jmin(Signature::gridWidth - 1, x * Signature::gridWidth / width);
            const auto cell = (size_t)(gy * Signature::gridWidth + gx);
            blues[cell] += row[x * 4] / 255.0f;
            greens[cell] += row[x * 4 + 1] / 255.0f;
            reds[cell] += row[x * 4 + 2] / 255.0f;
            ++counts[cell];
        }
    }
    // Each cell's colour, and the histogram of those colours: four levels a
    // channel (64 colours), each cell shared between the levels either side
    // of its own, so a small change of colour moves a little weight across
    // rather than all of it.
    float total = 0.0f;
    for (size_t cell = 0; cell < (size_t)cellsCount; ++cell)
    {
        if (counts[cell] == 0) continue;
        const float r = reds[cell] / (float)counts[cell], g = greens[cell] / (float)counts[cell], b = blues[cell] / (float)counts[cell];
        signature.brightness[cell] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        int low[3];
        float upper[3];
        const float channels[3] { r, g, b };
        for (int k = 0; k < 3; ++k)
        {
            const float position = juce::jlimit(0.0f, 3.0f, channels[k] * 4.0f - 0.5f);
            low[k] = juce::jmin(2, (int)position);
            upper[k] = position - (float)low[k];
        }
        for (int corner = 0; corner < 8; ++corner)
        {
            float weight = 1.0f;
            int bin = 0;
            for (int k = 0; k < 3; ++k)
            {
                const bool up = (corner >> k) & 1;
                weight *= up ? upper[k] : 1.0f - upper[k];
                bin = bin * 4 + low[k] + (up ? 1 : 0);
            }
            signature.histogram[(size_t)bin] += weight;
        }
        total += 1.0f;
    }
    if (total > 0.0f)
        for (auto& bin : signature.histogram) bin /= total;
    return signature;
}

float likeness(const Signature& a, const Signature& b)
{
    // The picture: 1 minus the mean brightness difference (scaled so that a
    // difference of 0.4, two different shots, counts as nothing alike). The
    // second frame may have moved a cell in any direction (a pan, a moving
    // subject): the best match counts.
    constexpr int w = Signature::gridWidth, h = Signature::gridHeight;
    double difference = 1.0;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            double sum = 0.0;
            int cells = 0;
            for (int y = juce::jmax(0, -dy); y < juce::jmin(h, h - dy); ++y)
                for (int x = juce::jmax(0, -dx); x < juce::jmin(w, w - dx); ++x)
                {
                    sum += std::abs(a.brightness[(size_t)(y * w + x)] - b.brightness[(size_t)((y + dy) * w + x + dx)]);
                    ++cells;
                }
            // A shift is a little less alike than no shift, so a still shot
            // never prefers one.
            if (cells > 0) difference = juce::jmin(difference, sum / cells + (dx != 0 || dy != 0 ? 0.01 : 0.0));
        }
    const double picture = 1.0 - juce::jlimit(0.0, 1.0, difference * 2.5);
    // The colours: how much of the two histograms overlaps.
    double colours = 0.0;
    for (size_t i = 0; i < a.histogram.size(); ++i) colours += juce::jmin(a.histogram[i], b.histogram[i]);
    return (float)juce::jlimit(0.0, 1.0, 0.5 * picture + 0.5 * juce::jlimit(0.0, 1.0, colours));
}

Result findCuts(const juce::File& file, const Options& options, const std::function<bool(float)>& progress)
{
    Result result;
    std::string message;
    auto decoder = VideoDecoding::Decoder::open(file.getFullPathName().toStdString(), message);
    if (decoder == nullptr)
    {
        result.error = message.empty() ? juce::String("It could not be read.") : juce::String::fromUTF8(message.c_str());
        return result;
    }
    const auto& facts = decoder->facts();
    const double from = juce::jlimit(0.0, facts.duration, options.from);
    const double to = options.to < 0.0 ? facts.duration : juce::jlimit(from, facts.duration, options.to);
    // Small frames: the system scales them while decoding, so this is quick.
    const double scale = juce::jmin(1.0, 96.0 / juce::jmax(1, juce::jmax(facts.storedWidth, facts.storedHeight)));
    decoder->setOutputSize(juce::jmax(2, (int)std::lround(facts.storedWidth * scale / 2.0) * 2),
                           juce::jmax(2, (int)std::lround(facts.storedHeight * scale / 2.0) * 2));
    if (!decoder->start(from))
    {
        result.error = "It could not be read from " + juce::String(from, 2) + " s.";
        return result;
    }
    VideoDecoding::Frame frame;
    Signature previous;
    bool havePrevious = false;
    double lastShot = from;
    // The shot's usual likeness, frame to frame (the median of its recent
    // frames): a cut is a sudden drop below it, so a shot that is always
    // busy (fast motion, a moving pattern) is not cut wherever it dips.
    std::vector<float> shotLikeness;
    const auto usual = [&shotLikeness]
    {
        if (shotLikeness.size() < 3) return 1.0f;
        auto recent = std::vector<float>(shotLikeness.end() - (std::ptrdiff_t)juce::jmin<size_t>(10, shotLikeness.size()),
                                         shotLikeness.end());
        std::nth_element(recent.begin(), recent.begin() + (std::ptrdiff_t)(recent.size() / 2), recent.end());
        return recent[recent.size() / 2];
    };
    constexpr float suddenDrop = 0.15f;
    int sinceProgress = 0;
    const double span = juce::jmax(1.0e-3, to - from);
    const double frameLength = facts.frameRate > 1.0 ? 1.0 / facts.frameRate : 1.0 / 30.0;
    while (decoder->next(frame))
    {
        // Frames before `from` (the decoder starts a little early) only set the scene.
        if (frame.time >= to - 1.0e-4) break;
        const auto signature = signatureOf(frame.bgra.data(), frame.width, frame.height, (size_t)frame.width * 4);
        if (frame.time + frameLength * 0.5 < from)
        {
            previous = signature;
            havePrevious = true;
            continue;
        }
        const float alike = havePrevious ? likeness(previous, signature) : 1.0f;
        result.frameTimes.push_back(frame.time);
        result.likeness.push_back(alike);
        if (havePrevious && alike < options.similarity && alike < usual() - suddenDrop
            && frame.time - lastShot >= options.minimumShot && to - frame.time >= options.minimumShot * 0.5)
        {
            result.cuts.push_back(frame.time);
            lastShot = frame.time;
            shotLikeness.clear();
        }
        else if (havePrevious)
            shotLikeness.push_back(alike);
        previous = signature;
        havePrevious = true;
        if (progress && ++sinceProgress >= 15)
        {
            sinceProgress = 0;
            if (!progress((float)juce::jlimit(0.0, 1.0, (frame.time - from) / span)))
            {
                result.cancelled = true;
                return result;
            }
        }
    }
    if (progress) progress(1.0f);
    return result;
}
}
