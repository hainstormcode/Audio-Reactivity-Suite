#include "SubjectStages.h"
#include "LookControls.h"
#include "MaterialGlyphField.h"
#include "RenderKit.h"
#include "Watercolor.h"
#include <cmath>

using namespace MaterialMath;

namespace SubjectStages
{
namespace
{
// A stage setting as Lyric Video Maker starts it.
float preset(const char* id)
{
    const auto* control = findControl(id);
    return control != nullptr ? control->defaultValue : 0.0f;
}

juce::Image blank(int width, int height)
{
    return juce::Image(juce::Image::ARGB, juce::jmax(1, width), juce::jmax(1, height), true, RenderKit::LayerImageType());
}

// The subject's silhouette on the stage's reference raster (`width` by 700,
// white on black), as the letter effects draw a lyric for Watercolor.
juce::Image silhouette(const juce::Image& subject, int width)
{
    juce::Image white(juce::Image::ARGB, subject.getWidth(), subject.getHeight(), true, RenderKit::LayerImageType());
    {
        const juce::Image::BitmapData from(subject, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData to(white, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < subject.getHeight(); ++y)
        {
            const auto* in = reinterpret_cast<const juce::PixelARGB*>(from.getLinePointer(y));
            auto* out = reinterpret_cast<juce::PixelARGB*>(to.getLinePointer(y));
            for (int x = 0; x < subject.getWidth(); ++x)
            {
                const auto a = in[x].getAlpha();
                out[x].setARGB(a, a, a, a); // White, premultiplied.
            }
        }
    }
    auto mask = juce::Image(juce::Image::ARGB, width, 700, true, RenderKit::LayerImageType());
    juce::Graphics g(mask);
    g.fillAll(juce::Colours::black);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(white, juce::Rectangle<float>(0.0f, 0.0f, (float)width, 700.0f));
    return mask;
}

// Where the subject is: the bounds of what shows of it (empty: nothing).
juce::Rectangle<int> boundsOf(const juce::Image& subject)
{
    const juce::Image::BitmapData pixels(subject, juce::Image::BitmapData::readOnly);
    int minX = subject.getWidth(), maxX = -1, minY = subject.getHeight(), maxY = -1;
    for (int y = 0; y < subject.getHeight(); ++y)
    {
        const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
        for (int x = 0; x < subject.getWidth(); ++x)
            if (row[x].getAlpha() > 5)
            {
                minX = juce::jmin(minX, x);
                maxX = juce::jmax(maxX, x);
                minY = juce::jmin(minY, y);
                maxY = juce::jmax(maxY, y);
            }
    }
    return maxX < minX ? juce::Rectangle<int>() : juce::Rectangle<int>(minX, minY, maxX - minX + 1, maxY - minY + 1);
}
}

// --- Watercolor ---------------------------------------------------------------------------------------------------

juce::Image watercolor(const juce::Image& subject, float progress, float amount, float direction, int threads)
{
    const int width = subject.getWidth(), height = subject.getHeight();
    progress = juce::jlimit(0.0f, 1.0f, progress);
    if (progress >= 1.0f) return subject;
    auto result = blank(width, height);
    if (progress <= 0.0f || width <= 0 || height <= 0) return result;

    const float aspect = (float)width / (float)height;
    const int fieldWidth = WatercolorFrame::referenceWidth(width, height);
    // (A margin wide enough for the bleed halo: Watercolor stops looking at 190.)
    const MaterialGlyphField field(silhouette(subject, fieldWidth), 100.0f, 96);
    if (field.distance.empty()) return result;

    // The stage as Lyric Video Maker sets it, the soak over the transition:
    // the absorb time is the transition's, so `progress` is elapsed / absorb.
    // (A subject is larger than a letter: its bleed reaches further.)
    const float bleed = juce::jlimit(0.0f, 1.0f, preset("ink_bleed") * 1.8f * juce::jlimit(0.0f, 2.0f, amount));
    const float paperTooth = preset("ink_paper");
    const float typeScale = 1.0f;
    const float pixelWidth = juce::jmax(0.65f, 700.0f / (float)height);
    // Lyric Video Maker's clock: the ink soaks in over its absorb time (here
    // the first 45% of the transition), then goes on spreading into the paper
    // (wet, a bleed halo growing), and near the end it all draws back into the
    // subject: by the last frame it is exactly the subject.
    constexpr float absorbShare = 0.5f;
    const float elapsed = progress / absorbShare, absorb = 1.0f;
    const float retract = smooth(0.72f, 1.0f, progress);   // The halo and the wash drawn back in.
    const float clear = smooth(0.80f, 1.0f, progress);     // The ink giving way to the picture itself.
    const float seed = 37.0f;
    const float directionX = std::cos(juce::degreesToRadians(direction));
    const float directionY = std::sin(juce::degreesToRadians(direction));
    // Each piece of the subject starts at its seed, in the arrival direction
    // across it, with a little randomness (WatercolorFrame's letterDelay).
    const auto& seeds = field.seep().seeds;
    std::vector<float> delays(seeds.size());
    float meanDelay = 0.0f;
    {
        const float halfX = (field.right - field.left) * 0.5f * aspect;
        const float halfY = (field.bottom - field.top) * 0.5f;
        const float range = juce::jmax(0.001f, std::abs(directionX) * halfX + std::abs(directionY) * halfY);
        for (size_t k = 0; k < seeds.size(); ++k)
        {
            const float along = ((seeds[k].x - (field.left + field.right) * 0.5f) * aspect * directionX
                               + (seeds[k].y - (field.top + field.bottom) * 0.5f) * directionY) / (2.0f * range) + 0.5f;
            delays[k] = juce::jlimit(0.0f, 0.45f, juce::jlimit(0.0f, 1.0f, along) * 0.3f + hash((int)k * 7 + 3, (int)seed) * 0.12f);
            meanDelay += delays[k] / (float)juce::jmax<size_t>(1, seeds.size());
        }
    }

    // The colour that bleeds out past the subject's edge: its own, spread.
    auto spread = blank(juce::jmax(1, width / 12), juce::jmax(1, height / 12));
    {
        juce::Graphics g(spread);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(subject, spread.getBounds().toFloat());
    }
    spread = spread.rescaled(width, height, juce::Graphics::highResamplingQuality);
    // Inside, the pigment is the subject's colours, a little softened (a wash, not a print).
    auto washed = blank(juce::jmax(1, width / 4), juce::jmax(1, height / 4));
    {
        juce::Graphics g(washed);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(subject, washed.getBounds().toFloat());
    }
    washed = washed.rescaled(width, height, juce::Graphics::highResamplingQuality);
    const juce::Image::BitmapData softened(washed, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData source(subject, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData bled(spread, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    RenderKit::runRowsParallel([&](int py)
    {
        const auto* in = reinterpret_cast<const juce::PixelARGB*>(source.getLinePointer(py));
        const auto* soft = reinterpret_cast<const juce::PixelARGB*>(bled.getLinePointer(py));
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(py));
        for (int px = 0; px < width; ++px)
        {
            const float u = ((float)px + 0.5f) / (float)width, v = ((float)py + 0.5f) / (float)height;
            // WatercolorFrame::sample, the pigment's density (paper coordinates are the frame's).
            const float x = u * aspect * 700.0f, y = v * 700.0f;
            const float fibre = noise(x * 0.40f, y * 0.085f);
            const float tooth = noise(x * 0.32f + 17.0f, y * 0.32f);
            const float rawDistance = field.sample(u, v);
            const float gx = x, gy = y;
            const float flow = noise(gx * 0.075f + seed, gy * 0.075f + 29.0f);
            const float fill = field.seepAt(u, v);
            const int label = field.seepLabel(u, v);
            const bool labelled = label >= 0 && label < (int)delays.size();
            const float delay = labelled ? delays[(size_t)label] : 0.45f;
            const float letterTime = juce::jlimit(0.0f, 1.0f, (elapsed - delay) / (1.0f - delay));
            const float spreadNow = std::sqrt(letterTime);
            const float feather = (fibre - 0.5f) * 0.18f + (flow - 0.5f) * 0.1f
                                + (noise(gx * 0.28f + seed, gy * 0.28f + 5.0f) - 0.5f) * 0.12f;
            const float seepFront = spreadNow * 1.7f - fill + feather;
            const float reveal = smooth(-0.08f, 0.1f, seepFront);
            const float water = smooth(-0.08f, 0.1f, seepFront + 0.2f);
            const float rim = (seepFront - 0.08f) / 0.1f;
            const float wetRim = std::exp(-rim * rim) * (1.0f - letterTime * 0.8f) * water * (1.0f - retract);
            float around = delay;
            if (rawDistance > 0.0f)
                around = labelled ? delay + (meanDelay - delay) * smooth(6.0f, 26.0f, rawDistance) : meanDelay;
            const float letterClock = (elapsed / absorb - around) / juce::jmax(0.05f, 1.0f - around);
            const float outside = smooth(0.08f, 0.95f, letterClock);
            const float outReveal = rawDistance > 0.0f ? outside : reveal;
            const float outWater = (rawDistance > 0.0f ? outside : water) * (1.0f - retract);

            float density = 0.0f;
            if (rawDistance <= 190.0f * typeScale)
            {
                const float fine = noise(gx * 0.37f + seed, gy * 0.37f);
                const float reached = juce::jmin(fill, 1.4f);
                const float paperFill = rawDistance > 0.0f ? reached + (1.4f - reached) * smooth(0.0f, 26.0f, rawDistance) : reached;
                const float arrival = around + (1.0f - around) * paperFill / 1.7f;
                const float soaked = smooth(0.0f, absorb * 1.8f, elapsed - arrival * absorb);
                const float wet = 1.0f - soaked;
                const float roughness = bleed * typeScale;
                const float distance = rawDistance + ((flow - 0.5f) * 3.8f + (fine - 0.5f) * 1.2f) * roughness;
                const float pools = noise(gx * 0.022f + seed + 13.0f, gy * 0.022f + 41.0f);
                const float capillary = noise(gx * 0.11f + seed, gy * 0.045f + 11.0f);
                // Drawn back in at the end: the halo's reach shrinks to the edge.
                const float radius = typeScale * (0.6f + bleed * (8.0f + 40.0f * std::sqrt(soaked))) * (0.45f + pools * 1.15f)
                                   * (1.0f - retract) + 0.05f;
                const float warped = field.sample(u + (pools - 0.5f) * radius * 0.35f / (float)field.width,
                                                  v + (capillary - 0.5f) * radius * 0.45f / 700.0f);
                const float washDistance = warped + (flow - 0.5f) * radius * 0.38f + (capillary - 0.5f) * radius * 0.24f;
                const float halo = 1.0f - smooth(-radius * 0.25f, radius, washDistance);
                const float wash = 1.0f - smooth(0.0f, radius * 2.7f, washDistance);
                const float core = 1.0f - smooth(-pixelWidth, pixelWidth, distance - roughness * (0.2f + wet * 1.4f));
                const float absorption = (0.7f + pools * 0.3f) * (1.0f - paperTooth * tooth * 0.25f);
                const float pooledEdge = 1.0f - smooth(0.0f, 1.8f * typeScale, std::abs(distance));
                density = (outWater * (wash * bleed * (0.075f + pools * 0.06f) + halo * (0.16f + wet * 0.07f))
                           + outReveal * (core * (0.68f + pools * 0.12f) + pooledEdge * bleed * 0.12f)
                           + wetRim * core * 0.22f) * absorption;
            }
            // The paint is the subject's own picture: as dense as the
            // lyric's pigment would be there (settled, it is all there),
            // darker where pigment crowds the moving edge, and past the edge
            // its colour bled into the paper, translucent.
            const bool insideSubject = rawDistance <= 0.0f;
            const auto exact = in[px].getUnpremultiplied();
            // The pigment: inside, the subject's colours as a soft wash (its
            // own detail faint in it, granulating in the paper's tooth);
            // outside, its colour bled into the paper, translucent.
            const auto wash = softened.getPixelColour(px, py);
            const auto bledColour = soft[px].getUnpremultiplied();
            const float detail = 0.45f;
            const float grain = 1.0f - 0.07f * (tooth - 0.5f) - 0.05f * (fibre - 0.5f);
            float r, gr, b;
            if (insideSubject)
            {
                r = ((float)exact.getRed() * detail + wash.getFloatRed() * 255.0f * (1.0f - detail)) / 255.0f;
                gr = ((float)exact.getGreen() * detail + wash.getFloatGreen() * 255.0f * (1.0f - detail)) / 255.0f;
                b = ((float)exact.getBlue() * detail + wash.getFloatBlue() * 255.0f * (1.0f - detail)) / 255.0f;
            }
            else
            {
                r = (float)bledColour.getRed() / 255.0f;
                gr = (float)bledColour.getGreen() / 255.0f;
                b = (float)bledColour.getBlue() / 255.0f;
            }
            // Darker where pigment crowds the moving edge.
            const float darker = (1.0f - 0.4f * wetRim) * grain;
            r *= darker;
            gr *= darker;
            b *= darker;
            float alpha = juce::jlimit(0.0f, 1.0f, density / 0.78f);
            if (insideSubject) alpha *= (float)in[px].getAlpha() / 255.0f + 0.0f;
            else alpha = juce::jmin(1.0f, alpha * 1.6f);
            // The end: the ink gives way to exactly the subject.
            const float exactAlpha = (float)in[px].getAlpha() / 255.0f;
            alpha = alpha + (exactAlpha - alpha) * clear;
            r = r + ((float)exact.getRed() / 255.0f - r) * clear;
            gr = gr + ((float)exact.getGreen() / 255.0f - gr) * clear;
            b = b + ((float)exact.getBlue() / 255.0f - b) * clear;
            const auto byte = [](float value) { return (juce::uint8)juce::jlimit(0, 255, juce::roundToInt(value * 255.0f)); };
            row[px].setARGB(byte(alpha), byte(r * alpha), byte(gr * alpha), byte(b * alpha));
        }
    }, height, RenderKit::renderThreadCount(threads));
    return result;
}

// --- Cut paper ----------------------------------------------------------------------------------------------------

void cutPaperCard(juce::Graphics& into, const juce::Image& subject, double elapsed, double span, bool leaving,
                  float amount, float direction)
{
    const int width = subject.getWidth(), height = subject.getHeight();
    const auto bounds = boundsOf(subject);
    if (bounds.isEmpty() || span <= 0.0) return;
    const float units = (float)height / 700.0f; // Pixels a stage unit (the stage is 700 units tall).
    const float aspect = (float)width / (float)height;
    const float scatter = preset("cut_scatter") * juce::jlimit(0.0f, 2.0f, amount);
    const float tumble = preset("cut_tumble") * juce::jlimit(0.0f, 2.0f, amount);
    const float poseHold = juce::jmax(0.01f, preset("cut_pose"));
    const float layers = preset("cut_layers");
    const float grainAmount = preset("cut_grain");
    const float dx = std::cos(juce::degreesToRadians(direction)), dy = std::sin(juce::degreesToRadians(direction));
    const int seed = 73 + 31;

    // PosedLayout's staging of one word, the subject being the word: where it
    // lands (where it is), how far it travels in from beyond the frame edge.
    const float landX = ((float)bounds.getCentreX() - (float)width * 0.5f) / units;
    const float landY = ((float)bounds.getCentreY() - (float)height * 0.5f) / units;
    const float halfW = (float)bounds.getWidth() * 0.5f / units, halfH = (float)bounds.getHeight() * 0.5f / units;
    const float halfWidth = aspect * 350.0f, halfHeight = 350.0f;
    const float reach = std::hypot(halfW, halfH) + 8.0f;
    float travel = 1.0e6f;
    if (std::abs(dx) > 0.001f) travel = juce::jmin(travel, ((dx > 0.0f ? landX + halfWidth : halfWidth - landX) + reach) / std::abs(dx));
    if (std::abs(dy) > 0.001f) travel = juce::jmin(travel, ((dy > 0.0f ? landY + halfHeight : halfHeight - landY) + reach) / std::abs(dy));
    if (travel > 1.0e5f) travel = 700.0f;

    const float time = (float)juce::jlimit(0.0, span, elapsed);
    const float arrival = juce::jmax(0.005f, (float)span);
    const float hold = juce::jmin(poseHold, arrival / 3.0f);
    const int poseIndex = (int)std::floor(time / hold);
    float remaining = 0.0f, departed = 0.0f;
    bool still = false;
    if (!leaving)
    {
        // Stop-motion: a pose for about every 70 stage units travelled.
        const int poses = juce::jlimit(3, 24, (int)std::round(travel / 70.0f) + 2);
        const float wordHold = juce::jmin(poseHold, arrival / (float)poses);
        const float poseTime = std::floor(time / wordHold) * wordHold;
        const float progress = time >= arrival ? 1.0f : poseTime / arrival;
        const float phase = smooth(0.0f, 1.0f, progress);
        remaining = (1.0f - phase) * (1.0f - phase);
        still = progress >= 1.0f; // Landed: where the clip then shows it, exactly.
    }
    else
    {
        // Leaving moves off at once, on the same stop-motion clock.
        const float exitProgress = juce::jmax(0.001f, std::floor(time / hold) * hold / arrival);
        const float leave = smooth(0.0f, 1.0f, exitProgress);
        departed = leave * (2.0f - leave);
        if (departed >= 1.0f) return;
    }
    float x = landX, y = landY;
    if (!still)
    {
        x += (hash(seed, poseIndex + 101) - 0.5f) * scatter * 3.0f;
        y += (hash(seed, poseIndex + 217) - 0.5f) * scatter * 3.0f;
    }
    x += dx * (departed * (aspect * 700.0f + halfW * 2.0f) - remaining * travel);
    y += dy * (departed * (700.0f + halfH * 2.0f) - remaining * travel);
    // (Its tilt is all in flight: landed, it lies as the clip shows it.)
    const float flight = remaining + departed;
    const float angle = juce::degreesToRadians((hash(seed, 17) - 0.5f) * (scatter * 16.0f + tumble * 140.0f) * juce::jmin(1.0f, flight));

    // The card: the subject's picture with the paper's grain in it.
    auto card = subject.createCopy();
    {
        juce::Image::BitmapData pixels(card, juce::Image::BitmapData::readWrite);
        for (int py = bounds.getY(); py < bounds.getBottom(); ++py)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(py));
            for (int px = bounds.getX(); px < bounds.getRight(); ++px)
            {
                const float grain = noise((float)px / units * 0.36f, (float)py / units * 0.13f);
                const float keep = 1.0f - grain * grainAmount * 0.13f;
                const auto scaled = [keep](juce::uint8 value) { return (juce::uint8)juce::roundToInt((float)value * keep); };
                row[px].setARGB(row[px].getAlpha(), scaled(row[px].getRed()), scaled(row[px].getGreen()), scaled(row[px].getBlue()));
            }
        }
    }
    // Its backing sheet, darker, peeking out below it (CutPaperStage's card).
    auto backing = subject.createCopy();
    {
        juce::Image::BitmapData pixels(backing, juce::Image::BitmapData::readWrite);
        const float sheetAlpha = juce::jlimit(0.0f, 1.0f, 0.35f + layers * 0.5f);
        for (int py = bounds.getY(); py < bounds.getBottom(); ++py)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(py));
            for (int px = bounds.getX(); px < bounds.getRight(); ++px)
            {
                const auto a = (juce::uint8)juce::roundToInt((float)row[px].getAlpha() * sheetAlpha);
                const auto grey = (juce::uint8)juce::roundToInt((float)a * 0.3f);
                row[px].setARGB(a, grey, grey, grey);
            }
        }
    }
    const float lift = layers;
    const juce::Point<float> shadow((lift * 6.0f + 1.5f) * units, (lift * 7.0f + 2.0f) * units);
    const auto centre = bounds.getCentre().toFloat();
    const auto place = juce::AffineTransform::translation(-centre.x, -centre.y)
                           .rotated(angle)
                           .translated(centre.x + (x - landX) * units, centre.y + (y - landY) * units);
    juce::Graphics::ScopedSaveState save(into);
    into.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    // (Landed, the card lies flat on the frame: the clip goes on as it is.)
    if (!still) into.drawImageTransformed(backing, place.translated(shadow.x, shadow.y), false);
    into.drawImageTransformed(card, place, false);
}
}
