#pragma once

#include "CrtRenderer.h"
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

    MaterialLight(const CrtParams& p, float bass, float treble)
    {
        const float sensitivity = p.sensitivity;
        const float low = juce::jlimit(0.0f, 1.0f, bass * p.bassSens) * sensitivity;
        const float high = juce::jlimit(0.0f, 1.0f, treble * p.trebleSens) * sensitivity;
        glowStrength = juce::jlimit(0.0f, 0.85f, p.glow * 0.6f) * (1.0f + high * 0.25f);
        glowRadius = (4.0f + 28.0f * p.glow) * (1.0f + low * 0.5f);
        bloomStrength = juce::jlimit(0.0f, 0.7f, p.bloom * 0.9f) * (1.0f + high * 0.3f);
        bloomRadius = 6.0f + 50.0f * p.bloom;
    }

    bool any() const { return glowStrength > 0.004f || bloomStrength > 0.004f; }
    // Farthest distance at which the halo still shows.
    float reach() const { return juce::jmax(glowStrength > 0.004f ? glowRadius : 0.0f,
                                            bloomStrength > 0.004f ? bloomRadius : 0.0f) * 4.0f; }
    // Halo densities at `distance` from the nearest letter edge.
    float glow(float distance) const { return glowStrength * std::exp(-juce::jmax(0.0f, distance) / glowRadius); }
    float bloom(float distance) const { return bloomStrength * std::exp(-juce::jmax(0.0f, distance) / bloomRadius); }
};
