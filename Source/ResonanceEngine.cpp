#include "ResonanceEngine.h"

ResonanceEngine::ResonanceEngine() {}
ResonanceEngine::~ResonanceEngine() {}

void ResonanceEngine::clear()
{
    nodes.clear();
    edges.clear();
}

void ResonanceEngine::extractNodesFromText(const juce::Image& textImage, int width, int height)
{
    nodes.clear();
    edges.clear();

    if (width <= 0 || height <= 0) return;

    juce::Image::BitmapData bitmap(textImage, juce::Image::BitmapData::readOnly);

    // Find edge pixels: white pixels adjacent to transparent/black pixels
    std::vector<std::pair<int, int>> edgePixels;

    int stepX = std::max(1, width / 120); // sample every ~N pixels horizontally
    int stepY = std::max(1, height / 60);  // sample every ~N pixels vertically

    for (int y = 1; y < height - 1; y += stepY)
    {
        for (int x = 1; x < width - 1; x += stepX)
        {
            auto pixel = bitmap.getPixelColour(x, y);
            float brightness = pixel.getAlpha() * (pixel.getRed() + pixel.getGreen() + pixel.getBlue()) / 3.0f;

            if (brightness > 0.1f)
            {
                // Check if any neighbor is dark (edge detection)
                bool isEdge = false;
                for (int dy = -stepY; dy <= stepY && !isEdge; dy += stepY)
                {
                    for (int dx = -stepX; dx <= stepX && !isEdge; dx += stepX)
                    {
                        if (dx == 0 && dy == 0) continue;
                        auto n = bitmap.getPixelColour(x + dx, y + dy);
                        float nb = n.getAlpha() * (n.getRed() + n.getGreen() + n.getBlue()) / 3.0f;
                        if (nb < 0.05f) isEdge = true;
                    }
                }

                if (isEdge)
                {
                    edgePixels.emplace_back(x, y);
                }
            }
        }
    }

    // If we found too few edge pixels, also add center of mass of bright pixels
    if (edgePixels.size() < 10)
    {
        // Fallback: sample grid of all bright pixels
        for (int y = 0; y < height; y += stepY * 2)
        {
            for (int x = 0; x < width; x += stepX * 2)
            {
                auto pixel = bitmap.getPixelColour(x, y);
                float brightness = pixel.getAlpha() * (pixel.getRed() + pixel.getGreen() + pixel.getBlue()) / 3.0f;
                if (brightness > 0.1f)
                    edgePixels.emplace_back(x, y);
            }
        }
    }

    // Limit node count
    const int maxNodes = 300;
    if ((int)edgePixels.size() > maxNodes)
    {
        int skip = (int)edgePixels.size() / maxNodes;
        std::vector<std::pair<int, int>> filtered;
        for (int i = 0; i < (int)edgePixels.size(); i += skip)
            filtered.push_back(edgePixels[i]);
        edgePixels = filtered;
    }

    // Create nodes
    float cx = (float)width * 0.5f;
    float cy = (float)height * 0.5f;
    for (auto& [px, py] : edgePixels)
    {
        ResonanceNode node;
        node.restX = (float)px;
        node.restY = (float)py;
        node.x = node.restX;
        node.y = node.restY;
        nodes.push_back(node);
    }

    // Connect adjacent nodes by distance (create edges between nearby nodes)
    float maxEdgeDist = (float)std::max(width, height) * 0.15f;
    for (int i = 0; i < (int)nodes.size(); ++i)
    {
        int closestJ = -1;
        float closestDist = maxEdgeDist;
        for (int j = i + 1; j < (int)nodes.size(); ++j)
        {
            float dx = nodes[j].restX - nodes[i].restX;
            float dy = nodes[j].restY - nodes[i].restY;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist < closestDist)
            {
                closestDist = dist;
                closestJ = j;
            }
        }
        if (closestJ >= 0)
            edges.emplace_back(i, closestJ);
    }

    // Also connect sequential nodes for chain-like structure
    for (int i = 0; i + 1 < (int)nodes.size(); ++i)
    {
        float dx = nodes[i + 1].restX - nodes[i].restX;
        float dy = nodes[i + 1].restY - nodes[i].restY;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist < maxEdgeDist * 2.0f)
        {
            // Check if edge already exists
            bool exists = false;
            for (auto& [a, b] : edges)
            {
                if ((a == i && b == i + 1) || (a == i + 1 && b == i))
                {
                    exists = true;
                    break;
                }
            }
            if (!exists)
                edges.emplace_back(i, i + 1);
        }
    }

    lastTextWidth = (float)width;
    lastTextHeight = (float)height;
}

void ResonanceEngine::update(float bass, float mid, float treble, float deltaTime,
                              float springStiffness, float damping, float nodeSize)
{
    if (nodes.empty() || deltaTime <= 0.0f) return;

    float cx = lastTextWidth * 0.5f;
    float cy = lastTextHeight * 0.5f;

    // Bass: push nodes outward from center (scale up, stretch)
    float bassForce = bass * 80.0f;

    // Mids: perpendicular jiggle
    float midJiggle = mid * 15.0f;

    // Treble: random high-frequency perturbation
    float trebleJiggle = treble * 10.0f;

    for (auto& node : nodes)
    {
        // Outward force from center (bass)
        float dx = node.x - cx;
        float dy = node.y - cy;
        float dist = std::sqrt(dx * dx + dy * dy) + 0.001f;
        node.vx += (dx / dist) * bassForce * deltaTime;
        node.vy += (dy / dist) * bassForce * deltaTime;

        // Perpendicular jiggle (mids) — oscillates based on position
        float perpX = -dy / dist;
        float perpY = dx / dist;
        node.vx += perpX * midJiggle * std::sin(node.restX * 0.1f) * deltaTime;
        node.vy += perpY * midJiggle * std::cos(node.restY * 0.1f) * deltaTime;

        // Random perturbation (treble)
        node.vx += (juce::Random::getSystemRandom().nextFloat() - 0.5f) * trebleJiggle * deltaTime;
        node.vy += (juce::Random::getSystemRandom().nextFloat() - 0.5f) * trebleJiggle * deltaTime;

        // Spring force back to rest position
        float sx = (node.restX - node.x) * springStiffness;
        float sy = (node.restY - node.y) * springStiffness;
        node.vx += sx * deltaTime * 3.0f;
        node.vy += sy * deltaTime * 3.0f;

        // Damping
        node.vx *= (1.0f - damping * 0.1f);
        node.vy *= (1.0f - damping * 0.1f);

        // Integration
        node.x += node.vx * deltaTime;
        node.y += node.vy * deltaTime;
    }
}
