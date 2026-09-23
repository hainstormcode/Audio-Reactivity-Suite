# LyricVST — Full Handoff Document

## Project Overview
A JUCE-based VST3/AU plugin that displays lyric text on a CRT-styled preview with audio-reactive visuals, allows recording timing via down arrow during playback, and renders a matching video during the DAW's own offline audio bounce. Built with C++20, JUCE 8.0.6, and FFmpeg on macOS.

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
- **Shipping product:** `LyricVSTv2` by Hainstorm (`com.hainstorm.LyricVSTv2`, plugin code `LYV2`), intentionally distinct from the original `LyricVST`
- **Visible branding:** `PLUGIN_NAME` is `LyricVST`, with the `LYRIC//VST` wordmark. The V2 bundle filename/ID and `LYV2` plugin code remain separate to protect the original plugin and retain V2 project compatibility; new export filenames use `LyricVST_...`
- **Plugin identity:** Company "Hainstorm" (HAIN), Plugin "LYV2"
- `EDITOR_WANTS_KEYBOARD_FOCUS TRUE`, `NEEDS_MIDI_INPUT TRUE`, `COPY_PLUGIN_AFTER_BUILD TRUE`
- `LYRICVST_COPY_PLUGIN_AFTER_BUILD` can be set OFF for sandboxed/CI builds; it defaults ON for normal local installation
- **FFmpeg linking:** `pkg-config` for libavcodec, libavformat, libswscale, libavutil. `find_library` resolves full paths. Linked to all format targets via foreach loop.
- **JUCE modules:** `juce_audio_utils`, `juce_audio_processors`, `juce_gui_extra`, `juce_dsp`, `juce_opengl`
- **Compile defs:** `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_VST3_CAN_REPLACE_VST2=0`
- Installed to: `~/Library/Audio/Plug-Ins/VST3/LyricVSTv2.vst3` and `~/Library/Audio/Plug-Ins/Components/LyricVSTv2.component`; the original `LyricVST` bundles are not replaced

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
- Preview quality slider in the main header (renderScale 0.2-1.0)
- Focus Preview button hides the editing workspace and expands the CRT preview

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

## VideoExporter — DAW-Coupled Offline Export

### ExportSettings
Width (1920), height (1080), fps (30), bitrate (20Mbps), renderThreads, outputPath.

### Workflow and threading
- The user chooses settings and presses **Arm for DAW Export**; there is no manual cache pass.
- `PluginProcessor::processBlock()` checks JUCE's `isNonRealtime()` flag. The first offline block starts the export.
- Every offline block sends stereo PCM, DAW timeline time, FFT band levels, and the current automated visual parameters to a bounded six-chunk queue.
- A dedicated worker renders/encodes frames and streams 16-bit stereo PCM directly to a temporary WAV.
- The bounded queue applies back-pressure when video rendering is slower than the DAW, intentionally slowing the DAW bounce instead of accumulating the song in memory.
- A non-realtime-to-realtime transition or 1.5 seconds with an empty queue marks the end of the bounce. The worker then finalizes automatically.
- The state machine is `idle -> armed -> capturing -> finalizing -> complete/error`; cancellation is safe from the editor or processor destructor.

### FFmpeg Pipeline
1. `openEncoder()` — H.264, preset=fast, tune=zerolatency, max_b_frames=0, GOP=fps
2. `writeHeader()` — opens a unique temporary MP4 and writes its format header
3. `encodeAndWriteFrame()` — converts JUCE BGRA to YUV420P and writes sequential frame PTS values
4. PCM is written incrementally to a stereo WAV whose length header is patched at the end
5. FFmpeg stream-copies the H.264 video and attaches the captured audio as AAC into the selected MP4/MOV destination
6. Temporary files are deleted on completion, cancellation, or error

### Frame Rendering — renderFrameToBuffer()
- Creates a JUCE image and calls `CrtRenderer::renderSoftwareFrame()` with the actual FFT values from the corresponding DAW audio block
- Lyric lookups use absolute DAW project time while output frame PTS starts at zero for the selected bounce range
- Visual parameter automation is captured per block rather than frozen when the export is armed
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
- Default size: 1280x820, resizable from 760x620 to 3280x2340; editor size is restored from project state
- `LyricLookAndFeel` and the shared `LyricTheme` palette provide charcoal surfaces, lavender accents, restrained borders, consistent rounded controls, and visible keyboard focus
- A 64px toolbar contains branding, preset selection, Library, Save as, and Export video; there is no redundant preset overflow menu
- At widths of 1100px and above, the workspace has a script rail, central 16:9 preview, and a focused design inspector; narrower windows combine Script/Design into one tabbed rail
- A fixed "Preview quality" label and quality slider (without percentage text) sit beside Focus in the preview header; calibrated logarithmic low/mid/high audio meters sit below the video
- A full-width timeline has adaptive time markings, selected/hovered cues, edge resize handles, zoom, and Fit. Fitted views remain fitted on resize; manual zoom is preserved
- A 34px footer contains contextual timing guidance
- **Focus mode:** Letterboxed 16:9 preview with an Exit focus control
- **Export panel mode:** Replaces the workspace with a three-step Arm/Bounce/Deliver flow, export settings, live state, and cancel control
- Export progress uses a non-animated bar painted directly from the current state, without JUCE's timer interpolation or an indeterminate sweep. During capture the DAW does not supply its bounce end time, so the bar shows stage completion while rendered time/frame counts show actual work; final audio mux progress advances the final stage
- UI separator text is ASCII (slashes/hyphens). Deliberate symbols use explicit UTF-8 conversion or Unicode code points to avoid JUCE narrow-string mojibake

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
- Start timing explicitly arms Down Arrow and Delete/Backspace shortcuts. Timing is recorded only during DAW playback, with focus on the editor, timeline, or lyric row selector—not a text field, slider, or menu
- Down Arrow assigns the first untimed line at the DAW playhead; Delete/Backspace clears the selected line's timing. Clicking a lyric row also selects its timeline cue and updates the stopped preview
- Opening the preset library disarms timing. Rendering and export continue independently of the editor window
- Armed timing has a subtle red breathing outline around the timeline card. It stays armed while waiting for the DAW to start, then disarms on the first observed playback stop; temporarily unavailable transport information does not disarm it
- Clicking a blank surface returns keyboard focus to the editor. Timing keys also work with focused buttons, but never while editing text, adjusting a slider/dropdown, or inside the preset/export views

---

## LyricLineEditor — Per-Line Editor

### Architecture
- `juce::Viewport` containing a `listContent` component
- Each 38px row has a minimal number selector, timed-state dot, editable text, and a discreet delete control. Wider rails also show timestamps
- Special "+" add row accepts a single line or a pasted multiline verse; blank pasted lines are skipped
- Empty-state guidance and accessibility titles describe the controls. Dragging selects text rather than scrolling the viewport

### Key Handling
- **RowKeyListener (on each TextEditor):** Down = select next + onDownArrowPressed. Up = select prev. Return = select next.
- **AddRowKeyListener:** Up = select last event. Return = handleAddRowReturn. Down = swallowed.
- With focus on the lyric row selector (not the text editor), the main editor's armed timing shortcuts handle cue recording

### Row Selection
- `selectRow(row, focusEditor=true)`: Updates selectedRow, highlights the row/number in lavender, optionally grabs keyboard focus on the text editor, and notifies the linked timeline
- Number buttons are clickable: clicking calls `grabKeyboardFocus()` on the component (NOT the text editor), then `selectRow(idx, false)`
- This means clicking a number selects the row for recording WITHOUT focusing the text editor, so spacebar goes to Ableton for playback

### Text Handling
- Single-line TextEditors, `onTextChange` -> `updateEventText()` (preserves timing)
- Paste with newlines detected -> `handlePaste()` splits into multiple events, rebuilds rows
- Delete button -> `handleDelete()` removes event, rebuilds
- `commitPendingText()` flushes queued edits and appends non-empty text from the new-line field on focus loss or an outside click. Appending keeps existing row components stable and does not move focus back into a textbox
- Shared `LyricTextEditor` supports macOS Cmd-Backspace to delete the selection or text from the caret to the start of its line, preserving the suffix. It is used for lyrics, preset names, export settings, and slider-value text fields

---

## AudioAnalyzer — FFT Analysis

- Legacy reactive outputs retain their existing FFT order 10 (1024 samples), Hann window and left-channel behavior, so saved video looks do not change
- Bands: Bass 20-250Hz, Mid 250-4000Hz, Treble 4000-20000Hz
- Exponential smoothing: attack 10ms, release 150ms
- Output: 4 `std::atomic<float>` — bass, mid, treble, rms
- Separate display meters use a 2048-point Hann transform with summed band energy, window-power normalization, and stereo power averaging (no phase cancellation). All bands share a -60..0 dBFS logarithmic scale, calibrated so a full-scale sine reads 0 dBFS
- Meter attack/release is 30/180 ms and independent of host block size. The meter getters return 0..1 display positions: -45 dB = 0.25; -39 dB = 0.35. These display values are not fed back into the video renderer

---

## PropertyInspector — Visual Parameters

Five focused pages retain all 40 sliders and the typeface selector:
1. **Typography:** size, brightness, opacity, hue, saturation, tracking, line height, typeface
2. **Audio response:** master and band sensitivity, spectrum influence, glow, bloom
3. **Motion:** shake, camera zoom/rotation, and resonance settings
4. **CRT texture:** scanlines, curvature, noise, chromatic separation, static, film grain
5. **Scene & light:** background, shadow, light-leak, and scene-tint settings

Controls carry their page metadata; no parallel section-index arrays are required. Values use percentages or degrees where appropriate; hue sliders display a colour spectrum, and double-click restores defaults. `NonScrollSlider` forwards wheel gestures to the surrounding viewport instead of accidentally changing values.

The typeface selector uses `ParameterAttachment` to preserve the published 0..7 font automation range: values 0..5 are built-ins, and both 6 and legacy 7 display Custom. Host restoration never opens a chooser. A separate Choose font file action lets the user replace a custom font repeatedly; cancellation leaves the original value unchanged. The chosen path is saved as `custom_font_path` in project state.

---

## PresetManager

- 5 built-in presets: Classic CRT, Dreamy Glow, Retro Terminal, Glitch Wave, Soft Minimal
- User presets stored in `~/Library/Application Support/Hainstorm/LyricVST/Presets/` as XML
- Presets persist all currently exposed visual, reactivity, shadow, film, light-leak, line-spacing, and resonance settings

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

1. **Resonance is preview-only:** Export calls the static `renderSoftwareFrame()` and does not composite the node/edge overlay drawn by `paintSoftware()`.

2. **Host offline flag dependency:** Automatic start depends on the DAW reporting its bounce as non-realtime through VST3/AU. Supported hosts should do this, but a compatibility fallback may be needed for a host that does not.

3. **Static font globals:** `customFontExists` and `customFontFileGlobal` are file-scope statics in CrtRenderer.cpp. The frame texture cache is now thread-local, but the selected custom font remains shared between plugin instances.

---

## UI Verification Targets

Configure with `LYRICVST_BUILD_TESTS=ON` and `LYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF` for local checks without installing a plugin.

- `LyricVSTEditorSnapshot <output.png> [width] [height] [scenario]` renders the actual JUCE editor with seeded lyric cues. Scenarios include `editor`, `minimal`, `empty`, `design`, `react`, `motion`, `crt`, `scene`, `focus`, `export`, `export-custom`, `export-armed`, `timing-armed`, `presets`, and `save`
- `LyricVSTEditorInteractions` (also registered with CTest) checks non-animated progress painting and direct value updates, clean UI text/branding, export navigation, saved preview quality, legacy font automation mapping and silent restoration, multiline lyric paste, linked selection, responsive timeline fitting, Command-Backspace, outside-click commits and native focus release, timing glow/transport-stop disarming, and safe teardown with preset overlays. Native focus checks require a macOS desktop session and window-services access; the command-line test registers itself as a UI process
- `LyricVSTExporterSmoke` feeds synthetic stereo audio through an offline processor pass and verifies that a video file is produced, then removes its temporary output
- `LyricVSTAudioAnalyzerChecks` checks calibrated band levels across 44.1/48/96 kHz, different block sizes, input levels, mono/stereo/antiphase audio, silence, and reset
