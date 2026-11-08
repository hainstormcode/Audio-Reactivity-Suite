#include "TimingPreview.h"
#include "AudioVisual.h"
#include "LyricLookAndFeel.h"
#include "Transparency.h"
#include <cmath>

TimingPreview::TimingPreview()
{
    setOpaque(true);
    setTitle("Preview");
    thread = std::thread([this] { run(); });
    startTimerHz(30);
}

TimingPreview::~TimingPreview()
{
    stopTimer();
    {
        const std::lock_guard<std::mutex> lock(inputLock);
        quitting = true;
        wanted = true;
    }
    wake.notify_all();
    if (thread.joinable()) thread.join();
    cancelPendingUpdate(); // A frame announced on its way out.
}

void TimingPreview::setInputs(const Inputs& next)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock(inputLock);
        changed = next.snapshot != inputs.snapshot || next.time != inputs.time || next.soloLayer != inputs.soloLayer
               || next.unmaskedClip != inputs.unmaskedClip || next.rotoVersion != inputs.rotoVersion
               || next.visualsVersion != inputs.visualsVersion
               // (Stopped or scrubbing, the sound at the playhead still moves the audio response.)
               || std::abs(next.bass - inputs.bass) > 0.004f || std::abs(next.mid - inputs.mid) > 0.004f
               || std::abs(next.treble - inputs.treble) > 0.004f;
        inputs = next;
    }
    if (changed) requestFrame();
}

void TimingPreview::setPlaying(bool isPlaying)
{
    if (playing.exchange(isPlaying) != isPlaying && !isPlaying) requestFrame(); // The frame where it stopped.
}

void TimingPreview::setQuality(float wanted)
{
    wanted = juce::jlimit(0.1f, 1.0f, wanted);
    if (std::abs(quality.exchange(wanted) - wanted) > 1.0e-4f) requestFrame();
}

void TimingPreview::setFormat(FrameFormat next)
{
    if (next == format) return;
    format = next;
    resized();
    repaint();
}

void TimingPreview::setSafeAreas(bool shown)
{
    if (shown == safeAreas) return;
    safeAreas = shown;
    repaint();
}

void TimingPreview::setPlaceholder(const juce::String& text)
{
    if (text == placeholder) return;
    placeholder = text;
    repaint();
}

juce::Rectangle<int> TimingPreview::getFrameArea() const
{
    return FrameFormats::fit(getLocalBounds().reduced(14), format);
}

void TimingPreview::setOverlay(juce::Component* component, bool wholePreview)
{
    if (overlay.getComponent() == component && overlayWhole == wholePreview) return;
    if (overlay != nullptr && overlay.getComponent() != component) removeChildComponent(overlay.getComponent());
    overlay = component;
    overlayWhole = wholePreview;
    if (component != nullptr)
    {
        addAndMakeVisible(component);
        component->setBounds(overlayWhole ? getLocalBounds() : getFrameArea());
    }
}

void TimingPreview::resized()
{
    const auto area = getFrameArea();
    frameWidth.store(area.getWidth());
    frameHeight.store(area.getHeight());
    if (overlay != nullptr) overlay->setBounds(overlayWhole ? getLocalBounds() : area);
    requestFrame();
}

void TimingPreview::requestFrame()
{
    {
        const std::lock_guard<std::mutex> lock(inputLock);
        wanted = true;
    }
    wake.notify_one();
}

void TimingPreview::timerCallback()
{
    if (playing.load()) requestFrame();
}

void TimingPreview::run()
{
    TimingRender::Renderer renderer;
    const int threads = juce::jlimit(1, 4, (int)std::thread::hardware_concurrency());
    for (;;)
    {
        Inputs in;
        {
            std::unique_lock<std::mutex> lock(inputLock);
            wake.wait(lock, [this] { return wanted || quitting; });
            if (quitting) return;
            wanted = false;
            in = inputs;
        }
        const int width = frameWidth.load(), height = frameHeight.load();
        const float scale = quality.load();
        if (in.snapshot == nullptr || width <= 0 || height <= 0) continue;
        const int renderWidth = juce::jlimit(2, 3840, juce::roundToInt((float)width * scale));
        const int renderHeight = juce::jlimit(2, 2160, juce::roundToInt((float)height * scale));
        // Nothing new to show: the frame on show stays.
        if (!playing.load() && drawn.snapshot == in.snapshot.get() && drawn.time == in.time && drawn.width == renderWidth
            && drawn.height == renderHeight && drawn.solo == in.soloLayer && drawn.unmasked == in.unmaskedClip
            && drawn.rotoVersion == in.rotoVersion
            && std::abs(drawn.bass - in.bass) <= 0.004f && std::abs(drawn.mid - in.mid) <= 0.004f && std::abs(drawn.treble - in.treble) <= 0.004f)
            continue;

        const double started = juce::Time::getMillisecondCounterHiRes();
        TimingRender::FrameRequest request;
        request.time = in.time;
        request.width = renderWidth;
        request.height = renderHeight;
        request.quality = scale;
        request.bass = in.bass;
        request.mid = in.mid;
        request.treble = in.treble;
        request.audio = in.audio;
        request.beat = in.beat;
        request.beatValid = in.beatValid;
        request.frameRate = in.frameRate;
        request.threads = threads;
        request.unmaskedClip = in.unmaskedClip;
        juce::Image frame;
        bool transparent = false;
        if (in.soloLayer.isNotEmpty())
        {
            const int index = in.snapshot->layerIndex(in.soloLayer);
            if (index >= 0) frame = renderer.renderLayer(*in.snapshot, in.snapshot->layers[(size_t)index], request);
            if (!frame.isValid()) frame = juce::Image(juce::Image::ARGB, renderWidth, renderHeight, true, juce::SoftwareImageType());
            transparent = true;
        }
        else
        {
            frame = renderer.render(*in.snapshot, request);
            transparent = in.snapshot->design.effects.bgTransparent >= 0.5f;
        }
        const double elapsed = juce::Time::getMillisecondCounterHiRes() - started;
        busyMs.store(busyMs.load() + elapsed);
        const float average = averageRenderMs.load();
        averageRenderMs.store(average <= 0.0f ? (float)elapsed : average * 0.85f + (float)elapsed * 0.15f);
        {
            const std::lock_guard<std::mutex> lock(shownLock);
            shown = frame;
            shownTransparent = transparent;
            shownFrames = renderer.getShownFrames();
            shownTime = in.time;
        }
        drawn.snapshot = in.snapshot.get();
        drawn.version = in.snapshot->version;
        drawn.time = in.time;
        drawn.width = renderWidth;
        drawn.height = renderHeight;
        drawn.quality = scale;
        drawn.solo = in.soloLayer;
        drawn.unmasked = in.unmaskedClip;
        drawn.rotoVersion = in.rotoVersion;
        drawn.bass = in.bass;
        drawn.mid = in.mid;
        drawn.treble = in.treble;
        triggerAsyncUpdate();
    }
}

bool TimingPreview::shownFrameOf(const juce::String& clipId, double time, juce::int64& frame) const
{
    const std::lock_guard<std::mutex> lock(shownLock);
    if (std::abs(shownTime - time) > 1.0e-9) return false;
    const auto found = shownFrames.find(clipId);
    if (found == shownFrames.end()) return false;
    frame = found->second;
    return true;
}

void TimingPreview::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::stage);
    const auto area = getFrameArea().toFloat();
    juce::Image image;
    bool transparent = false;
    {
        const std::lock_guard<std::mutex> lock(shownLock);
        image = shown;
        transparent = shownTransparent;
    }
    if (transparent) Transparency::drawCheckerboard(g, area);
    if (image.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(image, area);
    }
    else
    {
        g.setColour(LyricTheme::canvas);
        g.fillRect(area);
    }
    if (placeholder.isNotEmpty())
    {
        g.setColour(LyricTheme::muted);
        g.setFont(LyricTheme::Type::body());
        const auto column = area.toNearestInt().withSizeKeepingCentre(juce::jmin(520, (int)area.getWidth() - 60), (int)area.getHeight() - 60);
        g.drawFittedText(placeholder, column, juce::Justification::centred, 4);
    }
    if (safeAreas)
    {
        const auto safe = FrameFormats::safeArea(format);
        const juce::Rectangle<float> inner(area.getX() + safe.getX() * area.getWidth(), area.getY() + safe.getY() * area.getHeight(),
                                           safe.getWidth() * area.getWidth(), safe.getHeight() * area.getHeight());
        juce::Path outside;
        outside.addRectangle(area);
        outside.addRectangle(inner);
        outside.setUsingNonZeroWinding(false);
        g.setColour(juce::Colours::black.withAlpha(0.32f));
        g.fillPath(outside);
        juce::Path border;
        border.addRectangle(inner);
        const float dashes[] { 5.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, border, dashes, 2);
        g.setColour(LyricTheme::warning.withAlpha(0.8f));
        g.fillPath(dashed);
        g.setFont(LyricTheme::ui(10.0f, true));
        g.drawText(FrameFormats::safeAreaName(format).toUpperCase(), inner.reduced(6.0f, 4.0f).removeFromTop(14.0f),
                   juce::Justification::topLeft, true);
    }
}
