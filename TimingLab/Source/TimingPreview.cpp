#include "TimingPreview.h"
#include "FrameCache.h"
#include "AudioVisual.h"
#include "LyricLookAndFeel.h"
#include "Transparency.h"
#include <cmath>

TimingPreview::TimingPreview()
{
    setOpaque(true);
    setTitle("Preview");
    addChildComponent(recenterButton);
    LyricTheme::setStyle(recenterButton, LyricTheme::ButtonStyle::secondary);
    recenterButton.setTooltip("Back to the whole frame (the preview was zoomed or moved)");
    recenterButton.onClick = [this] { recenterView(); };
    thread = std::thread([this] { run(); });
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
    FrameCache::shared().clear(); // (Its project's frames: another project's preview starts afresh.)
}

void TimingPreview::setInputs(const Inputs& next)
{
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock(inputLock);
        changed = next.snapshot != inputs.snapshot || next.time != inputs.time || next.soloLayer != inputs.soloLayer
               || next.unmaskedClip != inputs.unmaskedClip || next.rotoVersion != inputs.rotoVersion
               || next.visualsVersion != inputs.visualsVersion || next.beatValid != inputs.beatValid || next.beat != inputs.beat
               || next.frameRate != inputs.frameRate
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

juce::Rectangle<int> TimingPreview::getBaseFrameArea() const
{
    return FrameFormats::fit(getLocalBounds().reduced(14), format);
}

juce::Rectangle<int> TimingPreview::getFrameArea() const
{
    const auto base = getBaseFrameArea().toFloat();
    if (!isViewMoved()) return base.toNearestInt();
    return base.withSizeKeepingCentre(base.getWidth() * viewZoom, base.getHeight() * viewZoom)
        .translated(viewPan.x, viewPan.y)
        .toNearestInt();
}

void TimingPreview::zoomView(float factor, juce::Point<float> around)
{
    if (!std::isfinite(factor) || factor <= 0.0f) return;
    const float next = juce::jlimit(0.25f, 8.0f, viewZoom * factor);
    if (std::abs(next - viewZoom) < 1.0e-5f) return;
    // The point under the pointer stays where it is.
    const auto centre = getBaseFrameArea().toFloat().getCentre() + viewPan;
    const float k = next / viewZoom;
    viewPan += (around - centre) * (1.0f - k);
    viewZoom = std::abs(next - 1.0f) < 0.01f ? 1.0f : next;
    viewChanged();
}

void TimingPreview::panView(juce::Point<float> by)
{
    if (by == juce::Point<float>()) return;
    viewPan += by;
    viewChanged();
}

void TimingPreview::recenterView()
{
    viewZoom = 1.0f;
    viewPan = {};
    viewChanged();
}

void TimingPreview::viewChanged()
{
    // Some of the frame always shows.
    const auto base = getBaseFrameArea().toFloat();
    const float limitX = base.getWidth() * (viewZoom + 1.0f) * 0.5f - 40.0f, limitY = base.getHeight() * (viewZoom + 1.0f) * 0.5f - 40.0f;
    viewPan = { juce::jlimit(-juce::jmax(0.0f, limitX), juce::jmax(0.0f, limitX), viewPan.x),
                juce::jlimit(-juce::jmax(0.0f, limitY), juce::jmax(0.0f, limitY), viewPan.y) };
    if (std::abs(viewPan.x) < 0.5f && std::abs(viewPan.y) < 0.5f && viewZoom == 1.0f) viewPan = {};
    resized();
    repaint();
    if (onViewChanged) onViewChanged();
}

void TimingPreview::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto at = e.getEventRelativeTo(this).position;
    // A trackpad's two-finger scroll moves the frame; a mouse's wheel (or
    // Command with either) zooms around the pointer.
    if (wheel.isSmooth && !e.mods.isCommandDown())
    {
        const float sign = wheel.isReversed ? -1.0f : 1.0f;
        panView({ wheel.deltaX * 300.0f * sign, wheel.deltaY * 300.0f * sign });
        return;
    }
    const float delta = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
    zoomView(std::exp(delta * (wheel.isReversed ? -1.0f : 1.0f) * 1.2f), at);
}

void TimingPreview::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    zoomView(scaleFactor, e.getEventRelativeTo(this).position);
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
    // Rendered at the frame's size on screen (zoomed in, up to twice the
    // fitted size: sharper, not much slower), drawn to fit it.
    const auto base = getBaseFrameArea();
    const float renderScale = juce::jlimit(0.25f, 2.0f, viewZoom);
    const int width = juce::roundToInt((float)base.getWidth() * renderScale), height = juce::roundToInt((float)base.getHeight() * renderScale);
    const bool sizeChanged = frameWidth.exchange(width) != width;
    frameHeight.store(height);
    if (overlay != nullptr) overlay->setBounds(overlayWhole ? getLocalBounds() : area);
    // Recenter, once zoomed or moved: over the middle of the frame's top.
    recenterButton.setVisible(isViewMoved());
    recenterButton.setBounds(juce::Rectangle<int>(96, 24).withCentre({ base.getCentreX(), juce::jmax(14, base.getY() - 16) }));
    recenterButton.toFront(false);
    if (sizeChanged || !isViewMoved()) requestFrame();
}

void TimingPreview::visibilityChanged()
{
    if (isVisible())
    {
        startTimerHz(30);
        requestFrame();
    }
    else
    {
        stopTimer();
        const std::lock_guard<std::mutex> lock(inputLock);
        wanted = false; // Let any frame already rendering finish.
    }
}

void TimingPreview::requestFrame()
{
    if (!isVisible()) return;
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
        // Nothing new to show: the frame on show stays. (Everything a frame
        // is drawn from: a frame asked for because one of them changed is drawn.)
        if (!playing.load() && drawn.snapshot == in.snapshot.get() && drawn.version == in.snapshot->version && drawn.time == in.time
            && drawn.width == renderWidth && drawn.height == renderHeight && drawn.quality == scale && drawn.solo == in.soloLayer
            && drawn.unmasked == in.unmaskedClip && drawn.rotoVersion == in.rotoVersion && drawn.visualsVersion == in.visualsVersion
            && drawn.audio == in.audio.get() && drawn.beatValid == in.beatValid && drawn.beat == in.beat && drawn.frameRate == in.frameRate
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
        request.cacheFrames = true; // (Played again, its video comes from memory: FrameCache.h.)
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
        drawn.visualsVersion = in.visualsVersion;
        drawn.audio = in.audio.get();
        drawn.beatValid = in.beatValid;
        drawn.beat = in.beat;
        drawn.frameRate = in.frameRate;
        drawn.bass = in.bass;
        drawn.mid = in.mid;
        drawn.treble = in.treble;
        ++framesDrawn;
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
