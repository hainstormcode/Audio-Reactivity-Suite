#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

struct ResonanceNode
{
    float x = 0.0f, y = 0.0f;
    float restX = 0.0f, restY = 0.0f;
    float vx = 0.0f, vy = 0.0f;
};

class ResonanceEngine
{
public:
    ResonanceEngine();
    ~ResonanceEngine();

    void extractNodesFromText(const juce::Image& textImage, int width, int height);
    void update(float bass, float mid, float treble, float deltaTime,
                float springStiffness, float damping, float nodeSize);

    const std::vector<ResonanceNode>& getNodes() const { return nodes; }
    const std::vector<std::pair<int, int>>& getEdges() const { return edges; }
    bool hasData() const { return !nodes.empty(); }

    void clear();

private:
    std::vector<ResonanceNode> nodes;
    std::vector<std::pair<int, int>> edges;
    float lastTextWidth = 0.0f;
    float lastTextHeight = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ResonanceEngine)
};
