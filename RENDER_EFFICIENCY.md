# Render efficiency changes (November 2026)

For the Mac build agent. These changes were made and measured on Windows
(Ryzen 7 3700X, 16 threads, GTX 1660 Super). They apply to all three products:

- **Lyric Video Maker and Audio Playground**: `Source/` (shared by both).
- **Timing Lab**: `TimingLab/Source/`, which has its own copies of the same files.

The renderer files in both folders now carry the same changes. `RenderKit.h`,
`AudioVisual.cpp` and `Transitions.cpp` are byte-for-byte the same in both.
`LookRenderer.cpp` differs only by Timing Lab's own `sceneApart` block, which
was there before.

## Why

Exporting was slow, and switching the encoder (NVIDIA NVENC on the GPU, or
Media Foundation on the CPU) made no difference. Handing a frame to the
`ffmpeg` encoder takes about 2 ms. **Drawing the frame** took 300+ ms at 1080p.
So all the work went into the renderer. Nothing in the encoder or the
export pipeline changed.

## Results (Windows, 1080p unless noted)

| What | Before | After |
|---|---|---|
| Timing Lab, "invincible" project, export at 1080p | 2.9 frames/s | 4.8 frames/s |
| Timing Lab, "invincible" project, export at 4K | 0.86 frames/s | 1.32 frames/s |
| LVM factory look "Driven Sound", render only | 366 ms/frame | 244 ms/frame |
| LVM factory look "TV City", render only | 330 ms/frame | 191 ms/frame |

The speed-up on the Mac may be smaller. Change 1 fixes a Windows-specific
memory cost, and macOS's allocator already kept large blocks around. The
threading changes (3 and 5) should help on both.

## The changes

### 1. Large buffers are reused between frames (`RenderKit.h`)

- `LayerMemory`: a pool of large blocks (256 KB and up). Blocks are given back
  to the pool when freed and handed out again for a request of the same size.
  Each frame asks for the same sizes, so a matching block is nearly always
  waiting. The pool keeps at most 1.5 GB and drops the oldest blocks past that.
- `LayerAllocator` / `LayerChannel`: the allocator that draws from the pool.
  `FloatRgb::r/g/b` are now `LayerChannel` (a `std::vector<float, LayerAllocator<float>>`),
  no longer a plain `std::vector<float>`.
- `FloatRgb::resizeForOverwrite`: sizes a layer without zero-filling it, for
  passes that write every value (blur passes, downsampling). It works because
  `LayerAllocator::construct(p)` with no value default-constructs, so the
  floats are left uninitialised. `resize()` still zero-fills, as before.
- `LayerMemory::release()` frees the whole pool. Both `VideoExporter.cpp` files
  call it when an export ends, so an idle app doesn't hold the export's memory.
- **Why:** each frame made and dropped several float layers of tens of MB
  (an overscanned layer is up to three times the frame). Windows hands blocks
  that large back to the system when freed, so every frame faulted them in
  again page by page. That zeroing was nearly half of the main thread's time.

### 2. Working images come from the same pool (`RenderKit.h`)

- `LayerImageType` (a `juce::ImageType`) and `layerImage()`: JUCE software
  images whose pixels come from `LayerMemory`. They draw through
  `juce::LowLevelGraphicsSoftwareRenderer`, exactly as `SoftwareImageType` does,
  and clearing a reused block is split across the render threads.
- Used in place of `juce::SoftwareImageType()` throughout the render path:
  `LookRenderer.cpp`, `AudioVisual.cpp` and `Transitions.cpp`, plus in Timing
  Lab `TimingRender.cpp`, `ClipEffects.cpp`, `SubjectStages.cpp` and
  `TimingTransitions.cpp`. UI images (previews, editors) were not changed.
- `LookFrame::shade()`'s output image is no longer cleared first, because every
  pixel is written.
- Visual effect: none.

### 3. Visualizers draw on all threads (`RenderKit.h`, `LookRenderer.cpp`, TL `ClipEffects.cpp`)

- `drawInBands(image, draw, threads)` splits an image into horizontal bands.
  It calls `draw` once per band, each on its own render thread, with a
  `juce::Graphics` clipped to that band.
- Used for the audio visualizer layers (`vizImg`, `overlayImg`, the
  materials' visualizer layer, and Timing Lab's clip-effects visualizers).
- **Rule:** the `draw` function must draw the same thing every time it is
  called, because it runs once per band. `AudioVisual::draw` does. Don't use
  `drawInBands` for drawing that also collects state (for example the Living
  Letters vine shapes). That's why the materials' `layer` lambda only bands the
  visualizer call (`banded = true`).
- **Why:** JUCE's software renderer fills pixels on the calling thread only.
  The skyline's large gradient towers kept every other core idle.
- Visual effect: none (each band is clipped to its own rows).

### 4. Aurora: one parallel pass instead of ~2,700 gradient fills (`AudioVisual.cpp`, `drawAurora`)

- The ray positions, colours and brightness are worked out exactly as before.
  Instead of one `ColourGradient` + `fillRect` per ray (about 2,700 a frame,
  each building its own lookup table), the rays are laid into one image. Its
  rows are split across the render threads, and it is drawn once with
  `drawImageAt`. Each pixel blends the rays in the same order as before:
  clear at the ray's top, brightest 85% of the way down, clear at its bottom,
  with partly covered edge pixels.
- It covers `g.getClipBounds()`, so inside `drawInBands` each band only
  computes its own rows.
- Visual effect: none visible. A test frame compared before and after was
  pixel-identical.

### 5. Single-threaded steps now use the render threads (`RenderKit.h`, `LookRenderer.cpp`)

- `textImageToFloatRgb(img, out, pad, rows, numThreads)` converts and clears
  rows in parallel. It used to run on one thread and zero-fill a full
  overscanned layer first.
- `downsampleBox(src, dst, factor, numThreads)`: rows in parallel.
- The glow source mix (`litWithViz`: text plus a quarter of the visualizers)
  is done row by row in parallel, no longer as a serial copy plus add.
- `RowThreadPool::run`: eight chunks per thread instead of one (rows differ a
  lot in cost), and never more helper threads than the caller asked for.
  The Render Effort slider is respected again.
- Visual effect: none (every row is computed the same way).

### 6. Noise: an integer hash replaces the sine hash (`RenderKit.h`, `hwNoise2d`)

- `hwNoise2d` gets each lattice point's random value from the new
  `hwLatticeRandom(int x, int y)`, an integer hash with 24-bit output.
  It used to call `hwRandom()`, the shader-style `fract(sin(x*12.9898 + y*78.233) * 43758.5)`.
  `hwRandom` is still there but nothing in the noise path calls it now.
- **Why:** the CRT noise, static and film grain call `hwNoise2d` several times
  per pixel, each with four `sin()` calls. At large arguments that was a big
  share of the shading time.
- **Visual effect (the one change you can see):** the noise looks the same
  (smooth value noise of the same size and strength, and a new random field
  every 1/30 s), but the exact speckle pattern differs from older builds.
  This affects CRT noise, static, film grain and anything else that uses
  `hwNoise2d` (Timing Lab's `TimingTransitions.cpp` also does). It is the same
  on every platform, and preview and export still match. Any check that
  compares rendered noise pixel-for-pixel against a saved image would need a
  new reference. None of the Windows checks did.

## Mac results (Apple M3 Pro, 12 threads)

Checked on the Mac after pulling these commits: everything builds, and all
of Lyric Video Maker's and Audio Playground's checks (22) and Timing Lab's
pass, Timing Lab's under AddressSanitizer too.

- `LyricVSTLookFilm`, 1920x1080, render only: TV City 80 ms a frame,
  Driven Sound 97 ms a frame.
- The same 25 frames from the build before these commits and after differ
  only by the grain pattern (change 6): a mean difference under 4/255,
  nothing over 40/255, and none at all once blurred.
- No Mac-only code needed changing. The Mac's video decoder already
  reuses its frame images, and macOS keeps large freed blocks itself
  (change 1 matters less here).

## Tools

- `TimingLabExportProbe` (built with `LYRICVST_BUILD_TESTS`): loads a
  `.timinglab` project and either times its frames (with each stage's cost
  from `RenderCost`) or runs the app's real export for a while and reports
  frames per second. Usage is at the top of `TimingLab/Tests/ExportProbe.cpp`.
- `LyricVSTLookFilm` now also prints the average render time per frame,
  without the PNG writing, which takes longer than the rendering.

## Tried and dropped

- Rendering two or three frames at once: only 8–10% faster, at the cost of
  much more memory.
- `/fp:fast` and `/arch:AVX2` with MSVC: no measurable gain.
- Pausing the live preview during an export: the export page covers the
  preview, so it wasn't rendering anyway.
- Working out glow-blur taps on the fly instead of from a table: the output
  was identical, but there was no gain.

## Note on `\n` when editing files from a shell

During this work, edits made through shell heredocs (`python - <<'EOF'`,
`sed`) sometimes turned the two characters `\n` inside C++ string literals
into a real line break. That breaks the code ("newline in string literal").
Write such edit scripts to a file and run them, or use a file-editing tool.
Also keep each file's existing line endings: most sources here are CRLF.

## Checklist for the Mac build

1. Build everything with `LYRICVST_BUILD_TESTS=ON` and
   `LYRICVST_BUILD_TIMINGLAB=ON`, and run `ctest`.
2. Export one project with visualizers (aurora, skyline) and CRT noise from
   each app and look at it. Everything should look as before except the grain
   pattern (change 6).
3. Optional: run `LyricVSTLookFilm` on `FactoryLooks/LyricVideoMaker/TV City.xml`
   at 1920x1080 and `TimingLabExportProbe` on a real project, and compare
   against a build from before these commits to see the Mac speed-up.
