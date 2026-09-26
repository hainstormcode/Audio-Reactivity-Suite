#include "CrtRenderer.h"
#include "PresetBlend.h"
#include "InkBloom.h"
#include "CutPaperStage.h"
#include <thread>
#include <deque>
#include <functional>

using namespace juce::gl;

static const char* vertexShader = R"(
#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texCoord;
out vec2 fragTexCoord;
void main() {
    fragTexCoord = texCoord;
    gl_Position = vec4(position, 0.0, 1.0);
}
)";

static const char* fragmentShader = R"(
#version 330 core
in vec2 fragTexCoord;
out vec4 fragColor;

uniform sampler2D textTexture;
uniform float uTime;
uniform vec2 uResolution;
uniform float uBass;
uniform float uMid;
uniform float uTreble;
uniform float uRMS;
uniform float uGlow;
uniform float uBloom;
uniform float uScanlines;
uniform float uWarp;
uniform float uNoise;
uniform float uChromatic;
uniform float uBgBrightness;
uniform float uTextSize;
uniform float uOpacity;
uniform float uShake;
uniform float uSensitivity;
uniform float uCRTStatic;
uniform float uStaticBrightness;
uniform float uTextBrightness;
uniform float uTextHue;
uniform float uTextSaturation;

vec3 hsv2rgb(vec3 c) {
    float h = c.x * 6.0;
    float s = c.y;
    float v = c.z;
    float C = v * s;
    float X = C * (1.0 - abs(mod(h, 2.0) - 1.0));
    float m = v - C;
    vec3 rgb;
    if (h < 1.0)      rgb = vec3(C, X, 0.0);
    else if (h < 2.0) rgb = vec3(X, C, 0.0);
    else if (h < 3.0) rgb = vec3(0.0, C, X);
    else if (h < 4.0) rgb = vec3(0.0, X, C);
    else if (h < 5.0) rgb = vec3(X, 0.0, C);
    else               rgb = vec3(C, 0.0, X);
    return rgb + m;
}

float random(vec2 st) {
    return fract(sin(dot(st.xy, vec2(12.9898, 78.233))) * 43758.5453123);
}

float noise2d(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = random(i);
    float b = random(i + vec2(1.0, 0.0));
    float c = random(i + vec2(0.0, 1.0));
    float d = random(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

vec2 crtWarp(vec2 uv, float amount) {
    vec2 centered = uv - 0.5;
    float dist = dot(centered, centered);
    return 0.5 + centered * (1.0 + dist * amount * 4.0);
}

void main() {
    vec2 uv = fragTexCoord;
    float shakeAmt = uShake * uBass * uSensitivity * 0.006;
    uv.x += sin(uTime * 47.0) * shakeAmt;
    uv.y += cos(uTime * 31.0) * shakeAmt;
    vec2 warpedUV = crtWarp(uv, uWarp);
    if (warpedUV.x < 0.0 || warpedUV.x > 1.0 || warpedUV.y < 0.0 || warpedUV.y > 1.0) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float chromaticOffset = uChromatic * 0.008 * (1.0 + uBass * uSensitivity * 0.5);
    float r = texture(textTexture, vec2(warpedUV.x + chromaticOffset, warpedUV.y)).r;
    float g = texture(textTexture, warpedUV).g;
    float b = texture(textTexture, vec2(warpedUV.x - chromaticOffset, warpedUV.y)).b;
    vec3 color = vec3(r, g, b);
    float scanline = sin(warpedUV.y * uResolution.y * 1.5) * 0.5 + 0.5;
    scanline = pow(scanline, 1.8 - uScanlines * 1.5);
    color *= mix(1.0, scanline, uScanlines);
    float flicker = sin(uTime * 120.0 + warpedUV.y * 200.0) * 0.004 * uScanlines;
    color += flicker;
    vec3 glowColor = vec3(0.0);
    float glowRadius = uGlow * 0.015 * (1.0 + uBass * uSensitivity);
    for (float i = -3.0; i <= 3.0; i += 1.0) {
        for (float j = -3.0; j <= 3.0; j += 1.0) {
            vec2 offset = vec2(i, j) * glowRadius;
            glowColor += texture(textTexture, warpedUV + offset).rgb;
        }
    }
    glowColor /= 49.0;
    color += glowColor * uGlow * 3.0 * (1.0 + uMid * uSensitivity);
    vec3 bloomColor = vec3(0.0);
    float bloomRadius = uBloom * 0.03;
    // Gaussian bloom (sigma ~1.5)
    float bsum = 0.0;
    for (float i = -3.0; i <= 3.0; i += 1.0) {
        float w = exp(-0.5 * i * i / 2.25);
        vec2 offset = vec2(i, 0.0) * bloomRadius;
        bloomColor += texture(textTexture, warpedUV + offset).rgb * w;
        bsum += w;
    }
    bloomColor /= bsum;
    vec3 bloomVertical = vec3(0.0);
    float bvsum = 0.0;
    for (float j = -3.0; j <= 3.0; j += 1.0) {
        float w = exp(-0.5 * j * j / 2.25);
        vec2 offset = vec2(0.0, j) * bloomRadius * 0.7;
        bloomVertical += texture(textTexture, warpedUV + offset).rgb * w;
        bvsum += w;
    }
    bloomVertical /= bvsum;
    bloomColor = (bloomColor + bloomVertical) * 0.5;
    color += bloomColor * uBloom * 3.0 * (1.0 + uTreble * uSensitivity);
    vec3 noiseColor = vec3(noise2d(warpedUV * uResolution * 0.5 + uTime * 10.0));
    noiseColor += vec3(noise2d(warpedUV * uResolution * 1.0 - uTime * 7.0)) * 0.5;
    noiseColor *= 0.33;
    color = mix(color, noiseColor, uNoise * 0.5);
    float crtStaticNoise = noise2d(warpedUV * uResolution * 0.3 + vec2(uTime * 3.0, uTime * 5.0));
    crtStaticNoise += noise2d(warpedUV * uResolution * 0.7 + vec2(uTime * 11.0, uTime * 13.0)) * 0.5;
    crtStaticNoise *= 0.5;
    vec3 staticColor = vec3(crtStaticNoise) * uStaticBrightness;
    float textMask = max(max(color.r, color.g), color.b);
    float staticMix = uCRTStatic * (1.0 - textMask * 0.8);
    color = mix(color, staticColor, staticMix);
    float vignette = 1.0 - length(warpedUV - 0.5) * 1.3;
    vignette = clamp(vignette, 0.0, 1.0);
    vignette = vignette * vignette;
    color *= vignette;
    color *= 1.0 + uBass * uSensitivity * 0.2;
    float bgMask = 1.0 - max(max(color.r, color.g), color.b);
    color += vec3(0.12, 0.05, 0.22) * bgMask * uBgBrightness * 3.0;
    vec3 textColor = hsv2rgb(vec3(uTextHue / 360.0, uTextSaturation, 1.0));
    fragColor = vec4(color * uOpacity * uTextBrightness * 1.25 * textColor, 1.0);
}
)";

static juce::String getFontName(int fontChoice)
{
    const juce::String fonts[] = {
        juce::Font::getDefaultSansSerifFontName(),
        "Courier",
        "American Typewriter",
        "Monaco",
        "Impact",
        "Georgia"
    };
    int idx = std::clamp(fontChoice, 0, 5);
    return fonts[idx];
}

// The custom font file is read and its typeface built once, when chosen.
// Renders only take a snapshot of this immutable state, so the preview and
// export threads never touch the disk or race the message thread.
namespace
{
struct CustomFontState
{
    juce::File file;
    juce::String key; // path + modification time, for glyph-field caches
    juce::Typeface::Ptr typeface;
};

std::mutex customFontMutex;
std::shared_ptr<const CustomFontState> customFontState;

std::shared_ptr<const CustomFontState> currentCustomFont()
{
    const std::lock_guard<std::mutex> lock(customFontMutex);
    return customFontState;
}

void publishCustomFont(std::shared_ptr<const CustomFontState> state)
{
    const std::lock_guard<std::mutex> lock(customFontMutex);
    customFontState = std::move(state);
}

std::shared_ptr<const CustomFontState> loadCustomFont(const juce::File& file)
{
    auto state = std::make_shared<CustomFontState>();
    state->file = file;
    state->key = file.getFullPathName() + ":"
               + juce::String(file.getLastModificationTime().toMilliseconds());
    juce::FileInputStream stream(file);
    const auto size = stream.getTotalLength();
    if (size > 0)
    {
        juce::HeapBlock<char> data((size_t)size);
        stream.read(data, (int)size);
        state->typeface = juce::Typeface::createSystemTypefaceFor(data, (int)size);
    }
    return state;
}

std::atomic<int> sharedFontCacheUsers { 0 };

juce::Font getCustomFont(const CustomFontState& state, float fontSize)
{
    if (state.typeface != nullptr)
        return juce::Font(juce::FontOptions(state.typeface).withHeight(fontSize));
    return juce::Font(juce::FontOptions(fontSize));
}
}

void CrtRenderer::retainSharedFontCache()
{
    ++sharedFontCacheUsers;
}

void CrtRenderer::releaseSharedFontCache()
{
    if (--sharedFontCacheUsers == 0)
        publishCustomFont(nullptr);
}

CrtRenderer::CrtRenderer()
{
    openGLContext.setRenderer(this);
    openGLContext.attachTo(*this);
    startTimerHz(15);
    renderThread = std::thread([this] { renderThreadEntry(); });
}

CrtRenderer::~CrtRenderer()
{
    stopTimer();
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        renderThreadShouldExit = true;
        renderRequested = true;
    }
    renderCV.notify_all();
    if (renderThread.joinable())
        renderThread.join();
    openGLContext.detach();
}

void CrtRenderer::requestRender()
{
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        renderRequested = true;
    }
    renderCV.notify_one();
}

void CrtRenderer::renderThreadEntry()
{
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(renderMutex);
            renderCV.wait(lock, [this] { return renderRequested || renderThreadShouldExit; });
            if (renderThreadShouldExit)
                return;
            renderRequested = false;
        }

        int compW = previewSizeW.load();
        int compH = previewSizeH.load();
        if (compW <= 0 || compH <= 0)
            continue;

        // Snapshot the current state so the render is consistent.
        juce::String text;
        LyricRenderContext context;
        {
            juce::CriticalSection::ScopedLockType lock(textLock);
            text = currentLyricText;
            context = lyricContext;
        }
        CrtParams p;
        {
            juce::CriticalSection::ScopedLockType lock(paramLock);
            p = params;
        }
        float bass = bassLevel.load();
        float mid = midLevel.load();
        float treble = trebleLevel.load();
        bool anim = animationActive.load();
        bool texUpdate = textureNeedsUpdate.load();

        float scale = renderScale.load();
        int sw = std::max((int)(compW * scale), 1);
        int sh = std::max((int)(compH * scale), 1);

        bool needsRender = false;
        {
            juce::CriticalSection::ScopedLockType lock(frameLock);
            needsRender = !cachedFrameValid || cachedW != sw || cachedH != sh
                          || cachedText != text || !(cachedParams == p)
                          || texUpdate || anim;

            // Rate-limit animation-only re-renders: if the only reason to
            // redraw is the transport animating (nothing actually changed),
            // cap it so a slow preview frame can't keep the machine saturated.
            // Real changes (dirty flag, text/size/params) still render at once.
            if (needsRender && anim && cachedFrameValid
                && !texUpdate && cachedText == text
                && cachedParams == p && cachedW == sw && cachedH == sh)
            {
                auto now = juce::Time::getMillisecondCounterHiRes();
                if (now - lastAnimRenderMs < animationRenderIntervalMs)
                    needsRender = false;
            }
        }

        if (!needsRender)
            continue;

        auto nowMs = juce::Time::getMillisecondCounterHiRes();
        float t = (float)(nowMs * 0.001);

        int previewThreads = juce::jmin(4, (int)std::thread::hardware_concurrency());
        if (previewThreads < 1) previewThreads = 1;

        juce::Image smallImg(juce::Image::ARGB, sw, sh, true);
        {
            juce::Graphics smallG(smallImg);
            // The text/shadow layer only depends on text, look and size, so
            // animated frames reuse it (per-thread cache, as export does).
            renderSoftwareFrame(smallG, sw, sh, t, text, p,
                                bass, mid, treble,
                                scale, previewThreads, true, context);
        }

        {
            juce::CriticalSection::ScopedLockType lock(frameLock);
            cachedFrame = smallImg;
            cachedW = sw;
            cachedH = sh;
            cachedText = text;
            cachedParams = p;
            cachedFrameValid = true;
            textureNeedsUpdate.store(false);
            lastAnimRenderMs = nowMs;
        }

        // The message-thread timer presents completed frames. Calling
        // Component::repaint from this worker can race a closing editor.
    }
}

void CrtRenderer::timerCallback()
{
    repaint();
}

void CrtRenderer::paint(juce::Graphics& g)
{
    auto b = getLocalBounds();
    previewSizeW.store(b.getWidth());
    previewSizeH.store(b.getHeight());
    paintSoftware(g);
}

void CrtRenderer::resized()
{
    previewSizeW.store(getWidth());
    previewSizeH.store(getHeight());
    textureNeedsUpdate = true;
}

void CrtRenderer::newOpenGLContextCreated()
{
    compileShader();
    setupQuad();
    if (!shaderLinked)
        useSoftwareRendering = true;
}

void CrtRenderer::compileShader()
{
    shaderProgram = std::make_unique<juce::OpenGLShaderProgram>(openGLContext);
    if (shaderProgram->addVertexShader(vertexShader) &&
        shaderProgram->addFragmentShader(fragmentShader) &&
        shaderProgram->link())
    {
        shaderLinked = true;
        useSoftwareRendering = false;
    }
}

void CrtRenderer::setupQuad()
{
    Vertex vertices[] = {
        {-1.0f, -1.0f, 0.0f, 1.0f},
        { 1.0f, -1.0f, 1.0f, 1.0f},
        { 1.0f,  1.0f, 1.0f, 0.0f},
        {-1.0f,  1.0f, 0.0f, 0.0f}
    };
    unsigned short indices[] = {0, 1, 2, 0, 2, 3};

    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void CrtRenderer::rebuildTextTexture()
{
    juce::String text;
    {
        juce::CriticalSection::ScopedLockType lock(textLock);
        text = currentLyricText;
    }

    int w = std::max((int)(getWidth() * renderScale), 1);
    int h = std::max((int)(getHeight() * renderScale), 1);

    textImage = juce::Image(juce::Image::ARGB, w, h, true);
    juce::Graphics g(textImage);
    g.fillAll(juce::Colours::black);

    if (text.isNotEmpty())
    {
        float fontSize = params.textSize * ((float)h / 700.0f);
        g.setFont(createTextFont(params, fontSize));
        float tb = juce::jmax(0.1f, params.textBrightness);
        g.setColour(juce::Colours::white.withAlpha(tb));
        g.drawText(text, textImage.getBounds(), juce::Justification::centred, false);
    }

    textTexture.loadImage(textImage);
    textureNeedsUpdate = false;
}

void CrtRenderer::renderOpenGL()
{
    juce::OpenGLHelpers::clear(juce::Colours::black);
}

void CrtRenderer::openGLContextClosing()
{
    textTexture.release();
    shaderProgram.reset();
    if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
    if (ibo) { glDeleteBuffers(1, &ibo); ibo = 0; }
}

void CrtRenderer::setLyricText(const juce::String& text)
{
    {
        juce::CriticalSection::ScopedLockType lock(textLock);
        if (text == currentLyricText)
            return;
        currentLyricText = text;
        lyricContext = {};
    }
    textureNeedsUpdate = true;
}

void CrtRenderer::setLyricFrame(const juce::String& text, const LyricRenderContext& context)
{
    juce::CriticalSection::ScopedLockType lock(textLock);
    if (currentLyricText == text && lyricContext == context)
        return;
    const bool newCue = lyricContext.cueIndex != context.cueIndex
                    || lyricContext.timed != context.timed || currentLyricText != text;
    // Snapshot text and cue phase together; the render worker must never see
    // a new word with the previous word's elapsed time for one frame.
    currentLyricText = text;
    lyricContext = context;
    if (newCue)
        textureNeedsUpdate = true;
}

void CrtRenderer::setParams(const CrtParams& p)
{
    juce::CriticalSection::ScopedLockType lock(paramLock);
    previousParams = params;
    params = p;

    if (params.textSize != previousParams.textSize ||
        params.fontChoice != previousParams.fontChoice ||
        params.textBrightness != previousParams.textBrightness ||
        params.textHue != previousParams.textHue ||
        params.textSaturation != previousParams.textSaturation ||
        params.tracking != previousParams.tracking ||
        params.lineSpacing != previousParams.lineSpacing)
    {
        textureNeedsUpdate.store(true);
    }
}

void CrtRenderer::setAudioData(float bass, float mid, float treble, float rms)
{
    bassLevel.store(bass);
    midLevel.store(mid);
    trebleLevel.store(treble);
    rmsLevel.store(rms);
}

void CrtRenderer::setAnimationActive(bool active)
{
    if (animationActive == active)
        return;
    animationActive = active;
    if (!active)
        textureNeedsUpdate = true;
}

void CrtRenderer::setPlayheadTime(double timeInSeconds)
{
    playheadTime.store(timeInSeconds);
}

void CrtRenderer::setCustomFontFile(const juce::File& fontFile)
{
    if (fontFile.existsAsFile())
    {
        customFontFile = fontFile;
        publishCustomFont(loadCustomFont(fontFile));
        textureNeedsUpdate = true;
    }
    else if (fontFile == juce::File())
    {
        customFontFile = juce::File();
        publishCustomFont(nullptr);
        textureNeedsUpdate = true;
    }
}

// ============================================================
// Software rendering - pixel-accurate GLSL re-implementation
// ============================================================

static float hwRandom(float x, float y)
{
    float val = std::sin(x * 12.9898f + y * 78.233f) * 43758.5453123f;
    return val - std::floor(val);
}

static float hwNoise2d(float x, float y)
{
    float ix = std::floor(x);
    float iy = std::floor(y);
    float fx = x - ix;
    float fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    float a = hwRandom(ix, iy);
    float b = hwRandom(ix + 1.0f, iy);
    float c = hwRandom(ix, iy + 1.0f);
    float d = hwRandom(ix + 1.0f, iy + 1.0f);

    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

// Block-quantized noise: sample once per `cell`-sized block, much cheaper for
// preview. cell <= 1.0f passes through with no overhead.
static float hwNoise2dQ(float x, float y, float cell)
{
    if (cell > 1.0f)
    {
        x = std::floor(x / cell) * cell;
        y = std::floor(y / cell) * cell;
    }
    return hwNoise2d(x, y);
}

static void hwHsv2rgb(float h, float s, float v, float& r, float& g, float& b)
{
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;

    if (h < 1.0f / 6.0f)       { r = c; g = x; b = 0; }
    else if (h < 2.0f / 6.0f)  { r = x; g = c; b = 0; }
    else if (h < 3.0f / 6.0f)  { r = 0; g = c; b = x; }
    else if (h < 4.0f / 6.0f)  { r = 0; g = x; b = c; }
    else if (h < 5.0f / 6.0f)  { r = x; g = 0; b = c; }
    else                         { r = c; g = 0; b = x; }

    r += m; g += m; b += m;
}

static void hwCrtWarp(float u, float v, float amount, float& outU, float& outV)
{
    float cx = u - 0.5f;
    float cy = v - 0.5f;
    float dist = cx * cx + cy * cy;
    outU = 0.5f + cx * (1.0f + dist * amount * 4.0f);
    outV = 0.5f + cy * (1.0f + dist * amount * 4.0f);
}

struct FloatRgb {
    std::vector<float> r, g, b;
    int w = 0, h = 0;

    void resize(int width, int height) { w = width; h = height; r.resize(w * h, 0.0f); g.resize(w * h, 0.0f); b.resize(w * h, 0.0f); }

    void sampleBilinear(float u, float v, float& outR, float& outG, float& outB) const
    {
        if (w <= 0 || h <= 0 || r.empty()) { outR = outG = outB = 0.0f; return; }
        u = std::clamp(u, 0.0f, 1.0f);
        v = std::clamp(v, 0.0f, 1.0f);
        float px = u * (float)(w - 1);
        float py = v * (float)(h - 1);
        int x0 = (int)px, y0 = (int)py;
        int x1 = std::min(x0 + 1, w - 1);
        int y1 = std::min(y0 + 1, h - 1);
        float fx = px - (float)x0, fy = py - (float)y0;
        int i00 = y0 * w + x0, i10 = y0 * w + x1;
        int i01 = y1 * w + x0, i11 = y1 * w + x1;
        float rx0 = r[i00] + (r[i10] - r[i00]) * fx;
        float rx1 = r[i01] + (r[i11] - r[i01]) * fx;
        outR = rx0 + (rx1 - rx0) * fy;
        float gx0 = g[i00] + (g[i10] - g[i00]) * fx;
        float gx1 = g[i01] + (g[i11] - g[i01]) * fx;
        outG = gx0 + (gx1 - gx0) * fy;
        float bx0 = b[i00] + (b[i10] - b[i00]) * fx;
        float bx1 = b[i01] + (b[i11] - b[i01]) * fx;
        outB = bx0 + (bx1 - bx0) * fy;
    }

    void sampleBilinearR(float u, float v, float& outR) const
    {
        if (w <= 0 || h <= 0 || r.empty()) { outR = 0.0f; return; }
        u = std::clamp(u, 0.0f, 1.0f);
        v = std::clamp(v, 0.0f, 1.0f);
        float px = u * (float)(w - 1);
        float py = v * (float)(h - 1);
        int x0 = (int)px, y0 = (int)py;
        int x1 = std::min(x0 + 1, w - 1);
        int y1 = std::min(y0 + 1, h - 1);
        float fx = px - (float)x0, fy = py - (float)y0;
        int i00 = y0 * w + x0, i10 = y0 * w + x1;
        int i01 = y1 * w + x0, i11 = y1 * w + x1;
        float rx0 = r[i00] + (r[i10] - r[i00]) * fx;
        float rx1 = r[i01] + (r[i11] - r[i01]) * fx;
        outR = rx0 + (rx1 - rx0) * fy;
    }

    void sampleBilinearG(float u, float v, float& outG) const
    {
        if (w <= 0 || h <= 0 || g.empty()) { outG = 0.0f; return; }
        u = std::clamp(u, 0.0f, 1.0f);
        v = std::clamp(v, 0.0f, 1.0f);
        float px = u * (float)(w - 1);
        float py = v * (float)(h - 1);
        int x0 = (int)px, y0 = (int)py;
        int x1 = std::min(x0 + 1, w - 1);
        int y1 = std::min(y0 + 1, h - 1);
        float fx = px - (float)x0, fy = py - (float)y0;
        int i00 = y0 * w + x0, i10 = y0 * w + x1;
        int i01 = y1 * w + x0, i11 = y1 * w + x1;
        float gx0 = g[i00] + (g[i10] - g[i00]) * fx;
        float gx1 = g[i01] + (g[i11] - g[i01]) * fx;
        outG = gx0 + (gx1 - gx0) * fy;
    }

    void sampleBilinearB(float u, float v, float& outB) const
    {
        if (w <= 0 || h <= 0 || b.empty()) { outB = 0.0f; return; }
        u = std::clamp(u, 0.0f, 1.0f);
        v = std::clamp(v, 0.0f, 1.0f);
        float px = u * (float)(w - 1);
        float py = v * (float)(h - 1);
        int x0 = (int)px, y0 = (int)py;
        int x1 = std::min(x0 + 1, w - 1);
        int y1 = std::min(y0 + 1, h - 1);
        float fx = px - (float)x0, fy = py - (float)y0;
        int i00 = y0 * w + x0, i10 = y0 * w + x1;
        int i01 = y1 * w + x0, i11 = y1 * w + x1;
        float bx0 = b[i00] + (b[i10] - b[i00]) * fx;
        float bx1 = b[i01] + (b[i11] - b[i01]) * fx;
        outB = bx0 + (bx1 - bx0) * fy;
    }
};

static void textImageToFloatRgb(const juce::Image& img, FloatRgb& out)
{
    int w = img.getWidth(), h = img.getHeight();
    out.resize(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            juce::Colour c = img.getPixelAt(x, y);
            int i = y * w + x;
            out.r[i] = c.getFloatRed();
            out.g[i] = c.getFloatGreen();
            out.b[i] = c.getFloatBlue();
        }
}

// Box-filter downsample used to compute preview glow/bloom cheaply.
static void downsampleBox(const FloatRgb& src, FloatRgb& dst, int factor)
{
    if (factor < 1) factor = 1;
    if (src.w <= 0 || src.h <= 0) { dst.resize(0, 0); return; }
    if (factor <= 1) { dst = src; return; }
    int dw = (src.w + factor - 1) / factor;
    int dh = (src.h + factor - 1) / factor;
    dst.resize(dw, dh);
    for (int y = 0; y < dh; ++y)
        for (int x = 0; x < dw; ++x)
        {
            int y0 = y * factor, y1 = std::min(y0 + factor, src.h);
            int x0 = x * factor, x1 = std::min(x0 + factor, src.w);
            float r = 0, g = 0, b = 0;
            int count = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx)
                {
                    int i = sy * src.w + sx;
                    r += src.r[i]; g += src.g[i]; b += src.b[i];
                    ++count;
                }
            int i = y * dw + x;
            dst.r[i] = r / (float)count;
            dst.g[i] = g / (float)count;
            dst.b[i] = b / (float)count;
        }
}

// Persistent workers shared by every render (preview, export, other plugin
// instances). Starting and joining threads for each of the 5-6 passes in a
// frame cost more than the rows themselves at preview sizes. The caller always
// works on its own batch too, so a busy pool can never stall a render.
class RowThreadPool
{
public:
    static RowThreadPool& instance()
    {
        static RowThreadPool pool;
        return pool;
    }

    void run(const std::function<void(int)>& fn, int height, int numThreads)
    {
        auto batch = std::make_shared<Batch>();
        batch->fn = &fn;
        batch->height = height;
        batch->rowsPerChunk = (height + numThreads - 1) / numThreads;
        batch->chunks = (height + batch->rowsPerChunk - 1) / batch->rowsPerChunk;
        const int helpers = juce::jmin(batch->chunks - 1, maximumWorkers());
        {
            const std::lock_guard<std::mutex> lock(mutex);
            while ((int)workers.size() < helpers)
                workers.emplace_back([this] { workerLoop(); });
            for (int i = 0; i < helpers; ++i)
                queue.push_back(batch);
        }
        wake.notify_all();
        work(*batch);
        std::unique_lock<std::mutex> lock(batch->mutex);
        batch->finished.wait(lock, [&] { return batch->completed == batch->chunks; });
    }

    ~RowThreadPool()
    {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            quit = true;
        }
        wake.notify_all();
        for (auto& worker : workers)
            worker.join();
    }

private:
    struct Batch
    {
        const std::function<void(int)>* fn = nullptr;
        int height = 0, rowsPerChunk = 1, chunks = 0;
        std::atomic<int> nextChunk { 0 };
        std::mutex mutex;
        std::condition_variable finished;
        int completed = 0;
    };

    static int maximumWorkers()
    {
        return juce::jmax(1, (int)std::thread::hardware_concurrency() - 1);
    }

    // Claims chunks until none are left. A chunk is only claimed while the
    // caller is still waiting, so the caller's function is always alive.
    static void work(Batch& batch)
    {
        for (;;)
        {
            const int chunk = batch.nextChunk.fetch_add(1);
            if (chunk >= batch.chunks) return;
            const int start = chunk * batch.rowsPerChunk;
            const int end = std::min(start + batch.rowsPerChunk, batch.height);
            for (int row = start; row < end; ++row)
                (*batch.fn)(row);
            const std::lock_guard<std::mutex> lock(batch.mutex);
            if (++batch.completed == batch.chunks)
                batch.finished.notify_all();
        }
    }

    void workerLoop()
    {
        for (;;)
        {
            std::shared_ptr<Batch> batch;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return quit || !queue.empty(); });
                if (quit) return;
                batch = std::move(queue.front());
                queue.pop_front();
            }
            work(*batch);
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::shared_ptr<Batch>> queue;
    std::vector<std::thread> workers;
    bool quit = false;
};

template <typename RowFn>
static void runRowsParallel(const RowFn& fn, int height, int numThreads)
{
    if (numThreads < 2 || height < 2)
    {
        for (int py = 0; py < height; ++py)
            fn(py);
        return;
    }
    // Rows are independent, so any partition gives identical pixels.
    const std::function<void(int)> rowFunction = std::cref(fn);
    RowThreadPool::instance().run(rowFunction, height, numThreads);
}

// Box glow of 7x7 bilinear taps. Bilinear sampling factors into an x and a y
// interpolation with per-axis clamping, so the 49-tap grid is computed exactly
// as a 7-tap horizontal pass followed by a 7-tap vertical pass.
static void computeGlowFloat(const FloatRgb& src, FloatRgb& dst, float glowRadius, int numThreads)
{
    const int sw = src.w, sh = src.h;
    dst.resize(sw, sh);
    if (sw <= 0 || sh <= 0) return;

    struct Tap { int i0, i1; float f; };
    const auto makeTap = [](float coordinate, int size)
    {
        const float p = std::clamp(coordinate, 0.0f, 1.0f) * (float)(size - 1);
        const int i0 = (int)p;
        return Tap { i0, std::min(i0 + 1, size - 1), p - (float)i0 };
    };

    // Horizontal pass: for each source row and output column, the sum of the
    // 7 horizontal interpolations.
    std::vector<Tap> xTaps((size_t)sw * 7);
    for (int px = 0; px < sw; ++px)
        for (int i = -3; i <= 3; ++i)
            xTaps[(size_t)px * 7 + (size_t)(i + 3)] = makeTap((float)px / (float)sw + (float)i * glowRadius, sw);
    FloatRgb rows;
    rows.resize(sw, sh);
    runRowsParallel([&](int y)
    {
        const int off = y * sw;
        for (int px = 0; px < sw; ++px)
        {
            float sr = 0, sg = 0, sb = 0;
            for (int k = 0; k < 7; ++k)
            {
                const auto& tap = xTaps[(size_t)px * 7 + (size_t)k];
                const int a = off + tap.i0, b = off + tap.i1;
                sr += src.r[a] + (src.r[b] - src.r[a]) * tap.f;
                sg += src.g[a] + (src.g[b] - src.g[a]) * tap.f;
                sb += src.b[a] + (src.b[b] - src.b[a]) * tap.f;
            }
            rows.r[off + px] = sr; rows.g[off + px] = sg; rows.b[off + px] = sb;
        }
    }, sh, numThreads);

    // Vertical pass over the horizontal sums.
    runRowsParallel([&](int py)
    {
        Tap yTaps[7];
        for (int j = -3; j <= 3; ++j)
            yTaps[j + 3] = makeTap((float)py / (float)sh + (float)j * glowRadius, sh);
        const int off = py * sw;
        for (int px = 0; px < sw; ++px)
        {
            float sr = 0, sg = 0, sb = 0;
            for (const auto& tap : yTaps)
            {
                const int a = tap.i0 * sw + px, b = tap.i1 * sw + px;
                sr += rows.r[a] + (rows.r[b] - rows.r[a]) * tap.f;
                sg += rows.g[a] + (rows.g[b] - rows.g[a]) * tap.f;
                sb += rows.b[a] + (rows.b[b] - rows.b[a]) * tap.f;
            }
            dst.r[off + px] = sr / 49.0f;
            dst.g[off + px] = sg / 49.0f;
            dst.b[off + px] = sb / 49.0f;
        }
    }, sh, numThreads);
}

static void computeBloomFloat(const FloatRgb& src, FloatRgb& dst, float bloomRadius, int numThreads)
{
    int sw = src.w, sh = src.h;
    float bw[7], bsum = 0;
    for (int i = -3; i <= 3; ++i) { bw[i + 3] = std::exp(-0.5f * (float)i * (float)i / 2.25f); bsum += bw[i + 3]; }

    FloatRgb tmp;
    tmp.resize(sw, sh);

    runRowsParallel([&](int py)
    {
        float v = (float)py / (float)sh;
        int off = py * sw;
        for (int px = 0; px < sw; ++px)
        {
            float u = (float)px / (float)sw;
            float sr = 0, sg = 0, sb = 0;
            for (int i = -3; i <= 3; ++i)
            {
                float cr, cg, cb;
                src.sampleBilinear(u + (float)i * bloomRadius, v, cr, cg, cb);
                float w = bw[i + 3];
                sr += cr * w; sg += cg * w; sb += cb * w;
            }
            tmp.r[off + px] = sr / bsum;
            tmp.g[off + px] = sg / bsum;
            tmp.b[off + px] = sb / bsum;
        }
    }, sh, numThreads);

    dst.resize(sw, sh);

    runRowsParallel([&](int py)
    {
        float v = (float)py / (float)sh;
        int off = py * sw;
        for (int px = 0; px < sw; ++px)
        {
            float u = (float)px / (float)sw;
            float sr = 0, sg = 0, sb = 0;
            for (int j = -3; j <= 3; ++j)
            {
                float cr, cg, cb;
                tmp.sampleBilinear(u, v + (float)j * bloomRadius * 0.7f, cr, cg, cb);
                float w = bw[j + 3];
                sr += cr * w; sg += cg * w; sb += cb * w;
            }
            dst.r[off + px] = sr / bsum;
            dst.g[off + px] = sg / bsum;
            dst.b[off + px] = sb / bsum;
        }
    }, sh, numThreads);
}

juce::Font CrtRenderer::createTextFont(const CrtParams& params, float fontSize)
{
    const auto custom = params.fontChoice >= 6 ? currentCustomFont() : nullptr;
    auto font = custom != nullptr
        ? getCustomFont(*custom, fontSize)
        : juce::Font(juce::FontOptions(getFontName(params.fontChoice), fontSize, juce::Font::plain));
    font.setHorizontalScale(1.0f + params.tracking * 0.005f);
    return font;
}

juce::Image CrtRenderer::renderTextToImage(const juce::String& text, int width, int height,
                                             const CrtParams& params)
{
    juce::Image img(juce::Image::ARGB, width, height, true);
    juce::Graphics g(img);
    g.fillAll(juce::Colours::black);

    if (text.isNotEmpty())
    {
        float fontSize = params.textSize * ((float)height / 700.0f);
        const auto font = createTextFont(params, fontSize);
        g.setFont(font);
        float tb = juce::jmax(0.1f, params.textBrightness);
        g.setColour(juce::Colours::white.withAlpha(tb));

        // Handle line spacing for multiline text
        auto lines = juce::StringArray::fromLines(text);
        if (lines.size() > 1 && std::abs(params.lineSpacing - 1.0f) > 0.01f)
        {
            float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
            float startY = (float)height * 0.5f - totalHeight * 0.5f;
            float lineH = fontSize * params.lineSpacing;
            for (int i = 0; i < lines.size(); ++i)
            {
                float y = startY + (float)i * lineH;
                g.drawText(lines[i], 0, (int)y, width, (int)lineH,
                           juce::Justification::centred, false);
            }
        }
        else
        {
            g.drawText(text, img.getBounds(), juce::Justification::centred, false);
        }
    }

    return img;
}

void CrtRenderer::paintSoftware(juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    if (bounds.isEmpty()) return;

    g.fillAll(juce::Colours::black);

    // Hand the render to the background thread; the UI thread only blits the
    // latest frame, so heavy software rendering can't block slider drags.
    requestRender();

    juce::Image frameToDraw;
    {
        juce::CriticalSection::ScopedLockType lock(frameLock);
        frameToDraw = cachedFrame;
    }

    if (frameToDraw.isValid())
    {
        g.setOpacity(1.0f);
        g.drawImage(frameToDraw, bounds.toFloat());
    }
}

void CrtRenderer::renderSoftwareFrame(juce::Graphics& g, int width, int height,
                                       double timeSeconds, const juce::String& text,
                                       const CrtParams& params,
                                       float bass, float mid, float treble,
                                       float previewQuality,
                                       int maxThreads,
                                       bool useTextCache,
                                       const LyricRenderContext& context)
{
    juce::Rectangle<int> bounds(0, 0, width, height);
    if (bounds.isEmpty()) return;

    if (params.blendBank != nullptr)
    {
        const auto segment = PresetBlend::resolve(params);
        const float position = segment.fraction;
        // Ease both ends so automation can park on a verse/chorus slot without
        // a hard velocity change. No time-based smoothing: seeking is exact.
        const float eased = position * position * position * (position * (position * 6.0f - 15.0f) + 10.0f);
        const auto render = [&](juce::Graphics& target, const CrtParams& look)
        {
            renderSoftwareFrame(target, width, height, context.timed ? context.timelineTime : timeSeconds, text, look,
                                bass, mid, treble, previewQuality, maxThreads, useTextCache, context);
        };
        if (position <= 0.0f || position >= 1.0f
            || (segment.transition == PresetTransition::blend && segment.first == segment.second))
        {
            render(g, position >= 1.0f ? segment.second : segment.first);
            return;
        }
        if (segment.transition == PresetTransition::blend && segment.first.fontChoice == segment.second.fontChoice)
        {
            render(g, PresetBlend::interpolate(segment.first, segment.second, eased));
            return;
        }

        juce::Image first(juce::Image::ARGB, width, height, true);
        juce::Image second(juce::Image::ARGB, width, height, true);
        auto firstLook = segment.first, secondLook = segment.second;
        if (segment.transition == PresetTransition::blend)
        {
            // Fonts cannot interpolate numerically; dissolve glyphs while all
            // numeric settings still move continuously between the two looks.
            firstLook = secondLook = PresetBlend::interpolate(segment.first, segment.second, eased);
            firstLook.fontChoice = segment.first.fontChoice;
            secondLook.fontChoice = segment.second.fontChoice;
        }
        { juce::Graphics target(first); render(target, firstLook); }
        { juce::Graphics target(second); render(target, secondLook); }
        if (segment.transition == PresetTransition::swipe)
        {
            // A weighted push: accelerate, carry through, then gently settle.
            const int displacement = juce::roundToInt(eased * (float)width);
            g.drawImageAt(first, -displacement, 0);
            g.drawImageAt(second, width - displacement, 0);
        }
        else if (segment.transition == PresetTransition::blend)
        {
            g.drawImageAt(first, 0, 0);
            const juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(eased);
            g.drawImageAt(second, 0, 0);
        }
        else
        {
            // The two looks crossfade underneath a detuned channel: faint snow
            // over the whole frame, with fully opaque static only in glitched
            // horizontal bars. Everything is seeded from song time so preview,
            // export and a seek back to the same frame agree.
            const double timeline = context.timed ? context.timelineTime : timeSeconds;
            const auto tick = (uint32_t)std::fmod(std::abs(timeline) * 30.0, 4294967295.0);
            const float envelope = std::sin(position * juce::MathConstants<float>::pi);
            const float snow = 0.16f * juce::jmin(1.0f, envelope * 4.0f);
            const float barChance = 0.34f * envelope * std::sqrt(envelope);
            const auto hash = [](uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15;
                                               v *= 0x846ca68bU; return v ^ (v >> 16); };
            const juce::Image::BitmapData firstPixels(first, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData secondPixels(second, juce::Image::BitmapData::readOnly);
            juce::Image channel(juce::Image::ARGB, width, height, true);
            juce::Image::BitmapData pixels(channel, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < height; ++y)
            {
                const int referenceY = y * 720 / height;
                // Bars are built from uneven row bands; neighbouring hits merge
                // into thicker tears. Some only cover part of the scanline.
                const uint32_t band = (uint32_t)(referenceY / (18 + (int)(hash(tick * 7919U) % 30U)));
                const auto barSeed = hash(band * 2654435761U ^ tick);
                const bool bar = (float)(barSeed % 1000U) / 1000.0f < barChance;
                const int barStart = bar && (barSeed & 0x10000U) ? (int)((barSeed >> 20) % (uint32_t)width) : 0;
                const int barEnd = bar ? ((barSeed & 0x20000U) ? juce::jmin(width, barStart + width / 3
                                              + (int)((barSeed >> 8) % (uint32_t)juce::jmax(1, width / 2))) : width) : 0;
                const int shift = juce::roundToInt(((int)(hash((uint32_t)(referenceY / 14) ^ tick) % 101) - 50)
                                                       * envelope * width / (bar ? 400.0f : 1000.0f));
                for (int x = 0; x < width; ++x)
                {
                    const auto seed = hash((uint32_t)(x * 1280 / width) + (uint32_t)referenceY * 1280U + tick * 1664525U);
                    const float noise = (float)(seed & 255U) / 255.0f;
                    const auto colour = juce::Colour::fromFloatRGBA(noise, noise, noise, 1.0f);
                    if (x >= barStart && x < barEnd)
                    {
                        pixels.setPixelColour(x, y, colour);
                        continue;
                    }
                    const int sourceX = (x + shift + width) % width;
                    const auto scene = firstPixels.getPixelColour(sourceX, y)
                                           .interpolatedWith(secondPixels.getPixelColour(sourceX, y), eased);
                    pixels.setPixelColour(x, y, scene.interpolatedWith(colour, snow));
                }
            }
            g.drawImageAt(channel, 0, 0);
        }
        return;
    }

    const bool materialOnly = params.effects.inkAmount >= 1.0f || params.effects.cutAmount >= 1.0f;
    float t = (float)((params.effects.inkAmount > 0.0f || params.effects.cutAmount > 0.0f) && context.timed
                       ? context.timelineTime : timeSeconds);

    // The preview's raster dimensions have already been reduced by this scale.
    // Quality changes the sampling budget, never the position or footprint of
    // an effect. Export uses 1.0 and retains the full-resolution appearance.
    const float quality = juce::jlimit(0.05f, 1.0f, previewQuality);
    bool preview = quality < 0.999f;
    int blurDown = 1;
    if (preview)
    {
        // Do not shrink an already-small preview into a handful of blur pixels.
        const int maxDownsample = juce::jmax(1, juce::jmin(width, height) / 64);
        blurDown = juce::jlimit(1, maxDownsample, juce::roundToInt(1.0f / quality));
    }

    // Apply per-band sensitivity and spectrum influence
    float adjBass = bass * params.bassSens;
    float adjMid = mid * params.midSens;
    float adjTreble = treble * params.trebleSens;
    float specBass = adjBass + (1.0f - adjBass) * (1.0f - params.spectrumInfluence);
    float specMid = adjMid + (1.0f - adjMid) * (1.0f - params.spectrumInfluence);
    float specTreble = adjTreble + (1.0f - adjTreble) * (1.0f - params.spectrumInfluence);

    int numThreads = (int)std::thread::hardware_concurrency();
    if (numThreads < 1) numThreads = 4;
    if (maxThreads > 0) numThreads = juce::jmin(numThreads, maxThreads);

    // Text layer cache (used by export): the shadow + text rasterization only
    // depends on text, params and size - not on time or audio. Reuse it while
    // nothing changed so consecutive frames skip font rendering + shadow blur.
    // Each exporter/preview worker gets an independent cache. Plugin instances
    // can render concurrently in one DAW process without racing over a single
    // global text buffer.
    static thread_local juce::String cacheText;
    static thread_local CrtParams cacheParams;
    static thread_local int cacheW = 0, cacheH = 0;
    static thread_local float cacheQuality = 1.0f;
    static thread_local FloatRgb cacheShadowRgb;
    static thread_local FloatRgb cacheTextRgb;
    static thread_local bool cacheNeedShadow = false;
    static thread_local bool cacheValid = false;
    static thread_local juce::String cacheFontKey;
    const auto customFont = params.fontChoice >= 6 ? currentCustomFont() : nullptr;
    const juce::String fontKey = customFont != nullptr ? customFont->key : juce::String();

    bool cacheHit = useTextCache && cacheValid
                    && cacheFontKey == fontKey
                    && cacheW == width && cacheH == height
                    && cacheQuality == quality
                    && cacheText == text
                    && cacheParams == params;

    bool needShadow = !materialOnly && params.shadowBrightness > 0.01f;
    FloatRgb shadowRgb;
    FloatRgb textRgb;

    if (materialOnly)
    {
        // Materials have their own cached coverage/distance fields. Avoid the legacy
        // text, shadow and light passes when the CRT contribution is zero.
    }
    else if (cacheHit)
    {
        textRgb = cacheTextRgb;
        needShadow = cacheNeedShadow;
        if (needShadow)
            shadowRgb = cacheShadowRgb;
    }
    else
    {
        // Render shadow text if needed
        if (needShadow)
        {
            juce::Image shadowImg(juce::Image::ARGB, width, height, true);
            {
                juce::Graphics sg(shadowImg);
                sg.fillAll(juce::Colours::black);
                // Offsets are full-quality output pixels. Leaving them as raw
                // reduced-raster pixels made the shadow drift away from the
                // lyric when the preview was enlarged back to its display size.
                sg.addTransform(juce::AffineTransform::translation(
                    params.shadowOffsetX * quality, params.shadowOffsetY * quality));
                if (text.isNotEmpty())
                {
                    float fontSize = params.textSize * ((float)height / 700.0f);
                    sg.setFont(createTextFont(params, fontSize));
                    sg.setColour(juce::Colours::white.withAlpha(params.shadowBrightness));
                    auto lines = juce::StringArray::fromLines(text);
                    if (lines.size() > 1 && std::abs(params.lineSpacing - 1.0f) > 0.01f)
                    {
                        float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
                        float startY = (float)height * 0.5f - totalHeight * 0.5f;
                        float lineH = fontSize * params.lineSpacing;
                        for (int i = 0; i < lines.size(); ++i)
                        {
                            float ly = startY + (float)i * lineH;
                            sg.drawText(lines[i], 0, (int)ly, width, (int)lineH,
                                        juce::Justification::centred, false);
                        }
                    }
                    else
                    {
                        sg.drawText(text, juce::Rectangle<int>(0, 0, width, height),
                                    juce::Justification::centred, false);
                    }
                }
            }
            textImageToFloatRgb(shadowImg, shadowRgb);
            // A soft shadow must remain soft at lower quality; omitting this
            // pass made it look like a second, bent copy of the lyric.
            if (params.shadowBlur > 0.5f)
            {
                FloatRgb blurred;
                float blurRad = params.shadowBlur * 0.01f;
                if (blurDown > 1)
                {
                    FloatRgb smallShadow;
                    downsampleBox(shadowRgb, smallShadow, blurDown);
                    computeGlowFloat(smallShadow, blurred, blurRad, numThreads);
                }
                else
                {
                    computeGlowFloat(shadowRgb, blurred, blurRad, numThreads);
                }
                shadowRgb = blurred;
            }
        }

        juce::Image textImg = renderTextToImage(text, width, height, params);
        textImageToFloatRgb(textImg, textRgb);

        if (useTextCache)
        {
            cacheValid = true;
            cacheFontKey = fontKey;
            cacheText = text;
            cacheParams = params;
            cacheW = width;
            cacheH = height;
            cacheQuality = quality;
            cacheTextRgb = textRgb;
            cacheNeedShadow = needShadow;
            if (needShadow)
                cacheShadowRgb = shadowRgb;
        }
    }

    float glowRadius = params.glow * 0.015f * (1.0f + specBass * params.sensitivity);
    float bloomRadius = params.bloom * 0.03f;
    float glowMul = params.glow * 3.0f * (1.0f + specMid * params.sensitivity);
    float bloomMul = params.bloom * 3.0f * (1.0f + specTreble * params.sensitivity);
    bool needGlow = !materialOnly && params.glow > 0.01f;
    bool needBloom = !materialOnly && params.bloom > 0.01f;

    FloatRgb glowRgb, bloomRgb;
    if (needGlow || needBloom)
    {
        if (preview && blurDown > 1)
        {
            // Cheap preview: blur a downsampled copy, then bilinear-upsample when
            // sampled in the main loop. Radii are normalized UV distances, not
            // pixels, so downsampling must not divide them a second time.
            FloatRgb smallTextRgb;
            downsampleBox(textRgb, smallTextRgb, blurDown);
            if (needGlow)   computeGlowFloat(smallTextRgb, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(smallTextRgb, bloomRgb, bloomRadius, numThreads);
        }
        else
        {
            if (needGlow)   computeGlowFloat(textRgb, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(textRgb, bloomRgb, bloomRadius, numThreads);
        }
    }

    // Camera transform precomputes
    float camAngle = params.cameraRotation * 3.14159265f / 180.0f;
    float camCos = std::cos(camAngle);
    float camSin = std::sin(camAngle);
    bool needCamRot = std::abs(params.cameraRotation) > 0.1f;
    bool needCamZoom = std::abs(params.cameraZoom - 1.0f) > 0.01f;

    const auto& effects = params.effects;
    const MaterialPalette palette(params.textHue, params.textSaturation, effects);
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    const float prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f;
    const float prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f;
    const float echoOffset = effects.echoSpread * 0.12f;
    const float gradientAngle = juce::degreesToRadians(effects.gradientAngle);
    const float gradientX = std::cos(gradientAngle);
    const float gradientY = std::sin(gradientAngle);
    float backdropR1, backdropG1, backdropB1, backdropR2, backdropG2, backdropB2;
    hwHsv2rgb(effects.gradientHue / 360.0f, 0.72f, 0.16f,
              backdropR1, backdropG1, backdropB1);
    hwHsv2rgb(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f, 0.65f, 0.55f,
              backdropR2, backdropG2, backdropB2);
    const float exposureGain = std::exp2(effects.gradeExposure);
    const bool needGrade = effects.gradeExposure != 0.0f || effects.gradeContrast != 1.0f
                       || effects.gradeSaturation != 1.0f || effects.gradeWarmth != 0.0f;
    const int letterboxPixels = juce::roundToInt(effects.letterboxAmount * height);

    std::unique_ptr<InkBloomFrame> ink;
    std::unique_ptr<CutPaperStageFrame> cutPaper;
    if (effects.inkAmount > 0.0f || effects.cutAmount > 0.0f)
    {
        const auto materialFont = currentCustomFont();
        const auto materialFontKey = materialFont != nullptr ? materialFont->key : juce::String();
        if (effects.inkAmount > 0.0f && effects.cutAmount < 1.0f)
            ink = std::make_unique<InkBloomFrame>(text, params, context, width, height,
                                                 bass, treble, materialFontKey);
        if (effects.cutAmount > 0.0f)
            cutPaper = std::make_unique<CutPaperStageFrame>(text, params, context, width, height,
                                                           bass, treble, materialFontKey);
    }

    juce::Image outputImg(juce::Image::ARGB, width, height, true);
    {
        juce::Image::BitmapData outBitmap(outputImg, juce::Image::BitmapData::writeOnly);

        float shakeAmt = params.shake * specBass * params.sensitivity * 0.006f;
        float sinShake = std::sin(t * 47.0f) * shakeAmt;
        float cosShake = std::cos(t * 31.0f) * shakeAmt;
        float chromaticOffset = params.chromatic * 0.008f * (1.0f + specBass * params.sensitivity * 0.5f);
        float scanPow = 1.8f - params.scanlines * 1.5f;
        float noiseMix = params.noise * 0.5f;
        float noiseCell = preview ? juce::jmax(1.0f, 1.0f / quality) : 1.0f;
        float bassMul = 1.0f + specBass * params.sensitivity * 0.2f;
        float finalMul = params.opacity * params.textBrightness * 1.25f;
        bool needChromatic = params.chromatic > 0.005f || effects.prismAmount > 0.001f;
        bool needScanlines = params.scanlines > 0.005f;
        bool needNoise = params.noise > 0.005f;
        bool needStatic = params.crtStatic > 0.01f;

        auto processRow = [&](int py)
        {
            if (py < letterboxPixels || py >= height - letterboxPixels)
            {
                for (int px = 0; px < width; ++px)
                    outBitmap.setPixelColour(px, py, palette.backgroundColour());
                return;
            }
            const float baseV = (float)py / (float)height + cosShake;
            for (int px = 0; px < width; ++px)
            {
                float u = (float)px / (float)width + sinShake;
                float v = baseV;

                // Camera zoom
                if (needCamZoom)
                {
                    u = 0.5f + (u - 0.5f) / params.cameraZoom;
                    v = 0.5f + (v - 0.5f) / params.cameraZoom;
                }

                // Camera rotation
                if (needCamRot)
                {
                    float cu = u - 0.5f;
                    float cv = v - 0.5f;
                    u = 0.5f + cu * camCos - cv * camSin;
                    v = 0.5f + cu * camSin + cv * camCos;
                }

                float colorR = 0.0f, colorG = 0.0f, colorB = 0.0f;
                if (!materialOnly)
                {
                    float warpedU, warpedV;
                    hwCrtWarp(u, v, params.warp, warpedU, warpedV);

                    if (!ink && !cutPaper && (warpedU < 0.0f || warpedU > 1.0f || warpedV < 0.0f || warpedV > 1.0f))
                    {
                        outBitmap.setPixelColour(px, py, palette.backgroundColour());
                        continue;
                    }

                    // Sample shadow first (behind text)
                    if (needShadow)
                    {
                        float sr, sg, sb;
                        shadowRgb.sampleBilinear(warpedU, warpedV, sr, sg, sb);
                        colorR = sr;
                        colorG = sg;
                        colorB = sb;
                    }
                    else
                    {
                        colorR = colorG = colorB = 0.0f;
                    }

                    // Add main text on top
                    float tr, tg, tb;
                    if (needChromatic)
                    {
                        textRgb.sampleBilinearR(warpedU + chromaticOffset + prismX, warpedV + prismY, tr);
                        textRgb.sampleBilinearG(warpedU, warpedV, tg);
                        textRgb.sampleBilinearB(warpedU - chromaticOffset - prismX, warpedV - prismY, tb);
                    }
                    else
                    {
                        textRgb.sampleBilinear(warpedU, warpedV, tr, tg, tb);
                    }
                    // Additive blend text on top of shadow
                    colorR += tr;
                    colorG += tg;
                    colorB += tb;

                    // Spatial echoes need no previous-frame state, so seeking and
                    // offline rendering always produce the same layered result.
                    float echoR = 0.0f, echoG = 0.0f, echoB = 0.0f;
                    if (effects.echoAmount > 0.001f)
                    {
                        float first, second;
                        textRgb.sampleBilinearG(warpedU - echoOffset, warpedV - echoOffset * 0.22f, first);
                        textRgb.sampleBilinearG(warpedU + echoOffset * 0.72f, warpedV + echoOffset * 0.16f, second);
                        const float amount = effects.echoAmount * params.opacity * params.textBrightness;
                        echoR = (first * 0.30f + second * 0.85f) * amount;
                        echoG = (first * 0.65f + second * 0.25f) * amount;
                        echoB = (first * 0.95f + second * 0.70f) * amount;
                    }

                    if (needScanlines)
                    {
                        float scanline = std::sin(warpedV * (float)height * 1.5f) * 0.5f + 0.5f;
                        scanline = std::pow(scanline, scanPow);
                        float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
                        colorR *= scanMix;
                        colorG *= scanMix;
                        colorB *= scanMix;
                        float fl = std::sin(t * 120.0f + warpedV * 200.0f) * 0.004f * params.scanlines;
                        colorR += fl;
                        colorG += fl;
                        colorB += fl;
                    }

                    if (needGlow)
                    {
                        float gr, gg, gb;
                        glowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
                        colorR += gr * glowMul;
                        colorG += gg * glowMul;
                        colorB += gb * glowMul;
                    }

                    if (needBloom)
                    {
                        float br, bg, bb;
                        bloomRgb.sampleBilinear(warpedU, warpedV, br, bg, bb);
                        colorR += br * bloomMul;
                        colorG += bg * bloomMul;
                        colorB += bb * bloomMul;
                    }

                    if (needNoise)
                    {
                        float n1 = hwNoise2dQ(warpedU * (float)width * 0.5f + t * 10.0f,
                                              warpedV * (float)height * 0.5f + t * 10.0f, noiseCell);
                        float n2 = hwNoise2dQ(warpedU * (float)width - t * 7.0f,
                                              warpedV * (float)height - t * 7.0f, noiseCell);
                        float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
                        colorR = colorR * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorG = colorG * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorB = colorB * (1.0f - noiseMix) + noiseVal * noiseMix;
                    }

                    if (needStatic)
                    {
                        float csn1 = hwNoise2dQ(warpedU * (float)width * 0.3f + t * 3.0f,
                                                warpedV * (float)height * 0.3f + t * 5.0f, noiseCell);
                        float csn2 = hwNoise2dQ(warpedU * (float)width * 0.7f + t * 11.0f,
                                                warpedV * (float)height * 0.7f + t * 13.0f, noiseCell);
                        float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
                        float textMask = colorR > colorG ? (colorR > colorB ? colorR : colorB) : (colorG > colorB ? colorG : colorB);
                        float staticMix = params.crtStatic * (1.0f - textMask * 0.8f);
                        colorR = colorR * (1.0f - staticMix) + staticColor * staticMix;
                        colorG = colorG * (1.0f - staticMix) + staticColor * staticMix;
                        colorB = colorB * (1.0f - staticMix) + staticColor * staticMix;
                    }

                    float vigU = warpedU - 0.5f;
                    float vigV = warpedV - 0.5f;
                    float vignette = 1.0f - std::sqrt(vigU * vigU + vigV * vigV) * 1.3f;
                    vignette = std::clamp(vignette, 0.0f, 1.0f);
                    vignette *= vignette;
                    colorR *= vignette;
                    colorG *= vignette;
                    colorB *= vignette;

                    colorR *= bassMul;
                    colorG *= bassMul;
                    colorB *= bassMul;

                    float bgMask = 1.0f - (colorR > colorG ? (colorR > colorB ? colorR : colorB) : (colorG > colorB ? colorG : colorB));
                    if (bgMask > 0.01f)
                    {
                        colorR += bgMask * params.bgBrightness * 3.0f;
                        colorG += bgMask * params.bgBrightness * 3.0f;
                        colorB += bgMask * params.bgBrightness * 3.0f;
                    }

                    colorR *= finalMul;
                    colorG *= finalMul;
                    colorB *= finalMul;

                    colorR += echoR;
                    colorG += echoG;
                    colorB += echoB;

                    if (effects.gradientAmount > 0.001f)
                    {
                        const float blend = juce::jlimit(0.0f, 1.0f,
                            (warpedU - 0.5f) * gradientX + (warpedV - 0.5f) * gradientY + 0.5f);
                        const float coverage = (1.0f - juce::jlimit(0.0f, 1.0f,
                            juce::jmax(colorR, juce::jmax(colorG, colorB)))) * effects.gradientAmount;
                        colorR += (backdropR1 + (backdropR2 - backdropR1) * blend) * coverage;
                        colorG += (backdropG1 + (backdropG2 - backdropG1) * blend) * coverage;
                        colorB += (backdropB1 + (backdropB2 - backdropB1) * blend) * coverage;
                    }

                    // Color tint: blend toward sepia/cool tint
                    if (params.colorTint > 0.001f)
                    {
                        float warmR = 1.0f, warmG = 0.87f, warmB = 0.68f;
                        float coolR = 0.68f, coolG = 0.85f, coolB = 1.0f;
                        float tR = warmR + (coolR - warmR) * params.colorTint;
                        float tG = warmG + (coolG - warmG) * params.colorTint;
                        float tB = warmB + (coolB - warmB) * params.colorTint;
                        float luma = colorR * 0.299f + colorG * 0.587f + colorB * 0.114f;
                        float tintAmt = params.colorTint * 0.3f;
                        colorR = colorR * (1.0f - tintAmt) + luma * tR * tintAmt;
                        colorG = colorG * (1.0f - tintAmt) + luma * tG * tintAmt;
                        colorB = colorB * (1.0f - tintAmt) + luma * tB * tintAmt;
                    }

                    // Light leak
                    if (params.lightLeak > 0.001f)
                    {
                        float leakR, leakG, leakB;
                        hwHsv2rgb(params.lightLeakHue / 360.0f, 0.8f, 1.0f, leakR, leakG, leakB);
                        // Radial gradient from top-right corner
                        float dx = warpedU - 1.0f;
                        float dy = warpedV - 0.0f;
                        float dist = std::sqrt(dx * dx + dy * dy);
                        float leakMask = 1.0f - std::clamp(dist * 1.5f, 0.0f, 1.0f);
                        leakMask *= leakMask;
                        // Also add a smaller leak from bottom-left
                        float dx2 = warpedU - 0.0f;
                        float dy2 = warpedV - 1.0f;
                        float dist2 = std::sqrt(dx2 * dx2 + dy2 * dy2);
                        float leakMask2 = 1.0f - std::clamp(dist2 * 2.0f, 0.0f, 1.0f);
                        leakMask2 *= leakMask2 * 0.5f;
                        float totalLeak = (leakMask + leakMask2) * params.lightLeak;
                        colorR += leakR * totalLeak;
                        colorG += leakG * totalLeak;
                        colorB += leakB * totalLeak;
                    }

                    // Film grain
                    if (params.filmGrain > 0.001f)
                    {
                        float grain = (hwNoise2dQ((float)px * 0.5f + t * 100.0f, (float)py * 0.5f + t * 73.0f, noiseCell) - 0.5f) * params.filmGrain * 0.4f;
                        colorR += grain;
                        colorG += grain;
                        colorB += grain;
                    }

                }

                const auto baseColour = palette.mapCoverage(colorR, colorG, colorB);
                colorR = baseColour[0]; colorG = baseColour[1]; colorB = baseColour[2];

                // Ink is pigment on the shared background, not another light
                // added to the CRT. Keep camera framing, then grade/frame the
                // blended material through the same path as every other look.
                if (ink)
                {
                    const auto inkColour = ink->sample(u, v, (float)px / width, (float)py / height);
                    colorR = colorR * (1.0f - effects.inkAmount) + inkColour[0] * effects.inkAmount;
                    colorG = colorG * (1.0f - effects.inkAmount) + inkColour[1] * effects.inkAmount;
                    colorB = colorB * (1.0f - effects.inkAmount) + inkColour[2] * effects.inkAmount;
                }

                if (cutPaper)
                {
                    const auto paperColour = cutPaper->sample(u, v, (float)px / width, (float)py / height);
                    colorR = colorR * (1.0f - effects.cutAmount) + paperColour[0] * effects.cutAmount;
                    colorG = colorG * (1.0f - effects.cutAmount) + paperColour[1] * effects.cutAmount;
                    colorB = colorB * (1.0f - effects.cutAmount) + paperColour[2] * effects.cutAmount;
                }

                if (effects.vignetteAmount > 0.001f)
                {
                    const float x = (float)px / width - 0.5f;
                    const float y = (float)py / height - 0.5f;
                    const float edge = juce::jlimit(0.0f, 1.0f, (x * x + y * y) * 2.0f);
                    const float shading = 1.0f - effects.vignetteAmount * edge * edge;
                    colorR = palette.background[0] + (colorR - palette.background[0]) * shading;
                    colorG = palette.background[1] + (colorG - palette.background[1]) * shading;
                    colorB = palette.background[2] + (colorB - palette.background[2]) * shading;
                }

                if (needGrade)
                {
                    colorR *= exposureGain * (1.0f + effects.gradeWarmth * 0.25f);
                    colorG *= exposureGain;
                    colorB *= exposureGain * (1.0f - effects.gradeWarmth * 0.25f);
                    const float luma = colorR * 0.2126f + colorG * 0.7152f + colorB * 0.0722f;
                    const auto grade = [&](float channel)
                    {
                        const float saturated = luma + (channel - luma) * effects.gradeSaturation;
                        return (saturated - 0.18f) * effects.gradeContrast + 0.18f;
                    };
                    colorR = grade(colorR);
                    colorG = grade(colorG);
                    colorB = grade(colorB);
                }

                uint8_t or_ = (uint8_t)(std::clamp(colorR, 0.0f, 1.0f) * 255.0f);
                uint8_t og   = (uint8_t)(std::clamp(colorG, 0.0f, 1.0f) * 255.0f);
                uint8_t ob   = (uint8_t)(std::clamp(colorB, 0.0f, 1.0f) * 255.0f);
                outBitmap.setPixelColour(px, py, juce::Colour(or_, og, ob));
            }
        };

        runRowsParallel(processRow, height, numThreads);
    }

    g.setOpacity(1.0f);
    g.drawImage(outputImg, bounds.toFloat());
}
