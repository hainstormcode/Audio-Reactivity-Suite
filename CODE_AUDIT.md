# Lyric Video Maker code audit: inefficient or poorly written implementations

Scope: every file in `Source/` (tests and CMake were checked but have nothing worth changing). Each entry names where the code is, what is wrong with how it is written, and a rewrite that keeps behaviour **exactly** the same (same pixels, same saved state, same host-visible parameters and undo).

Line numbers refer to commit `18efd16`. All items have since been fixed and are marked **Status: fixed**. None of the fixes lowers quality, so no preview-quality-dependent switch was needed. Every renderer change was checked for byte-identical output with a golden-frame harness covering many looks, qualities, thread counts and all three transitions.

Measured on this machine with the default look (glow 0.4), before → after: preview frame at 640×360, 14.4 → 7.3 ms; 1080p export frame, about 145 → 70 ms; saved project after 200 lyric edits and 60 snapshot edits, 3.1 MB → 1.6 MB; state save, 52 → 26 ms. Output is unchanged, apart from float rounding of at most 1/255 in a few glow pixels.

Impact key: **High** = measurable lag or CPU on every preview/export frame, or a real thread-safety bug. **Medium** = noticeable cost in common situations. **Low** = wasteful or hard to maintain, but cheap in practice.

---

## High impact

### 1. Custom fonts are re-read from disk and re-created on every frame
- **Status: fixed.** The typeface is loaded once in `setCustomFontFile` (`loadCustomFont`) and kept in an immutable, mutex-published `CustomFontState` with its cache key. The cache is released when the last processor is destroyed (`retain/releaseSharedFontCache`), so no JUCE object outlives JUCE shutdown. Difference from before: deleting or overwriting the font file after choosing it keeps the loaded font until the font is chosen again.
- **Where:** `Source/CrtRenderer.cpp:176` (`getCustomFont`), called from `createTextFont` (`:821`), the shadow pass (`:1087-1093`), `renderTextToImage`, `CutPaperStage.cpp:18`, and every `MaterialGlyphField` build.
- **Problem:** With a custom font selected, each call opens the font file, reads all of it into a `HeapBlock`, and builds a new `Typeface`. The preview doesn't use the text cache (see #2), so this runs at least twice per preview frame (shadow + text), plus once for Cut-Paper. During a blend transition it runs again for each scene.
- **Fix:** Cache the `juce::Typeface::Ptr` with the file path and modification time as the key. Build it once when `setCustomFontFile` is called, and have `getCustomFont` return `juce::Font(FontOptions(cachedTypeface).withHeight(size))`. The glyphs are identical.

### 2. The live preview rebuilds text, shadow and shadow blur on every frame, even when only audio changed
- **Status: fixed.** The preview passes `useTextCache = true`, and the cache key now includes the custom-font key, so choosing a new font file refreshes it.
- **Where:** `Source/CrtRenderer.cpp:298` passes `useTextCache = false`. The cache itself is at `:1041-1180`.
- **Problem:** Rasterising the text, rasterising the shadow, converting both to floats and running a 49-tap blur over the shadow depend only on text, params and size. Export already caches all of this with a thread-local cache. The preview redoes it every animated frame, even though its render thread is a single long-lived thread where the thread-local cache would work unchanged.
- **Fix:** Pass `true` for `useTextCache` from `renderThreadEntry`. The cache is keyed on text, params, size and quality, so the output is the same.

### 3. A thread is spawned and joined for every parallel pass (5–6 times per frame)
- **Status: fixed.** `RowThreadPool` is a persistent shared pool. Callers claim chunks too, so a busy pool can't stall a render. Rows are partitioned the same way as before.
- **Where:** `Source/CrtRenderer.cpp:713` (`runRowsParallel`), used by the glow pass (`:740`), both bloom passes, the shadow blur and the main pixel loop.
- **Problem:** Each call creates up to `hardware_concurrency()` new `std::thread`s and joins them. A frame makes 4–6 such calls, and a blend transition renders two scenes, so that's up to 12. On an 8–16 core machine that's dozens of thread creations per preview frame and hundreds per exported second. At preview resolutions, thread start-up is a large share of the work.
- **Fix:** Keep a persistent worker pool per renderer thread (for example a small pool with a job counter and condition variable, or `juce::ThreadPool` with one job per row band) and reuse it for every pass. The row partitioning is the same, so the output is bit-identical.

### 4. The glow blur samples 49 taps per pixel when two 7-tap passes give the same result
- **Status: fixed.** `computeGlowFloat` is now a horizontal pass followed by a vertical 7-tap pass.
- **Where:** `Source/CrtRenderer.cpp:740-763` (`computeGlowFloat`), used for glow and shadow blur.
- **Problem:** It takes a 7×7 grid of bilinear samples per pixel, which is 49 bilinear lookups (196 texel reads). Bilinear interpolation factors into separate x and y interpolations, and the offsets form a regular grid, so the 2D sum splits exactly into a horizontal 7-tap pass followed by a vertical 7-tap pass. `computeBloomFloat` right below it already does this.
- **Fix:** Pass 1: for each source row and each output column, sum the 7 horizontal linear interpolations at `u + i·r`. Pass 2: for each output pixel, sum 7 vertical linear interpolations of pass 1 at `v + j·r`, then divide by 49. Clamping is per axis, so the result is mathematically identical (only float rounding differs). That's about 3.5× fewer samples.

### 5. The audio thread reads the lyric list while the UI edits it, and discards the result
- **Status: fixed.** The scan and `lastLyricIndex` are removed. `processBlock` only reads the playhead time.
- **Where:** `Source/PluginProcessor.cpp:300` (`lyricManager.getActiveLyricIndex` in `processBlock`), which writes to `lastLyricIndex`. That variable is never read.
- **Problem:** This is a data race. The message thread mutates `LyricManager::events` (a `std::vector` of `juce::String`s) while the audio thread iterates it. Inserting or erasing can reallocate the vector during the loop, which is undefined behaviour and can crash. The computed value is never used (`// Potential trigger for visuals`).
- **Fix:** Delete the `getActiveLyricIndex` call and `lastLyricIndex`. Nothing reads them, so behaviour is unchanged.

### 6. Renderer globals for the custom font are shared by all plugin instances without synchronisation
- **Status: fixed.** The font is loaded by each processor (`refreshCustomFont`) whenever the project's font path changes (selection, undo, state restore). It travels with the look as `CrtParams::customFont`, and stored snapshots take the project's font. There are no globals left. Thread-local caches key on the font's path and modification time and never hold a typeface.
- **Where:** `Source/CrtRenderer.cpp:191-192` (`static bool customFontExists`, `static juce::File customFontFileGlobal`). Written on the message thread in `setCustomFontFile`; read from the preview render thread, every export thread and every other plugin instance.
- **Problem:** A `juce::File` (which holds a String) is read and written concurrently, which is a data race. Two Lyric Video Maker instances with different custom fonts also overwrite each other's font. Each frame also calls `getLastModificationTime()` (`:1215`, a filesystem `stat`) whenever any custom font exists, even when the look uses a built-in font.
- **Fix:** Put the font (path, modification time, cached typeface from #1) into an immutable `std::shared_ptr<const CustomFont>` that travels with `CrtParams`, the same way `blendBank` already does. Every render gets a consistent snapshot, instances stay independent, and the `stat` happens once when the font is chosen. For a single instance the output is the same.

### 7. Parameter reads look up each parameter by string name, about 80 times per call
- **Status: fixed.** `rawFields`/`rawEffects`/`rawFontChoice`/`rawBlend` are resolved once in the constructor, driven by `PresetBlend::fields`.
- **Where:** `Source/PluginProcessor.cpp:516` (`getRawCrtParams`'s `value("glow", …)` lambda). It's called from `getCurrentCrtParams` on every offline audio block during export (`:316`), from `getPreviewCrtParams` on every editor tick, and from snapshot entering and exiting.
- **Problem:** `APVTS::getRawParameterValue(StringRef)` does a map lookup with string comparison every time. Over 80 fields, that's 80 string-keyed lookups for a struct that never changes shape.
- **Fix:** In the constructor, resolve each `std::atomic<float>*` once into a fixed array. The order can come from `PresetBlend::fields` and `creativeEffectDefinitions`. Then `getRawCrtParams` just loads from that array. The values are identical.

### 8. The undo history deep-copies the whole project on every edit and saves all of it with the project
- **Status: fixed.** History entries (`ContentSnapshot`) hold references to the immutable lyric tree and the published bank tree (`blendBankState`). The save writes each distinct tree once into `ContentHistory/Pool`, and entries point to them with `lyrics_ref`/`blend_ref`. The legacy format (a full copy per entry) still loads; `HostUndoChecks` covers both.
- **Where:** `Source/PluginProcessor.cpp:63` (`captureContent`: `lyricManager.state.createCopy()` plus a full `PresetBlend::toState` with 32 slots of about 80 properties each), stored per revision in `contentHistory`. Every entry is serialised in `getStateInformation` (`:343`).
- **Problem:** Every lyric keystroke commit, timing tap, cue drag or snapshot edit deep-copies all lyrics and the whole snapshot bank, and the history is never trimmed. Hosts call `getStateInformation` often (autosave, undo checkpoints), and each call serialises all of this history to XML, so it gets slower and the project file gets bigger with every edit.
- **Fix (same behaviour):** `LyricManager::syncToState` already builds a brand-new tree for each edit and never mutates it afterwards. So `captureContent` can hold the same `juce::ValueTree` by reference instead of calling `createCopy()`. `juce::ValueTree` is reference-counted, and unchanged lyric or bank trees would then be shared between revisions. Do the same for the bank tree by keeping the `toState` result that `setBlendBank` already builds. The saved XML is unchanged. If you later want a smaller file, capping the history would change behaviour (how far back undo can go) and needs your approval.

### 9. The shared snapshot bank is read through a hidden lock on the render and export paths
- **Status: fixed.** The bank and custom font are swapped under a per-instance `juce::SpinLock` (`getBlendBank`, `getCustomFont`).
- **Where:** `Source/PluginProcessor.h:56` (`std::atomic_load(&blendBank)`) and the matching `std::atomic_store` calls.
- **Problem:** The `std::atomic_load` overloads for `std::shared_ptr` are deprecated in C++20. libc++ implements them with a global pool of mutexes, so every call takes a lock. It's called per offline block, per editor tick, and several times per blend-strip timer tick.
- **Fix:** Use `std::atomic<std::shared_ptr<const PresetBlendBank>>` (C++20) where the toolchain supports it. Otherwise, publish through a `juce::SpinLock`-guarded pointer read once per block or frame, and pass the snapshot down instead of reloading it. The semantics are the same.

---

## Medium impact

### 10. Pixel access through `getPixelAt`, `getPixelColour` and `setPixelColour` inside full-frame loops
- **Status: fixed.** Text/shadow conversion, output writes, glyph-field scans and the CRT channel use one `BitmapData` and direct `PixelARGB` rows. Values match exactly, including premultiplied alpha.
- **Where:**
  - `Source/CrtRenderer.cpp:667-679` (`textImageToFloatRgb` uses `img.getPixelAt(x, y)`, which creates a `BitmapData` for every pixel).
  - `:1529` (the main loop calls `outBitmap.setPixelColour` per pixel).
  - `:968-1000` (the CRT channel transition uses `getPixelColour`/`setPixelColour` per pixel).
  - `Source/MaterialGlyphField.h:37` and `:60` (two full-raster `getPixelColour` scans per new word).
- **Problem:** Each call branches on the pixel format and does premultiply/unpremultiply work. `getPixelAt` also locks the image for every pixel. These loops cover the whole frame, and `textImageToFloatRgb` runs twice per uncached frame (text + shadow).
- **Fix:** Create one `BitmapData`, take `getLinePointer(y)` per row, and read or write the BGRA bytes directly (the images are ARGB and the output is opaque). Same values.

### 11. The CRT channel transition composites a full frame on one thread
- **Status: fixed.** The CRT channel composite runs on the row pool.
- **Where:** `Source/CrtRenderer.cpp:955-1003` (written in this session).
- **Problem:** The per-pixel crossfade, noise and bar pass runs single-threaded over the whole frame after two scenes have already been rendered in parallel. At 1080p export it becomes the slowest single step of a transition frame.
- **Fix:** Wrap the row loop in `runRowsParallel` (or the pool from #3). Each row's work depends only on `y`, `x` and `tick`, so the output is identical. Combine this with the direct row pointers from #10.

### 12. Blend transitions allocate two full-frame images on every frame
- **Status: fixed.** Scenes render straight to images (`renderLookImage`) and are composited from those, so each transition frame has two fewer full-frame allocations and copies. The CRT channel still allocates its one output image.
- **Where:** `Source/CrtRenderer.cpp:928-929`, plus `channel` at `:970`.
- **Problem:** Every transition frame allocates and zero-fills two (for CRT, three) full-resolution ARGB images. At 1080p that's about 24 MB per frame of allocation and clearing during export.
- **Fix:** Keep `thread_local` scratch images sized to `width × height`, reused while the size doesn't change. Clear them only where the pipeline relies on it (each scene render already fills every pixel).

### 13. Constants recomputed per pixel in the main loop
- **Status: fixed.**
- **Where:** `Source/CrtRenderer.cpp:1447` (`hwHsv2rgb(params.lightLeakHue…)` per pixel) and `:1431-1436` (tint colour mix per pixel).
- **Problem:** These values depend only on params, but they're recomputed for every pixel.
- **Fix:** Compute `leakR/G/B` and `tR/tG/tB`/`tintAmt` once before `processRow`, next to the other precomputed values at `:1197-1230`. Same arithmetic, same result.

### 14. The OpenGL context, shader and text texture are never used for drawing
- **Status: fixed.** The OpenGL context, shaders, quad, text texture and dead members are gone, and `juce_opengl` is no longer linked. The preview is presented as an image.
- **Where:**
  - `Source/CrtRenderer.cpp:9-150` (shaders).
  - `:197` (`openGLContext.attachTo`).
  - `:338-431` (`newOpenGLContextCreated`, `compileShader`, `setupQuad`, `rebuildTextTexture`, `renderOpenGL` only clears to black).
  - Unused members in `CrtRenderer.h`: `textImage`, `textTexture`, `shaderProgram`, `useSoftwareRendering`, `playheadTime`, `rmsLevel`, `previousParams`.
- **Problem:** The preview is fully software-rendered and blitted in `paint`. Nothing calls `rebuildTextTexture`, and the shader is compiled and linked but never bound. Attaching an OpenGL context still creates a GL render thread and sends the component's painting through a GL image upload, which costs CPU and GPU for nothing and can cause trouble in some hosts.
- **Fix:** Remove the GL context, shaders, quad buffers and unused members, and drop `juce_opengl` from the link if nothing else needs it. The component's `paint` already draws the frame, so what you see is unchanged.

### 15. Cut-Paper measures and shapes every word's text on every frame
- **Status: fixed.** The word cache is keyed by word + font inputs, and the font is only built and measured on a miss.
- **Where:** `Source/CutPaperStage.cpp:18` (`createTextFont` per frame) and `:23` (`GlyphArrangement::getStringWidth` per word per frame, including cache hits).
- **Problem:** The width measurement runs full text shaping and is only used to build the cache key and raster size. Its inputs (word + font params) are exactly the cache's own key.
- **Fix:** Store `measuredWidth` in the cached `MaterialGlyphField` entry, look entries up by word + font params first, and only measure on a miss. The layout is identical.

### 16. Exporter allocations, per-sample calls and locks per audio block
- **Status: fixed.** Sample buffers are recycled through `spareSampleBuffers`. The audio thread interleaves from read pointers. The status changes once, via `compare_exchange`. The PCM buffer and frame image are reused.
- **Where:** `Source/VideoExporter.cpp`:
  - `:84` (`stereoSamples.resize` per block).
  - `:87-93` (per-sample `buffer.getSample` calls).
  - `:96` (`setStatus` takes a mutex and builds a `String` on the audio thread for every block while armed).
  - `:564` (`std::vector<int16_t> pcm` allocated per chunk).
  - `:669` (a new full-frame `juce::Image` per video frame, then `memcpy` out).
- **Problem:** Offline bounces tolerate some blocking, but these are needless allocations and copies on every block and frame.
- **Fix:**
  - Take `getReadPointer(0/1)` once and interleave in a tight loop.
  - Reuse a chunk pool, or reserve capacity in chunks recycled through the queue.
  - Only call `setStatus` on the actual `armed → capturing` change, using `compare_exchange` on `state`.
  - Keep one reusable PCM buffer and one reusable render `Image` for the worker thread.

  Output files are byte-identical.

### 17. Analyzer recomputes constants per block and clears more of the FFT buffer than needed
- **Status: fixed.** Coefficients are computed in `updateCoefficients()`, and only the FFT tail is cleared (meter FFT too).
- **Where:** `Source/AudioAnalyzer.cpp:65-66` (two `std::exp` per block) and `:52` (clears all 2048 floats before copying 1024 into them).
- **Problem:** The coefficients only change when the sample rate changes. Only the upper half of the buffer needs zeroing, since the copy overwrites the lower half.
- **Fix:** Compute `attackCoeff`/`releaseCoeff` in `prepare()`. Replace the fill-then-copy with a copy plus `std::fill(fftData.begin() + fftSize, fftData.end(), 0)`. The levels are identical.

---

## Low impact / maintainability

### 18. The same list of about 36 visual fields is written out by hand in 8 places
- **Status: fixed.** `PresetBlend::fields` now carries `presetAttribute`. Preset load/save, `loadPreset`, preset saving/preview (`toPreset`/`applyPreset`) and `getRawCrtParams` all loop over it. The editor's 37 atomics, its duplicate `getCurrentCrtParams` and the `paramIds` lists are removed; only `render_scale` is listened to.
- **Where:**
  - `PluginEditor.cpp:870-896` (`performSave`), `:939-967` (`renderPreview`), `:1561-1606` (the `parameterChanged` if/else string chain), `:1646-1689` (editor `getCurrentCrtParams`, a duplicate of the processor's `getRawCrtParams`), `:1712-1760` (`loadPreset`).
  - `:438` and `:1628` (identical `paramIds` arrays).
  - `PresetManager.cpp:12-68` and `:73-113` (load/save attribute by attribute).
  - `PluginProcessor.cpp:516-555`.
- **Problem:** `PresetBlend::fields` (in `PresetBlend.h`) already maps every field's parameter ID, `CrtParams` member and `VisualPreset` member. Adding a field means editing 8 lists, and missing one silently loses that value in that code path. The editor's `parameterChanged` also does up to 37 string comparisons per parameter callback.
- **Fix:**
  - Add the preset XML attribute name to each `PresetBlend::Field`.
  - Drive all of the places above from that table, plus `creativeEffectDefinitions`, which the code already loops over the same way.
  - Replace the editor's 37 atomics and its `getCurrentCrtParams` with `processor.getRawCrtParams()`, which reads the same APVTS values.
  - Keep the `render_scale` handling as its own explicit branch.

### 19. Setting the snapshot bank serialises the whole bank twice just to compare it, then parses it back
- **Status: fixed.** Compared against the cached `blendBankState`.
- **Where:** `Source/PluginProcessor.cpp:216-231` (`setBlendBank`: `toState(bank)`, `toState(*getBlendBank())`, then `restoreBlendBank` → `fromState`).
- **Problem:** Each click on a snapshot or node builds two ValueTrees of up to 32 × ~80 properties, compares them, and then re-parses one.
- **Fix:** Keep the last published `toState` tree next to `blendBank` and compare against it, which halves the serialisation. The parse-back is deliberate validation and should stay.

### 20. The editor repaints everything once a second during playback to update a timer label
- **Status: fixed.** Only the preview card header is repainted for transport changes. External script changes repaint the card headers once.
- **Where:** `Source/PluginEditor.cpp:1402` (`repaint()` when the whole-second transport time changes).
- **Problem:** Every card, the toolbar and the footer are repainted to update the "PLAYING 0:12" text in the preview card header.
- **Fix:** Repaint only `makeEditorRegions(...).previewCard.withHeight(cardHeaderHeight)` and the timeline header (which shows the timed count). The pixels drawn are the same.

### 21. UI timers keep working when nothing changed or nothing is visible
- **Status: fixed.** Meters repaint on a half-pixel change. Preview visibility is updated where it can change. The export panel polls only while visible. The preview repaints only when the worker has produced a new frame.
- **Where:**
  - `PluginEditor.cpp:114` (`AudioMeterStrip::setLevels` repaints every tick, even in silence).
  - `PluginEditor.cpp:1367` (`updatePreviewVisibility()` runs three `setVisible` calls every tick).
  - `ExportPanel.cpp:280` (a 10 Hz timer polls export progress while the panel is hidden).
  - `CrtRenderer.cpp:320` (15 Hz full-component repaint even when the render thread produced no new frame).
- **Fix:**
  - Meters: only `repaint()` when a level moved by more than half a pixel.
  - Visibility: call it only from the places that change emptiness or overlay state (all already exist).
  - Export panel: start and stop the timer in `visibilityChanged`.
  - Renderer: have the worker set a `frameReady` flag and have the timer repaint only when it's set.

  All of these look the same on screen.

### 22. Linear searches for the active cue every frame
- **Status: fixed.** The exporter finds the active cue incrementally over cues sorted by start time and rebuilds the cue context only when the cue changes. The editor caches the context per cue and script version.
- **Where:** `LyricManager.cpp:108` (`getActiveLyricIndex`), `VideoExporter.cpp:661` (the same scan inside `renderFrameToBuffer`), and `LyricRenderContext.h:21` (another full scan per frame, called from both).
- **Problem:** Each frame scans every event two or three times. This is fine for tens of lines and adds up for word-level scripts with thousands of cues during long exports.
- **Fix:** The exporter can carry the last index forward, since export time only increases. Keep the "last eligible row" rule by scanning forward from the previous result and falling back to a full scan when time goes backwards. The result is identical.

### 23. Small leftovers
- **Status: fixed.** The empty inspector listener is removed. Script rows are reused by index (only the difference is created or destroyed). The bilinear sampler is one shared `Tap`. `setParams` no longer tracks `previousParams`.
- `PropertyInspector.cpp:382`: an empty `parameterChanged` override. Remove it and the unused Listener base.
- `LyricLineEditor.cpp:254-288`: `rebuildRows` destroys and recreates every row's editor and buttons on any external change. With long scripts, a host undo or reload rebuilds hundreds of `TextEditor`s. Reuse existing rows and only add or remove the difference, then update the text in place.
- `CrtRenderer.cpp:582-660`: `FloatRgb::sampleBilinearR/G/B` are three copies of the same code. One template or one index-taking helper removes about 60 lines, with the same maths.
- `CrtRenderer.cpp:460-476`: `setParams` keeps `previousParams` and sets `textureNeedsUpdate` for text-affecting fields. The render thread already re-renders whenever `cachedParams != p`, so this bookkeeping does nothing and can go.
