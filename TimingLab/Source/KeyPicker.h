#pragma once

#include "ChromaKey.h"
#include "PluginProcessor.h"
#include "TimingRender.h"
#include "TimingWindow.h"

// Masking > Key's eyedropper, over the preview's frame: the next click
// takes the colour there, off the selected video clip as its file shows it
// (no key, no effects, nothing over it), as the key colour of every selected
// video clip. Escape, or a click where the clip is not, lets it go.
class KeyPicker final : public juce::Component
{
public:
    explicit KeyPicker(TimingContext& c) : context(c)
    {
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        setWantsKeyboardFocus(true);
    }

    std::function<void()> onDone; // Picked or not: the picker goes.
    double time = 0.0;            // The playhead (the editor keeps it).

    void paint(juce::Graphics& g) override
    {
        g.setColour(LyricTheme::accent.withAlpha(0.8f));
        g.drawRect(getLocalBounds(), 2);
        if (hover.x >= 0)
        {
            const auto at = hover.toFloat();
            g.setColour(juce::Colours::black.withAlpha(0.6f));
            g.drawEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(at), 3.0f);
            g.setColour(juce::Colours::white);
            g.drawEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(at), 1.4f);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override { hover = e.getPosition(); repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover = { -1, -1 }; repaint(); }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        context.notice("Key color: not picked");
        finish();
        return true;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (getWidth() <= 0 || getHeight() <= 0) return finish();
        const auto colour = colourAt({ e.position.x / (float)getWidth(), e.position.y / (float)getHeight() });
        if (colour.isTransparent())
        {
            context.notice("Key color: the selected video clip is not there on the preview (click on its picture)");
            return finish();
        }
        context.project.beginTransaction("Pick the key color");
        int keyed = 0;
        for (const auto& clipId : context.getChosenClips())
        {
            const auto clip = context.project.findClip(clipId);
            if (!clip.isValid() || TimingProject::kindOf(clip.getParent()) != LayerKind::video) continue;
            auto key = TimingProject::clipChromaKey(clip);
            key.colour = colour;
            key.on = true;
            context.project.setClipChromaKey(clipId, key);
            ++keyed;
        }
        context.notice("Keying out #" + colour.toDisplayString(false) + (keyed > 1 ? " on " + juce::String(keyed) + " clips" : juce::String())
                       + ": raise Tolerance until the screen is gone");
        finish();
    }

    // The primary video clip's own picture at a point of the frame (0..1 across
    // and down), as its file shows it there; transparent where it is not.
    juce::Colour colourAt(juce::Point<float> share)
    {
        const auto snapshot = context.processor.getSnapshot();
        juce::String clipId;
        for (const auto& chosen : context.getChosenClips())
            if (const auto clip = context.project.findClip(chosen);
                clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::video)
            {
                clipId = chosen;
                break;
            }
        if (snapshot == nullptr || clipId.isEmpty()) return {};
        for (const auto& layer : snapshot->layers)
        {
            const int index = layer.clipIndex(clipId);
            if (index < 0) continue;
            const auto& clip = layer.clips[(size_t)index];
            TimingRender::FrameRequest request;
            // (On show now, else its first moment.)
            request.time = time >= clip.start && time < clip.end ? time : clip.start;
            request.width = juce::jmax(16, getWidth());
            request.height = juce::jmax(16, getHeight());
            request.quality = 1.0f;
            request.threads = 2;
            request.unmaskedClip = clipId; // (Its picture alone: no key, no effects.)
            auto plain = clip;
            plain.fadeIn = plain.fadeOut = 0.0;
            plain.alpha = 1.0f;
            const auto picture = renderer.renderClip(*snapshot, layer, plain, request);
            return ChromaKey::sample(picture, { juce::roundToInt(share.x * (float)request.width), juce::roundToInt(share.y * (float)request.height) });
        }
        return {};
    }

private:
    TimingContext& context;
    TimingRender::Renderer renderer;
    juce::Point<int> hover { -1, -1 };

    void finish()
    {
        if (onDone) onDone();
    }
};
