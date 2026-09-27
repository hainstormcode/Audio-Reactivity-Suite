# lyricVST — Full Handoff Document

## Project Overview
A JUCE-based VST3/AU plugin that displays lyric text on a CRT-styled preview with audio-reactive visuals, allows recording timing via down arrow during playback, and renders a matching video during the DAW's own offline audio bounce. Built with C++20, JUCE 8.0.6, and FFmpeg on macOS.

---

## Project Structure

```
lyric_vst_opus/
├── CMakeLists.txt, HANDOFF.md, plan.md, UX_PLAN.md
├── Source/
│   ├── PluginProcessor / PluginEditor     host state, snapshots, editor layout
│   ├── LyricManager, LyricRenderContext   script, cue timing, per-frame cue facts
│   ├── AudioAnalyzer, AudioVisual         band levels, scope/waveform/loudness feed
│   │
│   │   Rendering (see "Rendering engine" below)
│   ├── LookParams.h        every visual setting of one look (was LookParams)
│   ├── FrameRenderer       one output frame: a look, or two snapshots + transition
│   ├── Transitions         dissolve, weighted swipe, CRT channel, tape tear
│   ├── LookRenderer        one look to an image, in named stages (LookFrame)
│   ├── LyricText           fonts, plain / letter-effect / posed layout, auto wrap
│   ├── RenderKit.h         float layers, blurs, noise, CRT warp, row thread pool
│   ├── LyricPreview        the preview component and its render thread
│   │
│   │   Creative Effects
│   ├── CreativeEffects.h   the effect registry (IDs, ranges, pages, bypass)
│   ├── LookModifiers.h     Repetition and Beat choreography (per-frame changes)
│   ├── LetterStyle         Melisma, Decode, Ransom, Living Letters vines
│   ├── PosedLayout         the Cut-Paper stage: word poses, stop-motion arrival
│   ├── Watercolor          the Watercolor material (was InkBloom)
│   ├── CutPaperStage       the Cut-Paper material
│   ├── MaterialPalette, MaterialLight, MaterialGlyphField, MaterialMath
│   │
│   │   Editor
│   ├── DesignPanel         the Design rail and Creative Effects list (was DesignPanel)
│   ├── AudioRoutes.h       Audio response > "Moved by audio" list
│   ├── PresetBlendBar.h    Blend slider, snapshot strip, transition nodes
│   ├── TimelineComponent, LyricLineEditor, ExportPanel, NewcomerTour, ...
│   ├── PresetManager, TemplateManager, PresetBlend.h, StartupDefaults.h
│   └── VideoExporter       offline export during the DAW bounce
└── Tests/                  checks (ctest) plus review tools:
    EffectGallery (contact sheets of every effect pair) and
    CompatMatrix (pairwise parameter compatibility report)
```

### Rendering engine
`FrameRenderer::render` is the entry point for preview and export. Without a
snapshot bank it renders one look with `LookRenderer::render`; with one it
renders the two snapshots either side of Blend and combines them with the
node's transition (`Transitions`). `LookRenderer` runs a `LookFrame` through:

1. `resolveLook`: bypass, auto wrap, Repetition/Beat modifiers, automatic
   effect combination (Cut-Paper poses the CRT lyric; CRT texture reaches
   the materials).
2. `buildLyricLayers`: shadow, lyric light, visualizations, unlit artwork
   (vines, Ransom scraps), with a per-thread cache for export.
3. `buildLightLayers`: glow, bloom, the vines' own glow.
4. `buildMaterials`: `WatercolorFrame`, `CutPaperStageFrame` and the
   artwork they lay in their own medium.
5. `prepareShading`: per-frame constants.
6. `shade`: per pixel, `shadeCrt` (coverage) -> palette -> `materialAt` ->
   `applyTubeSignal` -> `applySceneToMaterials` -> `finish` (vignette, grade).

Everything depends only on cue time, song time, audio and seeds, so seeking,
preview and export agree. Refactors should keep renders byte-identical:
render the EffectGallery sheets before and after and compare them.

---

## Build System (CMakeLists.txt)

- **CMake 3.22+**, policy CMP0177 NEW, `LANGUAGES C CXX`, C++20
- **JUCE 8.0.6** via `FetchContent` (JUCE 7 did not compile on macOS 26)
- **Plugin formats:** VST3 + AU
- **Shipping product:** `lyricVST` by Hainstorm. The original V1 plugin is retired; both its VST3 and AU bundles were moved to Trash at the user's request.
- **Visible branding:** `PLUGIN_NAME`, `PRODUCT_NAME`, description, wordmark, and generated `lyricVST_...` export filenames all use `lyricVST`. Internal bundle ID `com.hainstorm.LyricVSTv2`, plugin code `LYV2`, serialized state tags, source/build target names, and the existing `Hainstorm/LyricVST/Presets` directory deliberately remain stable for compatibility. Do not change them to the retired V1 identity.
- **Plugin identity:** Company "Hainstorm" (HAIN), Plugin "LYV2"
- `EDITOR_WANTS_KEYBOARD_FOCUS TRUE`, `NEEDS_MIDI_INPUT TRUE`, `COPY_PLUGIN_AFTER_BUILD TRUE`
- `LYRICVST_COPY_PLUGIN_AFTER_BUILD` can be set OFF for sandboxed/CI builds; it defaults ON for normal local installation
- **FFmpeg linking:** `pkg-config` for libavcodec, libavformat, libswscale, libavutil. `find_library` resolves full paths. Linked to all format targets via foreach loop.
- **JUCE modules:** `juce_audio_utils`, `juce_audio_processors`, `juce_gui_extra`, `juce_dsp` (no OpenGL: the preview is software-rendered and presented as an image)
- **Compile defs:** `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_VST3_CAN_REPLACE_VST2=0`
- Installed to: `~/Library/Audio/Plug-Ins/VST3/lyricVST.vst3` and `~/Library/Audio/Plug-Ins/Components/lyricVST.component`. Retire any previously installed `LyricVSTv2.vst3` when installing the renamed bundle to avoid duplicate plugin identities. Old V1 sessions are not automatically migrated to V2.

---

## Renderer notes

### Renderer performance notes
- `RowThreadPool` (RenderKit.h) is a persistent worker pool shared by all renders; `runRowsParallel` hands it row chunks and the caller works too. Glow is a separable 7+7-tap pass, mathematically equal to the old 7×7 bilinear grid.
- **Custom fonts are per processor:** `refreshCustomFont` loads `CustomFontState` (file, key, typeface) whenever `custom_font_path` changes (selection, undo, any state restore via `restoreContentHistory`). `getRawLookParams` puts it in `LookParams::customFont`; `PresetBlend::resolve`/`interpolate` pass it to stored looks. The editor never sets fonts on the renderer. Thread-local caches compare the look without its font pointer plus the font key, so no typeface outlives its processor. The preview uses the per-thread text/shadow cache (`useTextCache = true`).
- The preview component is plain software (no OpenGL): the worker renders, sets `frameReady`, and the 15 Hz timer repaints only then. Scenes render through `LookRenderer::render`; `FrameRenderer::render` composites transitions from those images.
- `PresetBlend::fields` is the single list of visual fields (parameter ID, preset XML attribute, LookParams and VisualPreset members). Preset load/save, preset apply/save/preview (`toPreset`, `applyPreset`) and `getRawLookParams` loop over it; add new visual fields there.
- `processBlock` must not read `LyricManager` (the message thread edits it).

### Templates, preset banks and the newcomer demo
- **Library folder:** `PresetManager::getLibraryDirectory()` = `~/Library/Hainstorm/LyricVST` (presets in `Presets/*.xml`, templates in `Templates/*.lyrictemplate`). Tests call `PresetManager::setLibraryDirectoryForTesting(scratch)` and must never touch the real library. `PresetManager::toXml/fromXml` is the preset format shared with banks.
- **Templates** (`TemplateManager`): an XML `LyricVSTTemplate` (name, version, blend, custom_font_path) containing a `PresetBlend` state with every snapshot, transition and the entered index; the entered snapshot is taken from the look layer. Lyrics are not included. A snapshot whose look (fields, effects, font choice) exactly equals an existing preset is stored as a reference (`preset`, `preset_factory`) instead of full values, preferring factory presets. On load, references resolve by name; a missing preset gives a default look named "… (missing)" and the status message lists it. `LyricVSTAudioProcessor::applyTemplateBank` applies it as one undoable content edit, loads the look layer, sets Blend (one gesture) and keeps the template's entered snapshot until Blend moves.
- **Preset banks** (`.lyricbank`): a 12-byte `LYRICVSTBANK` header, an int version (1), then gzip XML `LyricVSTBank` with `Presets` (user presets) and `Templates` (user templates). Import skips identical presets, renames clashes ("name (2)"), rewrites user-preset references in imported templates to match, and renames template clashes.
- **Newcomer demo:** a factory template referencing three factory presets: **Tuff** (a copy of the user's "tuff"), **Minimalist CRT** and **Night Signal**, with transitions CRT channel then Blend. Loading it adds `newcomerDemoLyrics()` to an empty script and starts `NewcomerTour` (12 steps: welcome, script, timing, preview, Typography, colours, Creative Effects, snapshots, Blend, saving, export, "make it yours"). The tour dims the editor except the highlighted area, which stays clickable; Esc/arrows/Back/Next/Skip. It is reachable from **Templates > Newcomer demo & tour / Take the tour** and from the empty-project welcome ("Try the demo").
- **Toolbar Templates menu:** load, save (themed AlertWindow name prompt), delete, export/import preset bank (native file choosers), show library folder. Results appear as accent notices in the help strip (`HoverHelp::showNotice`).

### Creative Effects (Design)
- **Navigation:** the Design menu lists Typography, Audio response, Motion, Scene & light, Background / Foreground, Colour grade, Atmosphere, then **Creative Effects**. That opens a landing list (`CreativeRow`, with a dot when the effect is active in the look). Each effect page has a "< Creative Effects / name" back link (`BackButton`) and a breadcrumb in the menu. `DesignPanel::showPage(id)`: main pages 1–11, the hub 100, effect pages CRT 4, Prism 7, Ink 9, Paper 11, Style mix 12, Repetition 13, Melisma 14, Beat 15, Decode 16, Ransom 17, Living 18, Audio visualization 19. Tests and snapshots navigate with `showPage`.
- **Registry units:** `count`, `toggle` (checkbox), `choice` (menu; labels in `choices`, `"@targets"` = modulation targets), `hertz`, `lufs`. Stepped units are published with interval 1. Choice menus use a direct index `ParameterAttachment` (item index == value). Snapshot blends switch choice/toggle values at the midpoint.
- **Look modifiers** (`LookModifiers.h`): applied to each look at the start of `renderLookImage` (per frame, per snapshot scene). They never write host parameters. `targets()` is the append-only list of modulation targets with ranges (index 0 = None; hues/angles wrap).
- **Repetition:** `LyricRenderContext::repeatIndex`/`wordCount` come from `atTime` (earlier script lines with the same normalised words). One-word lines are ignored unless *Single words* is on. Intensify (size/glow/brightness/tremor) or degrade (grain/noise/contrast/saturation/warmth/skew); echo stack and hue drift either way; *Build over* repeats reach full strength.
- **Beat choreography:** `context.beat` (PPQ) comes from the editor's playhead (preview) and from `AudioChunk::ppqStart`/`bpm` per export block, with a 120 BPM fallback on song time. Four slots: target, depth (±range), rate (2 bars…1/16), triplet, attack, curve (sharp decay ↔ smooth), offset. Envelope in `pulseEnvelope`.
- **Letter engine** (`LetterStyle`): when Melisma/Decode/Ransom/Living is active, the CRT text layer, shadow and posed words are drawn letter by letter (`drawLine`). The text cache is bypassed. Ink and paper keep their own glyphs.
  - *Melisma*: held letters widen ≤1.4× then repeat across their cell ("niiight"); stretch is measured against max(letter width, half the font height); vibrato ripple; ribbon; release spring.
  - *Decode*: per-letter random characters until a staggered settle time; split-flap tiles fold with the flip phase; reel rolls vertically.
  - *Ransom*: seeded rebels (font pool, size, baseline, tilt, case, scraps, knockouts); reshuffle by line/bar/beat/half-beat.
  - *Living Letters*: tendrils from letter outlines (`LetterShape`), curl/branch/leaves/bloom/wilt, coloured in the RGB text layer.
- **Audio visualization** (`AudioVisual.h/.cpp`): `AudioVisualFeed` (scope ring, 100 Hz colour columns from one-pole splits, BS.1770 K-weighted 100 ms blocks → momentary/short-term/gated integrated LUFS). The processor feeds it live (spin lock, no allocation); the editor passes a snapshot to the renderer only when some look shows a visualization. The exporter has its own feed from the bounced audio (deterministic). Drawn into the lyric light layer behind the text: scope (time ↔ circle ↔ Lissajous, trails), waveform (band ↔ ring morph, colour coding, mirror), loudness (sun ↔ horizon, target flare, readout). Not visible when a material fully replaces the CRT.

### Style combiner (first stage of RENDER_STYLES.md)
- **Design > Style mix** page, three continuous controls (snapshots blend them like any field). Their parameters are appended **after** `preset_blend` (index 77): `layout_pose` 78, `signal_over_materials` 79, `ink_glow_stain` 80. `preBlendCreativeEffectCount` (38) marks where the registry crosses the Blend parameter; new effects must be appended at the end.
- **Shared Layout & Motion** (`StyleLayout.h/.cpp`, `PosedLayout::stage`): the Cut-Paper staging (rows, scatter, stop-motion poses, arrival, fly-off exit, audio nudges) extracted unchanged; it owns the thread-local word glyph-field cache. `renderLookImage` stages once per frame and gives the result to Cut-Paper (`CutPaperStageFrame(const PosedLayout&, ...)`) and, with Posed layout, to the CRT text layer.
- **Posed layout** (`drawPosedLyrics`): draws the CRT text and shadow word by word, interpolating each piece's position, angle and size from its advance-centre in the centred CRT line to its stage pose. Outgoing words fade in with the amount. The text cache is bypassed while posed (words move with cue time). About +2.6 ms per 640×360 preview frame. Near 0 the result differs from the regular layer only by sub-pixel glyph placement (and glyphs that the regular layer clips at the frame edge).
- **CRT over materials**: materials are sampled through the tube curvature in proportion (`materialU/V`, `paperU/V`), then scanlines, noise and static pull material colours toward the palette background/noise; outside the tube goes to the background. RGB split is not applied to materials.
- **Glow stains ink**: the text/glow passes also run when ink fully replaces the CRT. A dedicated `stainField` (text blurred at ~1/30 height resolution) deposits the ink pigment as a translucent halo (`WatercolorFrame::depositPigment`).
- Curvature warps the CRT layer but not materials, so posed CRT glow lines up exactly with paper cutouts only with CRT over materials at 100% or Curvature at 0.

### LookParams (36 original fields, 38 creative values, and blend recipe)
```cpp
struct LookParams {
    // Original 17
    float glow, bloom, scanlines, warp, noise, chromatic, bgBrightness;
    float textSize, opacity, shake, sensitivity, crtStatic, staticBrightness, textBrightness;
    int fontChoice;        // 0-5 = built-in, 6/7 = custom from file
    float textHue, textSaturation;

    // Additional visual controls (11)
    float bgRotation, bgScale, bgBlur;
    float tracking;
    float cameraZoom, cameraRotation;
    float spectrumInfluence;
    float bassSens, midSens, trebleSens;
    float colorTint;

    // Additional effects (8)
    float shadowOffsetX, shadowOffsetY;
    float shadowBlur, shadowBrightness;
    float filmGrain;
    float lightLeak, lightLeakHue;
    float lineSpacing;
    CreativeEffects effects;
    std::shared_ptr<const PresetBlendBank> blendBank;
    float blendPosition;
};
```

### Architecture
- Inherits: `juce::Component`, `juce::OpenGLRenderer`, `juce::Timer`
- Timer at 15 Hz calls `repaint()` -> `paint()` -> `paintSoftware()`
- `openGLContext` is a public member
- **paint() always calls paintSoftware()**. The GLSL path exists but is NOT used for display.
- `renderScale = 0.5f` (default) — preview renders at 50% resolution, adjustable in the preview header (0.2-1.0)
- A dedicated render thread snapshots visual/audio state and renders into a cached frame; the UI thread presents the latest completed image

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
11. Vignette
12. Bass multiplier (brightness boost), background brightness, final brightness (opacity × text brightness)
13. CRT static: applied after the brightness stage so Static / Static level are absolute (full static reaches roughly 0.4–0.75 brightness). It is kept off the letters by a text mask normalised by Text Brightness.
14. Background gradient (two-color at configurable angle, replaces flat purple)
15. Color tint (HSV blend toward sepia/cool)
16. Light leak (radial gradients from corners, configurable hue)
17. Film grain (per-pixel monochrome noise)

Noise, static and film grain are not scrolled: every 1/30 s the noise lattice jumps to an offset hashed from the frame number (`noiseJump`, `staticJump`, `grainJump`), giving fresh random snow with no drift. Seeded by render time, so seeking and export repeat exactly. Between snapshots, Blend interpolates Static like any other field, so a neighbouring snapshot's static shows during a blend.
18. Output

### Software Renderer — LyricPreview::paintSoftware()
Called by paint(). Requests background work, copies the most recent cached frame under a short lock, and draws it scaled to the widget bounds. The worker creates an image at `(width * renderScale, height * renderScale)` and calls `renderSoftwareFrame()`. Idle, unchanged previews reuse the cache; animation-only renders are limited to roughly 15 Hz.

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

### Settings Panel
- Preview quality slider in the main header (renderScale 0.2-1.0)
- Focus Preview button hides the editing workspace and expands the CRT preview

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
- Creates a JUCE image and calls `FrameRenderer::render()` with the actual FFT values from the corresponding DAW audio block
- Lyric lookups use absolute DAW project time while output frame PTS starts at zero for the selected bounce range
- Visual parameter automation is captured per block rather than frozen when the export is armed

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

### APVTS Parameters (78 total)

**Original 17 (connected to renderer):** glow (0-3), bloom (0-1), scanlines (0-1), warp (0-1), noise (0-1), chromatic (0-1), bg_brightness (0-1), text_size (30-400), text_brightness (0-2), opacity (0-1), shake (0-1), sensitivity (0-2), crt_static (0-1), static_brightness (0-1), font_choice (int 0-7), text_hue (0-360), text_saturation (0-1)

**Additional visual controls (11):** bg_rotation (0-360), bg_scale (0.1-2), bg_blur (0-1), tracking (-10-50), camera_zoom (0.5-2), camera_rotation (-180-180), spectrum_influence (0-1), bass_sens (0-2), mid_sens (0-2), treble_sens (0-2), color_tint (0-1)

**Additional effects (8):** shadow_offset_x (-20-20), shadow_offset_y (-20-20), shadow_blur (0-20), shadow_brightness (0-1), film_grain (0-1), light_leak (0-1), light_leak_hue (0-360), line_spacing (0.5-3)

**Creative effects (38):** `CreativeEffects.h` is the shared registry for field names, IDs, ranges, defaults, units, pages and preset attributes. The first 13 are Colour grade, Prism & echo and Atmosphere. Ink Bloom adds 10, the shared palette adds 4 (foreground Hue/Saturation retain their original IDs), and Cut-Paper Stage adds 11. All are persisted in presets/projects and attached through normal host gestures.

Fresh plugin instances use the user's `defaultIdea` look, captured in `StartupDefaults.h` (48 saved visual parameters). These are also the host/slider reset defaults; no runtime preset-file access is needed. Font and preview quality are unchanged because visual presets do not store them. Existing project state still overrides startup values. Missing material blends default off and missing palette values default to white foreground on black. Parameter order is fixed: original 37, first 13 creative controls, content_revision at 50, script_revision at 51, then Ink Bloom, palette and Cut-Paper parameters. Never insert new IDs before any shipped parameter.

**Preset Blend (index 77):** `preset_blend`, continuous 0–1, default 0, host name **Blend**. All previous parameter IDs/indices are unchanged.

### Preset blending

- `PresetBlendBar.h` adds a 48px **snapshot** strip below the command bar (UI name: snapshots; the transition dots are **snapshot nodes**). Three snapshots by default, expandable up to 32 with horizontal scrolling. The + button sits right after the rightmost snapshot inside the scrolling strip.
- **Look layer (no host writes from snapshots):** the processor keeps an internal copy of every visual parameter (`layerFields`/`layerEffects`/`layerFontChoice`). It is what renders (`getRawLookParams`, `getCurrentLookParams`) and what Design shows. Real host parameter changes (slider drags, DAW automation, presets, host undo) are copied into it by `parameterChanged`, so they edit the entered snapshot. Entering a snapshot (click, Blend moving to a new home, removal, preset/reset on the entered snapshot) reloads it with `loadLayer` and bumps `layerVersion`: **no parameter values, gestures or undo steps reach the DAW**. The editor timer calls `DesignPanel::showValues` on a version change (sliders set with `dontSendNotification`). Host parameter values can therefore differ from what is shown until the next real edit. `readHostLook()` reads the host values. Projects save the layer into the entered snapshot (`PresetBlend` state property `layer`); older projects load the layer from the host parameters. `loadPreset` also writes the preset into the layer, because a host value may already equal the preset's.
- **Entering snapshots:** every snapshot owns a complete look; new/default snapshots start with the plugin's default look (`defaultLook`, snapshotted from parameter defaults in the processor constructor). Exactly one snapshot is *entered* (`PresetBlendBank::activeSlot`). It renders from the live parameters, so Design controls, the main preset picker and ordinary automation edit it. Left-clicking another snapshot (`enterBlendSlot`) writes the live parameters into the snapshot being left and loads the clicked one's look into the look layer (`loadLayer`, silent). It **never changes Blend** (that would overwrite Blend automation). A left `Default` snapshot that was changed is renamed `Custom look`.
- **Home** is the snapshot nearest Blend (`getHomeSnapshot`: `round(blend * (count - 1))`; snapshot 1 at the default Blend of 0). Entering any other snapshot is a temporary edit: its button blinks and the preview shows it alone (`getPreviewLookParams` drops the bank; export and `getCurrentLookParams` still resolve the full bank). The processor timer (`followBlendHome`, 30 Hz, runs with the editor closed) enters the nearest snapshot whenever Blend differs from its last seen value (`blendAtEnter`, reset whenever a bank is restored), storing the left snapshot's parameters. So while Blend automation plays, the parameters swap to each snapshot as Blend passes the midpoint between snapshots.
- Right-click (or Ctrl-click) a snapshot for Factory presets, Your presets, Reset to default look, or Remove snapshot… (native OK/Cancel confirmation; minimum one snapshot, `processor.removeSnapshot`). Assigning a preset/reset to the entered snapshot also applies it to the parameters; removing the entered snapshot enters the new home snapshot. Menu callbacks re-read the current bank (it may be republished while a menu is open) rather than ignoring the click. A one-snapshot bank renders the live look and round-trips through project state.
- **Undo scope:** `setBlendBank(bank, undoable)`. Adding/removing snapshots and preset/reset assignments create content revisions (host undo). Snapshot node transitions and entering/leaving use `undoable = false`: saved with the project and flagged via `updateHostDisplay`, but no content revision, so no undo step and no `content_revision` automation write. Restoring a content revision keeps the current transitions (per index) and entered snapshot.
- Script rows: `rebuildRows` moves keyboard focus to the script component before destroying rows, and `NavTextEditor::focusGained` ignores focus during rebuilds. Otherwise JUCE hands focus from a deleted row to row 1, selecting it and scrolling the list to the top.
- Legacy banks (no `active` property) migrate on restore: `Live look` slots snapshot the restored parameters (renamed `Custom look`) and the first of them becomes the entered slot. Restore placeholders (`legacyLive`, `pendingDefault`) are resolved in `restoreBlendBank` before a bank is published.
- Popup menus in the strip call `menu.setLookAndFeel(&getLookAndFeel())`; without it JUCE draws desktop menu windows with its stock grey look. `LyricLookAndFeel` draws themed popup backgrounds, rows, ticks, chevrons and separators.
- Slot positions are evenly spaced: `i / (slotCount - 1)`. Configure the bank before writing automation; adding/removing slots repositions existing automation. Active neighbours are highlighted. Transition dots select **Blend**, **Weighted swipe**, or **CRT channel**.
- Blend uses continuous floating-point interpolation across every numeric visual field, shortest-path circular hue/angle interpolation, and quintic easing near slot anchors. Different fonts dissolve while numeric settings interpolate. No timer-based smoothing, so scrubbing/seeking is deterministic.
- Weighted swipe pushes both fully rendered looks horizontally using a weighted ease-in/out. CRT channel crossfades the two looks underneath a detuned channel: faint snow over the whole frame and fully opaque static only in glitched horizontal bars (uneven bands, some partial width), all fading to zero at the endpoints and seeded from timeline time. Transition effects still run between identical looks.
- `LookParams` carries an immutable bank and position. Preview and offline export share the same resolver/compositor; the processor captures automation every offline audio block even without an editor. Only active neighbours are rendered (one scene for ordinary Blend, two for swipe/CRT/font dissolve), never every slot.
- **Content history storage:** `contentHistory` maps revision → `ContentSnapshot { lyrics, blend, customFontPath }`, holding references to immutable trees (`LyricManager::state` is always replaced, never mutated in place; `blendBankState` is the serialised published bank). `getStateInformation` writes `ContentHistory/Pool` (each distinct tree once, tagged `pool_id`) and `Content` entries with `revision`, `custom_font_path`, `lyrics_ref`, `blend_ref`. Legacy entries with inline `LyricManager`/`PresetBlend` children still load.
- `PresetBlend` state is embedded in the project and content journal, independent of files on disk. Slot edits report content gestures; undo/redo recalls bank configuration without changing numeric parameter undo or script grouping. Blend itself uses a standard SliderAttachment. Legacy state restores three Live look slots and Blend=0.
- Six or more snapshots show a red CPU/lag warning in the below-preview help area, with an initial eight-second priority display. Normal hover hints resume afterward; the warning remains the fallback until fewer than six slots are present. Heavy active effects and two-scene transitions, rather than dormant slot count alone, dominate rendering cost.

**Render scale (1):** render_scale (0.2-1.0, default 0.5)

### State Save/Restore
Uses wrapper XML format `<LyricVSTWrapper>` with `<PARAMETERS>` and `<LyricManager>` children. This prevents APVTS `replaceState()` from stripping lyric data during restore.

---

## PluginEditor — UI Layout and Flow

- Hover descriptions use `HoverHelp`, a small fixed text area beneath the preview instead of floating tooltip windows. Child controls inherit their nearest tooltip; unrelated windows are excluded. Preset dialogs have their own help area below the still preview, and export uses its settings hint area.
- Value-entry/reset boilerplate is removed from hover hints and inspector footers. The controls still support typing values and double-click reset.
- Preview visibility is centralized and excludes the entire lifetime of a preset overlay, including deferred dismissal, timer refreshes, and resizing. This prevents the native preview surface from covering Library or Save as; closing the dialog restores the preview.
- Preview quality scales shadow offsets along with the preview raster and preserves shadow softness. Glow/bloom use the same normalized radii at every quality; the extra blur downsample is capped so small previews do not collapse into a few pixels. Export still uses full quality.
- The script toolbar's **Split words** preserves word order/punctuation and existing one-word cues. Newly split multi-word cues become untimed. The whole split is one host undo gesture; undo restores original text and exact timing.

### Host undo and content revisions

- Ordinary controls use JUCE parameter attachments (begin/change/end gestures). Preset loading now brackets every changed parameter with host gestures too.
- A discrete `content_revision` parameter named **Content edit** is appended after all 50 visual/preview parameters. Never reorder or renumber existing IDs. The integer points to a content snapshot (lyrics/timing/custom-font path), letting the host restore non-numeric content through its normal parameter undo mechanism.
- Textual script commits alternate between `content_revision` (index 50) and the appended `script_revision` (index 51), preventing hosts that coalesce consecutive edits of one parameter from collapsing separate saved script changes. The maximum of the two live revisions selects the snapshot; undo/redo restores one channel's previous value. This also works after branching and project reload. Old projects default the new channel to zero. Visual parameter gestures, timing-only edits, and non-script font-path notifications retain their existing behaviour.
- Fresh IDs increase monotonically, including after undo, so branched redo states are never overwritten. `ContentHistory` is saved in the project wrapper. Old projects without the journal start from their restored content. Missing revision IDs are ignored, not interpreted as blank scripts; this parameter is an edit-history selector, not a musical modulation control.
- Live single-line typing stays local until Return/navigation/focus loss/editor close. Each saved change is one gesture; multiline paste, additions, word split, and timeline drag batch their changes. No-op edits create no gesture. While actively typing, normal text-editor undo still handles keystrokes.
- Host callbacks only queue a revision atomically. A processor-owned message-thread timer applies it even with the editor closed; the editor also drains pending changes before refreshing. Restoring content never sends an edit gesture back to the host. Host undo-history policy/shortcuts remain under the DAW's control; tests simulate standard parameter callbacks rather than claiming validation in every host.

### Layout
- Default size: 1280x820, resizable from 760x620 to 3280x2340; editor size is restored from project state
- `LyricLookAndFeel` and the shared `LyricTheme` palette provide charcoal surfaces, lavender accents, restrained borders, consistent rounded controls, and visible keyboard focus
- A 64px toolbar contains branding, preset selection, Library, Save as, and Export video; there is no redundant preset overflow menu
- At widths of 1100px and above, the workspace has a script rail, central 16:9 preview, and a focused design inspector; narrower windows combine Script/Design into one tabbed rail
- A fixed "Preview quality" label and quality slider (without percentage text) sit beside Focus in the preview header; calibrated logarithmic low/mid/high audio meters sit below the video
- Empty projects show a separate first-use preview with an Add lyrics action and a short script/timing/export guide. This UI is never rendered into video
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
6. Calls `getCurrentLookParams()` to sync all visual params to renderer
7. Checks `lyricManager.getStateVersion()` for state changes from setStateInformation

### Parameter Wiring
- `wireParameters()` adds listeners for the 37 retained parameter IDs; preview quality also uses a slider attachment. The 13 creative values are read from APVTS atomics when composing each preview/export parameter snapshot
- `parameterChanged()` stores values in `std::atomic<float>` members
- `getCurrentLookParams()` builds LookParams from all atomics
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

## DesignPanel — Visual Parameters

Eleven focused pages contain 73 sliders and the typeface selector:
1. **Typography:** size, brightness, opacity, tracking, line height, typeface, glow and bloom
2. **Audio response:** master and band sensitivity, spectrum influence
3. **Motion:** shake and camera zoom/rotation
4. **CRT texture:** scanlines, curvature, noise, chromatic separation, static, film grain
5. **Scene & light:** background, shadow, light-leak, and scene-tint settings
6. **Colour grade:** exposure, contrast, saturation and warmth applied to the finished frame
7. **Prism & echo:** directional channel separation and coloured spatial text copies (not temporal trails)
8. **Atmosphere:** coloured background gradient, edge shading and letterboxing
9. **Ink Bloom:** cue-relative watercolor arrival, expanding translucent wash, edge bleed, two pigment tints, paper tooth, previous-word stain and audio spread
10. **Background / foreground:** shared HSV colours with live swatches/hex readouts; foreground Hue/Saturation are the original text parameters
11. **Cut-Paper Stage:** individual word cutouts, rough edges, layered relief, print registration, layout scatter, quantized directional slide/tumble and audio nudges. When the cue advances, the previous cue's words (from `previousText`/`previousCueIndex`/`previousDuration` in the context) keep their settled pose and fly off in the arrival direction on the new cue's stop-motion clock, gone by the time the new words settle, drawn underneath them

The effects share `renderSoftwareFrame()` for preview/export. `LyricRenderContext` supplies seekable cue time and previous text. `MaterialPalette` maps contrast to the selected foreground/background; ink/paper never force their own palette. Vignette fades toward the background; letterboxing uses that colour. `MaterialGlyphField` caches cropped distance fields; Ink Bloom uses a wider margin for its wash. Cut-Paper wraps/scales words to the stage, grouping huge cues into at most 32 fragments without dropping words. Controls use grouped headings and percentage/multiplier/degree/EV/second units. See `CREATIVE_DIRECTIONS.md` for behaviour and usage.

Controls carry their page metadata; no parallel section-index arrays are required. Values use percentages or degrees where appropriate; hue sliders display a colour spectrum, and double-click restores defaults. `NonScrollSlider` forwards wheel gestures to the surrounding viewport instead of accidentally changing values.

The typeface selector uses `ParameterAttachment` to preserve the published 0..7 font automation range: values 0..5 are built-ins, and both 6 and legacy 7 display Custom. Host restoration never opens a chooser. A separate Choose font file action lets the user replace a custom font repeatedly; cancellation leaves the original value unchanged. The chosen path is saved as `custom_font_path` in project state.

---

## PresetManager

- 14 built-in presets: Classic CRT, Dreamy Glow, Retro Terminal, Glitch Wave, Soft Minimal, Afterhours, Neon Pulse, Silver Screen, Golden Hour, Ink Bloom, Tuff, Minimalist CRT, Night Signal and Cut-Paper Stage
- User presets stored in `~/Library/Hainstorm/LyricVST/Presets/` as XML on macOS (JUCE's `userApplicationDataDirectory` is `~/Library`)
- Presets persist visual, reactivity, shadow, film, light-leak, line-spacing and all 38 creative/palette/material values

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

1. **Host offline flag dependency:** Automatic start depends on the DAW reporting its bounce as non-realtime through VST3/AU. Supported hosts should do this, but a compatibility fallback may be needed for a host that does not.

2. **Static font globals (resolved):** custom fonts are now per processor (`CustomFontState` in `LookParams::customFont`); no font state is shared between plugin instances.

---

## UI Verification Targets

Configure with `LYRICVST_BUILD_TESTS=ON` and `LYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF` for local checks without installing a plugin.

- `LyricVSTEditorSnapshot <output.png> [width] [height] [scenario]` renders the actual JUCE editor with seeded lyric cues. Scenarios include `editor`, `minimal`, `empty`, `design`, `react`, `motion`, `crt`, `scene`, `focus`, `export`, `export-custom`, `export-armed`, `timing-armed`, `presets`, and `save`
- `LyricVSTEditorInteractions` (also registered with CTest) checks non-animated progress painting and direct value updates, clean UI text/branding, export navigation, saved preview quality, legacy font automation mapping and silent restoration, multiline lyric paste, linked selection, responsive timeline fitting, Command-Backspace, outside-click commits and native focus release, timing glow/transport-stop disarming, and safe teardown with preset overlays. Native focus checks require a macOS desktop session and window-services access; the command-line test registers itself as a UI process
- `LyricVSTExporterSmoke` feeds synthetic stereo audio through an offline processor pass and verifies decoded video frames. Default checks grading/gradient/letterboxing; `--ink`, `--paper` and `--paper-dark` compare actual encoded cue frames with the shared renderer. `--blend`, `--blend-swipe`, and `--blend-crt` automate Blend per offline block and compare the later encoded frame with its captured recipe (not the arm-time or final value). Each removes its temporary output. All seven modes are registered with CTest
- `LyricVSTAudioAnalyzerChecks` checks calibrated band levels across 44.1/48/96 kHz, different block sizes, input levels, mono/stereo/antiphase audio, silence, and reset
- `LyricVSTCreativeEffectsChecks` covers registry/defaults, automation ordering, new/legacy state, visible effects, caches/threads, palette inversion, material blend colour consistency, watercolor spread over time, cut-paper pose hold/arrivals/audio, and low-quality geometry stability. Optional directory argument writes visual review PNGs
- `LyricVSTHostUndoChecks` simulates host parameter callbacks and checks saved text vs live typing, single-gesture word split, punctuation/whitespace handling, exact timing restore, redo branches, project/legacy persistence, immediate edit-after-undo, custom font selection, slider gestures, preset callbacks and visible row refresh. It does not require or claim validation in a particular DAW.
- `LyricVSTPresetBlendChecks` covers continuous host gestures/automation, stable index 77, default slots, interpolation/hue wrap, immutable export snapshots, bank undo/redo, project and legacy restore, deterministic transitions/exact endpoints, identical-look CRT static, additional slot dots, the sixth-slot warning, safety limit, and compact layout. Optional directory argument writes transition review PNGs. The complete CTest suite now has 13 tests (`LyricVSTTemplateChecks` covers templates, preset references, banks, the demo and the tour).
- Additional snapshot scenarios: `grade`, `prism`, `atmosphere`, `afterhours`, `neon`, `silver`, `golden`, `ink`, `palette`, `paper`, `blend`, `blend-warning`, `blend-entered`. Interaction tests check all eleven narrow inspector layouts and value-unit round trips
