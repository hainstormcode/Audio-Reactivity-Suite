# LyricVST — Full Handoff Document

## Project Overview
A JUCE-based VST3/AU plugin that displays lyric text on a CRT-styled preview with audio-reactive visuals, allows recording timing via down arrow during playback, and exports video via FFmpeg. Built with C++20, JUCE 8.0.6, and Homebrew FFmpeg 8.1.2 on macOS 26.

---

## Project Structure

```
lyric_vst/
├── CMakeLists.txt
├── plan.md
├── HANDOFF.md
└── Source/
    ├── PluginProcessor.h / .cpp
    ├── PluginEditor.h / .cpp
    ├── CrtRenderer.h / .cpp
    ├── LyricManager.h / .cpp
    ├── AudioAnalyzer.h / .cpp
    ├── TimelineComponent.h / .cpp
    ├── LyricLineEditor.h / .cpp
    ├── PropertyInspector.h / .cpp
    ├── ExportPanel.h / .cpp
    ├── VideoExporter.h / .cpp
    ├── PresetManager.h / .cpp
    └── ResonanceEngine.h / .cpp
```

---

## Build System (CMakeLists.txt)

- **CMake 3.22+**, policy CMP0177 NEW, `LANGUAGES C CXX`, C++20
- **JUCE 8.0.6** via `FetchContent` (JUCE 7 did not compile on macOS 26)
- **Plugin formats:** VST3 + AU
- **Plugin identity:** Company "Hainstorm" (HAIN), Plugin "LYRC"
- `EDITOR_WANTS_KEYBOARD_FOCUS TRUE`, `NEEDS_MIDI_INPUT TRUE`, `COPY_PLUGIN_AFTER_BUILD TRUE`
- **FFmpeg linking:** `pkg-config` for libavcodec, libavformat, libswscale, libavutil. `find_library` resolves full paths. Linked to all format targets via foreach loop.
- **JUCE modules:** `juce_audio_utils`, `juce_audio_processors`, `juce_gui_extra`, `juce_dsp`, `juce_opengl`
- **Compile defs:** `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_VST3_CAN_REPLACE_VST2=0`
- Installed to: `~/Library/Audio/Plug-Ins/VST3/` and `~/Library/Audio/Plug-Ins/Components/`

---

## CrtRenderer — The Rendering Engine

### CrtParams struct (43 fields)
```cpp
struct CrtParams {
    // Original 17
    float glow, bloom, scanlines, warp, noise, chromatic, bgBrightness;
    float textSize, opacity, shake, sensitivity, crtStatic, staticBrightness, textBrightness;
    int fontChoice;        // 0-5 = built-in, 6+ = custom from file
    float textHue, textSaturation;

    // V2 activated stubs (12)
    float bgRotation, bgScale, bgBlur;
    float tracking, kerning;
    float cameraZoom, cameraRotation;
    float spectrumInfluence;
    float bassSens, midSens, trebleSens;
    float colorTint;

    // V2 new effects (13)
    float shadowOffsetX, shadowOffsetY;
    float shadowBlur, shadowBrightness;
    float filmGrain;
    float lightLeak, lightLeakHue;
    float bgGradientAngle;
    float bgColor1Hue, bgColor1Sat;
    float bgColor2Hue, bgColor2Sat;
    float lineSpacing;

    // V2 resonance (5)
    float resonanceAmount, resonanceNodeSize, resonanceLineWidth;
    float resonanceSpring, resonanceDamping;
};
```

### Architecture
- Inherits: `juce::Component`, `juce::OpenGLRenderer`, `juce::Timer`
- Timer at 15 Hz calls `repaint()` -> `paint()` -> `paintSoftware()`
- `openGLContext` is a public member
- **paint() always calls paintSoftware()**. The GLSL path exists but is NOT used for display.
- `renderScale = 0.5f` (default) — preview renders at 50% resolution, adjustable via settings panel (0.25-1.0)
- `lastRenderWidth`/`lastRenderHeight` stored for resonance overlay scaling

### Software Renderer — renderSoftwareFrame() (static method)
**This is the critical code.** Static method, called by BOTH preview and export.

Per-pixel pipeline order:
1. UV from pixel coords
2. Camera zoom (scales UV)
3. Camera rotation (rotates UV)
4. Tracking (stretches UV horizontally)
5. CRT warp (barrel distortion)
6. Shadow sample (offset + blur + brightness)
7. Text sample (additive on shadow)
8. Scanlines
9. Glow/bloom (7x7 box blur + separable Gaussian in float domain)
10. Noise (hwNoise2d)
11. CRT static
12. Vignette
13. Bass multiplier (brightness boost)
14. Background gradient (two-color at configurable angle, replaces flat purple)
15. Color tint (HSV blend toward sepia/cool)
16. Light leak (radial gradients from corners, configurable hue)
17. Film grain (per-pixel monochrome noise)
18. Output

### Software Renderer — paintSoftware() (non-static, on CrtRenderer instance)
Called by paint(). Creates small image at (width*renderScale, height*renderScale), calls renderSoftwareFrame, then draws scaled to widget bounds. Also draws **resonance overlay** (edges as lines, nodes as circles) after the scaled image.

### Key helper functions
- `hwCrtWarp(u, v, amount, outU, outV)` — barrel distortion
- `hwHsv2rgb(h, s, v, r, g, b)` — HSV to RGB
- `hwNoise2d(x, y)` — procedural noise with bilinear interpolation
- `hwRandom(x, y)` — hash-based random
- `FloatRgb` struct with `sampleBilinear()`, `sampleBilinearR/G/B()` for texture sampling
- `computeGlowFloat()` — 7x7 box blur
- `computeBloomFloat()` — Two-pass separable Gaussian

### Text Rendering
- Font size: `textSize * (height / 700.0f)` — scales with render height
- Font selection: index 0-5 = DefaultSans, Courier, AmericanTypewriter, Monaco, Impact, Georgia. Index 6+ = custom font from file.
- Text color: white with alpha = `textBrightness`
- Custom font stored in file-scope statics: `customFontExists`, `customFontFileGlobal`
- **Line spacing:** Custom multiline rendering with `lineH = fontSize * lineSpacing`

### Resonance
- `setResonanceData(nodes, edges, amount, nodeSize, lineWidth)` — locks mutex, copies data
- Resonance overlay drawn in `paintSoftware()` after the CRT image
- Nodes are colored with text color, alpha = amount
- Edges are drawn as lines, alpha = amount * 0.4

### Settings Panel
- Gear icon button in bottom-right of preview
- Overlay panel with quality slider (renderScale 0.25-1.0)
- Semi-transparent overlay, centered rounded rect panel

---

## ResonanceEngine — Spring Network Animation

### ResonanceNode
```cpp
struct ResonanceNode {
    float x, y;            // current position
    float restX, restY;    // rest position (from text edge)
    float vx, vy;          // velocity
};
```

### Architecture
- Separate class from CrtRenderer
- Connected via `setResonanceData()` with `CriticalSection` lock
- Updated from `PluginEditor::timerCallback()` at 15 Hz

### Node Extraction (extractNodesFromText)
1. Renders text to juce::Image via `CrtRenderer::renderTextToImage()`
2. Edge detection: samples pixels on grid, checks if bright pixel has dark neighbor
3. Creates nodes at edge pixel positions
4. Connects nodes by proximity (max distance = 15% of image diagonal)
5. Limits to 300 nodes max

### Spring Physics (update)
- Bass → outward force (away from center)
- Mids → perpendicular jiggle
- Treble → random perturbation
- Spring force toward rest position
- Configurable stiffness and damping

---

## VideoExporter — Offline Export

### ExportSettings
Width (1920), height (1080), fps (60), bitrate (20Mbps), outputPath.

### Threading
- Separate `std::thread` for export
- `std::atomic<bool> exporting`, `cancelRequested`; `std::atomic<float> progressValue`
- `std::mutex encoderMutex` protects all FFmpeg objects
- `cancelExport()` sets flag and joins thread

### FFmpeg Pipeline
1. `openEncoder()` — H.264, preset=fast, tune=zerolatency, max_b_frames=0, GOP=fps
2. `writeHeader()` — opens output, writes format header
3. `encodeAndWriteFrame()` — sws_scale RGBA->YUV420P, avcodec_send_frame/receive_packet
4. `closeEncoder()` — writes trailer, frees all resources

### Frame Rendering — renderFrameToBuffer()
- Creates juce::Image, calls `CrtRenderer::renderSoftwareFrame()` with simulated audio
- Simulated audio: sine-wave based beat, pulse1, pulse2 for bass/mid/treble
- **Note:** Export does NOT include resonance overlay (only the static method is called)

---

## LyricManager — Event Model

```cpp
struct LyricEvent {
    juce::String text;
    double startTime = 0.0;  // seconds (-1.0 = unrecorded)
    double duration = 0.0;
    int index = 0;
};
```

### State persistence
- `juce::ValueTree state` with identifier "LyricManager"
- Each event = child "LyricEvent" with properties: text, startTime, duration, index
- `syncToState()` / `syncFromState()` convert between vector and ValueTree
- `std::atomic<int> stateVersion{0}` incremented on sync for change detection
- Saved as child of APVTS state via **wrapper XML format** `<LyricVSTWrapper>` to prevent `replaceState()` from stripping lyric data

### Wrapper XML Format
```xml
<LyricVSTWrapper>
  <PARAMETERS>...</PARAMETERS>    <!-- APVTS state -->
  <LyricManager>...</LyricManager>  <!-- Lyric data -->
</LyricVSTWrapper>
```

### State Detection in Editor
- `timerCallback()` polls `lyricManager.getStateVersion()` vs `lastKnownStateVersion`
- When changed, calls `lyricManager.syncFromState()` and `lyricEditor.rebuild()`

### Key methods
- `addEvent(afterIndex, text)` — inserts after given index, re-indexes all
- `removeEvent(index)` — removes and re-indexes
- `updateEventText(index, text)` — updates text only (preserves timing!)
- `updateTiming(index, startTime)` — sets start time, calculates previous event's duration
- `getActiveLyricIndex(currentTime)` — linear scan, returns last event with startTime <= currentTime

---

## PluginProcessor — State and Parameters

### APVTS Parameters (~50 total)

**Original 17 (connected to renderer):** glow (0-3), bloom (0-1), scanlines (0-1), warp (0-1), noise (0-1), chromatic (0-1), bg_brightness (0-1), text_size (30-400), text_brightness (0-2), opacity (0-1), shake (0-1), sensitivity (0-2), crt_static (0-1), static_brightness (0-1), font_choice (int 0-5), text_hue (0-360), text_saturation (0-1)

**Activated stubs (12):** bg_rotation (0-360), bg_scale (0.1-3), bg_blur (0-1), tracking (0.5-2), kerning (0.5-2), camera_zoom (0.5-2), camera_rotation (0-360), spectrum_influence (0-1), bass_sens (0-2), mid_sens (0-2), treble_sens (0-2), color_tint (0-1)

**New effects (13):** shadow_offset_x (-20-20), shadow_offset_y (-20-20), shadow_blur (0-10), shadow_brightness (0-1), film_grain (0-0.3), light_leak (0-0.5), light_leak_hue (0-360), bg_gradient_angle (0-360), bg_color1_hue (0-360), bg_color1_sat (0-1), bg_color2_hue (0-360), bg_color2_sat (0-1), line_spacing (0.5-2)

**Resonance (5):** resonance_amount (0-1), resonance_node_size (1-20), resonance_line_width (0.5-5), resonance_spring (10-500), resonance_damping (0.01-0.5)

**Render scale (1):** render_scale (0.25-1.0, default 0.5)

### State Save/Restore
Uses wrapper XML format `<LyricVSTWrapper>` with `<PARAMETERS>` and `<LyricManager>` children. This prevents APVTS `replaceState()` from stripping lyric data during restore.

---

## PluginEditor — UI Layout and Flow

### Layout
- Default size: 1000x800, resizable 800x600 to 1920x1200
- **Divider at 55% height:** Top = preview + lyrics, Bottom = timeline + inspector
- **Top panel:** Preset bar (24px) | CRT preview (right 65%) | Lyric line editor (left 35%)
- **Bottom panel:** Timeline (left) | Inspector in viewport (right, 220px)
- **Status bar** (24px bottom): Status label + Export button + Fullscreen button
- **Fullscreen mode:** CRT fills entire bounds, all else hidden
- **Export panel mode:** Replaces all UI, shows export settings
- **Settings panel:** Overlay with gear icon button, quality slider

### Timer Callback (15 Hz)
1. Pushes audio analysis to CRT renderer
2. Queries playhead -> updates timeline
3. During playback: finds active lyric index, sends text to renderer
4. When paused: shows last lyric, or first lyric, or "LYRIC VST" placeholder
5. Updates export button state
6. Calls `getCurrentCrtParams()` to sync all visual params to renderer
7. Checks `lyricManager.getStateVersion()` for state changes from setStateInformation
8. **Resonance update:** If resonanceAmount > 0 and text changed, re-extracts nodes from rendered text image, calls resonanceEngine.update(), then sets resonance data on CrtRenderer

### Parameter Wiring
- `wireParameters()` adds Listener for ~50 parameter IDs to APVTS
- `parameterChanged()` stores values in `std::atomic<float>` members
- `getCurrentCrtParams()` builds CrtParams from all atomics
- Initial sync reads current values on wire

### Recording Mode
- `lyricEditor.onDownArrowPressed` callback: captures DAW playhead time, calls `lyricManager.updateTiming(recordingIndex, time)`, increments recordingIndex

---

## LyricLineEditor — Per-Line Editor

### Architecture
- `juce::Viewport` containing a `listContent` component
- Each row: `[NumberButton(32px)] [TextEditor(flex)] [DeleteButton(24px)]`
- Special "+" add row at bottom

### Key Handling
- **RowKeyListener (on each TextEditor):** Down = select next + onDownArrowPressed. Up = select prev. Return = select next.
- **AddRowKeyListener:** Up = select last event. Return = handleAddRowReturn. Down = swallowed.
- **LyricLineEditorComponent::keyPressed (on component itself):** Down = select next + onDownArrowPressed. Up = select prev. Fires when no child has keyboard focus (e.g., after clicking number button).

### Row Selection
- `selectRow(row, focusEditor=true)`: Updates selectedRow, highlights number button (blue), optionally grabs keyboard focus on text editor
- Number buttons are clickable: clicking calls `grabKeyboardFocus()` on the component (NOT the text editor), then `selectRow(idx, false)`
- This means clicking a number selects the row for recording WITHOUT focusing the text editor, so spacebar goes to Ableton for playback

### Text Handling
- Single-line TextEditors, `onTextChange` -> `updateEventText()` (preserves timing)
- Paste with newlines detected -> `handlePaste()` splits into multiple events, rebuilds rows
- Delete button -> `handleDelete()` removes event, rebuilds

---

## AudioAnalyzer — FFT Analysis

- FFT order 10 (1024 samples), Hann window, left channel only
- Bands: Bass 20-250Hz, Mid 250-4000Hz, Treble 4000-20000Hz
- Exponential smoothing: attack 10ms, release 150ms
- Output: 4 `std::atomic<float>` — bass, mid, treble, rms

---

## PropertyInspector — Visual Parameters

7 sections with colored headers (41 sliders + 1 font selector):
1. **Visual (6):** Glow, Bloom, Scanlines, CRT Warp, Noise, Chromatic
2. **Typography (7):** Text Size, Brightness, Opacity, Color Hue, Color Sat, Tracking, Kerning + Font combo
3. **CRT Static (2):** CRT Static, Static Bright
4. **Movement (4):** Shake, Sensitivity, Camera Zoom, Camera Rotation
5. **Audio Reactivity (4):** Spectrum Influence, Bass Sens, Mid Sens, Treble Sens
6. **Background (9):** BG Bright, BG Rotation, BG Scale, BG Blur, Color Tint, Shadow Offset X/Y, Shadow Blur, Shadow Brightness
7. **Effects (9):** Film Grain, Light Leak, Light Leak Hue, BG Gradient Angle, BG Color1 Hue/Sat, BG Color2 Hue/Sat, Line Spacing
8. **Resonance (5):** Resonance Amount, Node Size, Line Width, Spring Stiff, Damping

Custom `NonScrollSlider` subclass ignores mouse wheel (prevents scroll interference in Viewport). Font selector with "Custom..." option triggers FileChooser for .ttf/.otf.

**Note:** Section layout uses hardcoded arrays (`sliderStarts`, `sliderCounts`, `fontCounts`) in paint(), getContentHeight(), and resized(). Must be updated when adding/removing sliders.

---

## PresetManager

- 5 built-in presets: Classic CRT, Dreamy Glow, Retro Terminal, Glitch Wave, Soft Minimal
- User presets stored in `~/Library/Application Support/Hainstorm/LyricVST/Presets/` as XML
- **TODO:** `VisualPreset` struct needs updating to save all 50+ parameters (currently only saves 13)

---

## JUCE 8 API Quirks

1. `juce::FontOptions` replaces old Font constructors: `Font(FontOptions(size))`, `Font(FontOptions(name, size, style))`
2. `ScrollBar::Listener::scrollBarMoved` takes `ScrollBar*` (not reference)
3. `OpenGLContext` is a member, not static. Must `detach()` before destruction.
4. `using namespace juce::gl;` required for raw GL calls
5. `Typeface::createSystemTypefaceFor(data, size)` for custom font loading
6. `FileChooser::launchAsync` for async file dialogs
7. `Viewport::ScrollOnDragMode::all` (not `vertical`)
8. No `Viewport::scrollToVisible()` — use `setViewPosition()` with manual bounds checking
9. `fillRoundedRectangle` (not `fillRoundedRect`)
10. No `jlerp` in juce namespace (use manual lerp: `a + t * (b - a)`)
11. `Colour::getRed()` / `getGreen()` / `getBlue()` return float 0-1 (not `getR()`)

---

## Known Issues

1. **Export != Preview:** Same renderSoftwareFrame() called, but preview renders at 0.5x scale while export renders at full resolution. Font size, glow radius, bloom radius, and scanline frequency all scale with pixel dimensions. Also export uses simulated audio vs real audio. **Export does NOT include resonance overlay.**

2. **Preset incomplete:** VisualPreset only saves 13 of 50+ parameters.

3. **Static font globals:** `customFontExists` and `customFontFileGlobal` are file-scope statics in CrtRenderer.cpp. Works for single instance but architecturally fragile.

4. **PropertyInspector hardcoded arrays:** Adding new sliders requires updating 3 parallel arrays in 3 methods.

---

## THE NEXT TASK: Making Export Match Preview

### Root Causes of Mismatch

**Problem 1: Resolution-dependent rendering.**
Preview calls `paintSoftware()` which renders to `(width*0.5, height*0.5)` then upscales. Export renders at full (1920x1080). The font size formula `textSize * (height / 700.0f)` produces different sizes. Glow/bloom radii are in UV space but the text texture is at different resolutions. Scanline frequency uses `height` directly.

**Problem 2: Simulated audio.**
Export generates synthetic sine-wave audio. Preview uses real FFT data.

**Problem 3: Resonance not in export.**
Export calls the static renderSoftwareFrame() directly, bypassing paintSoftware() which draws the resonance overlay.

### Solution Approach

To make export match preview, you need to ensure `renderSoftwareFrame()` is called with the **same effective resolution** and **same audio data** as the preview.

**For resolution:** Either:
- (A) Render export at preview-scale resolution (e.g. 960x540 for 1080p) then upscale, OR
- (B) Make the renderer resolution-independent (normalize all pixel-dependent values to UV space), OR
- (C) Render the text at the same relative size by adjusting the textSize parameter for export resolution

**For audio:** Either:
- (A) Accept simulated audio as a limitation (already implemented), OR
- (B) Pre-analyze the audio file and pass per-frame bass/mid/treble to the exporter, OR
- (C) Let user provide an audio-reactivity curve

**For resonance:** Either:
- (A) Add resonance rendering to renderSoftwareFrame() itself, OR
- (B) Have the exporter call paintSoftware() instead of renderSoftwareFrame() directly, OR
- (C) Accept resonance as preview-only

The simplest fix for visual matching is option (A) for audio and (B) for resolution: normalize all pixel-dependent calculations in renderSoftwareFrame() to use UV coordinates (0-1 range) instead of pixel coordinates. Specifically:
- Font size should be relative to height (already is, via `height/700.0f`)
- Glow radius is already in UV space (glowRadius is multiplied by UV offsets)
- Bloom radius is already in UV space
- Scanline frequency uses `warpedV * height * 1.5` — this should be normalized
- Noise coordinates use pixel-space values — should be normalized
