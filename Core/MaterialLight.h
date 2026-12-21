#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include <cmath>

// Typography Glow and Bloom for the materials (Watercolor, Cut-Paper). The
// CRT blurs its light layer; a material instead lays a soft halo measured
// from its own letter shapes, so the halo always hugs the letters it paints
// or cuts, wherever they are posed. Distances are in stage units (700 per
// frame height), with the CRT's reach and audio response.
struct MaterialLight
{
    float glowStrength = 0.0f, glowRadius = 1.0f;
    float bloomStrength = 0.0f, bloomRadius = 1.0f;

    // Same bands as the CRT glow: bass widens it, mids brighten it, treble
    // brightens the bloom. Glow above 100% keeps intensifying but saturates,
    // so letters, vines and paper detail stay visible through the halo.
    MaterialLight(const LookParams& p, float bass, float mid, float treble)
    {
        const float sensitivity = p.sensitivity;
        const float low = juce::jlimit(0.0f, 1.0f, bass * p.bassSens) * sensitivity;
        const float middle = juce::jlimit(0.0f, 1.0f, mid * p.midSens) * sensitivity;
        const float high = juce::jlimit(0.0f, 1.0f, treble * p.trebleSens) * sensitivity;
        const float glow = juce::jmax(0.0f, p.glow);
        // Audio breathes through the halo: 0.7x when silent to 1.3x at a full
        // band, in strength and reach (a saturated halo needs both to show).
        const auto push = [](float band) { return 0.7f + 0.6f * band; };
        glowStrength = juce::jmin(0.85f, 0.6f * (1.0f - std::exp(-glow * 1.3f)) * push(middle));
        // Bass widens the glow and the mids spread it further, so audio
        // visibly breathes through a halo that is already bright.
        glowRadius = (4.0f + 26.0f * (1.0f - std::exp(-glow))) * (1.0f + low * 0.5f) * push(middle);
        bloomStrength = juce::jmin(0.8f, 0.55f * (1.0f - std::exp(-juce::jmax(0.0f, p.bloom) * 2.0f)) * push(high));
        bloomRadius = (6.0f + 40.0f * juce::jmin(1.0f, p.bloom)) * push(high);
    }

    bool any() const { return glowStrength > 0.004f || bloomStrength > 0.004f; }
    // Farthest distance at which the halo still shows.
    float reach() const { return juce::jmax(glowStrength > 0.004f ? glowRadius : 0.0f,
                                            bloomStrength > 0.004f ? bloomRadius : 0.0f) * 4.0f; }
    // Halo densities at `distance` from the nearest letter edge.
    float glow(float distance) const { return glowStrength * std::exp(-juce::jmax(0.0f, distance) / glowRadius); }
    float bloom(float distance) const { return bloomStrength * std::exp(-juce::jmax(0.0f, distance) / bloomRadius); }
};
