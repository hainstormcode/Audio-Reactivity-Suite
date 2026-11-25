# Suite review: Lyric Video Maker, Audio Playground and Timing Lab

November 2026, at commit `fec4cd9` (branch `commercial`). A review only: nothing in the code was changed.

> **Status, 10 November 2026.** Work on these findings has started; see "What has been done since" at the end. H1 below is wrong: all three products have been built and run on Windows.

Scope: `Source/` (Lyric Video Maker and Audio Playground, LVM and AP below), `TimingLab/Source/` (Timing Lab, TL), the CMake files, the build scripts and the existing documents. It looks for bugs, security problems, inefficiency, and features that are half done or poorly done, then lists where the apps have drifted apart, and ends with suggestions.

## How to read this

**How far the review went.** About 95,000 lines. Read line by line: the plug-in processor, the exporter and encoder process, the frame, look and transition renderers' structure and output stages, `RenderKit.h`, the preview, the audio analyser, project, preset and bank loading, the app engine, the song decoder and transport, and in Timing Lab the renderer, video reader, Mac decoder, project loading and export loop. Skimmed by structure and search rather than read in full: `PluginEditor.cpp`, `DesignPanel.cpp`, `TimelineComponent.cpp`, `LyricLineEditor.cpp`, `LayerTimeline.cpp`, `SubjectTracker.cpp`, `SubjectEntrances.cpp`, `ClipWindow.cpp`, `MaskEditor.cpp`, the visualizers, Watercolor, Cut-Paper and the letter effects. Those files may hold findings this review does not have. Nothing was built and no test suite was run; one finding was checked by running the shipped `ffmpeg`.

**Confidence labels.**
- **Verified**: checked by running something.
- **Read**: follows directly from the code as written.
- **To verify**: likely from the code, but depends on behaviour outside it (JUCE internals, a host, a file type) that was not tested.
- **Known**: already written down in `HANDOFF.md` or another document as accepted. Listed so this is one complete picture.

**Severity.** High: wrong output a customer will see, data loss, or a ship blocker. Medium: real but limited, or only in some setups. Low: minor, cheap in practice, or maintenance cost.

**A note on the baseline.** The code is unusually careful about hostile input, thread shutdown and Windows process handling, and `CODE_AUDIT.md` shows an earlier efficiency pass fully applied. There are no `TODO` or `FIXME` markers in either source tree. Most of what follows is therefore about the edges: colour, time bases, the Windows port, and the cost of keeping two copies of the engine.

## The ten things that matter most

| # | Finding | Where | Severity |
|---|---|---|---|
| 1 | Exported H.264 is encoded with the BT.601 matrix and carries no colour tags, so HD players show shifted colours | B1 | High, verified |
| 2 | Windows has never been built or run, for any of the three products | H1 | High, known |
| 3 | No autosave or crash recovery in any app | H3 | High |
| 4 | Timing Lab discards the alpha of imported video, so LVM's and AP's own transparent exports cannot be laid over footage in it | B10 | High |
| 5 | Two copies of the engine: 30 shared files have drifted, and every fix (including #1) must be made twice | D0 | High (maintenance) |
| 6 | Timing Lab restarts the video decoder whenever a clip's shown size changes, which is every frame of an animated scale | E1 | High |
| 7 | Cut-out mattes are rebuilt single-threaded with about fifteen full-frame allocations per frame | E2 | High |
| 8 | A cut-out still tracking at export renders empty after a silent two-minute wait per frame | B9 | Medium |
| 9 | Only the export frame rate is saved with a project; size, bitrate, format and destination are not | H2 | Medium |
| 10 | The preview's clock loses precision with uptime, so AP and untimed LVM previews stutter after a few days awake | B2 | Medium |

---

## 1. Bugs

### B1. Exports use the BT.601 colour matrix and are untagged. High, verified.
`Source/VideoExporter.cpp:521-556` (`encoderCommand`), and the same lines in `TimingLab/Source/VideoExporter.cpp`.

The command converts BGRA to `yuv420p` with no matrix and no colour flags. Checked with the ffmpeg in `build-mac/build-asan`: a pure red 1280x720 frame through the exact arguments comes out as Y=81 U=91 V=240, which is BT.601 red (BT.709 red is Y=63 U=102 V=240), and `ffprobe` reports `color_space`, `color_transfer`, `color_primaries` and `color_range` all `unknown`.

Players and upload sites assume BT.709 for untagged video at 720p and above. The result is a visible shift (reds towards orange, greens and skin tones off) between the preview and the uploaded video. Every H.264 export from all three products is affected. The alpha path (`-pix_fmt bgra` / `argb` into ProRes or Animation) is also untagged.

Direction: convert with the 709 matrix (`scale=out_color_matrix=bt709` or equivalent) and write `-colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv`; add a colour check to `Tests/VideoProbe.h` so it cannot regress. The Mac ffmpeg build already includes the `scale` filter.

### B2. The preview clock is a float of milliseconds since boot. Medium, read.
`Source/LyricPreview.cpp:108-109`: `float t = (float)(nowMs * 0.001)` where `nowMs` is `getMillisecondCounterHiRes()` (time awake since boot).

A float holds 24 bits. After about 3 days awake the smallest step is 31 ms; after 6 days, 62 ms; after 12 days, 125 ms. Everything animated from this time (static, noise, grain, shake) then moves in visible steps. The timed lyric path uses timeline time instead, so this shows in Audio Playground (which never has a timed cue) and in LVM whenever no timed cue is active. Macs are routinely awake for weeks.

A second consequence: for untimed content the preview runs on wall-clock time and the export on timeline time, so the preview of time-seeded texture is not the frame that will be exported.

### B3. The reactive levels depend on sample rate and block size. Medium, read (smoothing part known).
`Source/AudioAnalyzer.cpp`.
- Known: `smooth()` runs once per block with per-sample coefficients, so there is almost no smoothing (`HANDOFF.md` records this and that looks are tuned to it).
- Not recorded: `getAverageLevel` (lines 163-178) starts the bass band at bin 0 at every rate (20 Hz x 1024 / rate rounds down to 0), so DC offset reads as bass. The bands average unnormalised magnitudes over a bin count that changes with sample rate, so the same song gives different levels at 44.1, 48 and 96 kHz.
- Effect: in the apps the preview analyses at the device's rate and the export at the song's own rate (`AppEngine::startExport`), so a look can react differently in the export than it did in the preview. In a DAW the same happens when the bounce rate differs from the session rate.
- Only the left channel is analysed (line 60): a source panned right reads as silence.
- `prepare()` resets the meters but not the FFT buffer or smoothed levels, so an export's first frames carry whatever the preview last played.

### B4. An export can end early and report success. Medium, read.
`Source/VideoExporter.cpp:226-235`, `VideoExporter.h:186` (`endOfBounceTimeoutMs = 1500`).

If the host sends no audio block for 1.5 seconds during a bounce (a stalled disk, a heavy plug-in elsewhere in the chain, a host that pauses between passes), the exporter treats the bounce as over, finalises, and shows "Video export complete". Blocks that arrive afterwards are dropped. The video is silently shorter than the song. The app's own export is not affected (it calls `finishInput()`).

### B5. Levels and automation are sampled once per audio block. Low to medium, read.
`Source/VideoExporter.cpp:406-416`: every frame produced from a chunk uses that chunk's bass/mid/treble and look. Hosts that bounce in large blocks (4096 samples and up) give several frames the same values at 60 fps, so reactive motion and automated controls move in steps that the preview did not show.

### B6. State is read and written off the message thread without a common lock. Medium, to verify per host.
`Source/PluginProcessor.cpp:535-639`, `Source/LyricManager.cpp:217`.

`getStateInformation` calls `applyPendingContentEdit()`, which replaces `lyricManager.state`, rebuilds the event list and republishes the bank; `setStateInformation` does the same and more. Both take `contentLock`, but the message-thread code that edits the same objects (`LyricManager::syncToState`, the editor's reads of `getEvents()`) does not. VST3 hosts call these on the UI thread; some AU hosts and some hosts' autosave do not. A save that lands during a lyric edit can then race.

### B7. Cut-outs still tracking at export render empty, silently. Medium, read.
`TimingLab/Source/TimingRender.cpp:428-437`. The export waits up to 6000 x 20 ms (two minutes) per frame for a matte, shows nothing about why it has stopped, and when the wait runs out draws the frame with no subject at all. The finished video has missing subjects and the export reports success.

### B8. Imported video loses its alpha. High, read.
`TimingLab/Source/VideoDecoderMac.mm`, `copyPixels`: "Video is opaque: make sure every alpha byte says so" sets every alpha byte to 255. ProRes 4444 with alpha is exactly what LVM and AP export for overlays (several AP factory looks are "made for laying over footage"), and Timing Lab is the suite's video app, yet it cannot composite them. The Windows decoder was not checked for the same.

### B9. HDR and wide-gamut footage is not converted. Medium, to verify.
`VideoDecoderMac.mm` asks for `32BGRA` with no colour properties. Recent iPhones record HLG / Dolby Vision by default; such clips are likely to come out flat or blown out, and combined with B1 the export is then untagged BT.601. Test with one iPhone HDR clip.

### B10. The opaque output is truncated, not rounded, and never dithered. Low, read.
`Source/LookRenderer.cpp:1516-1518` uses `(uint8_t)(value * 255.0f)`; the transparent path (`keyed`, line 1386) and Timing Lab's `projectPass` use `roundToInt`. Opaque LVM frames are half a level darker than the same colour through the other paths, and smooth ramps (vignette, glow, bloom on dark backgrounds) band after H.264. A small ordered or blue-noise dither before quantising is the usual cure.

### B11. `updateTiming` writes durations it has not checked. Low, read.
`Source/LyricManager.cpp:47-50`: the previous event's duration is set to `startTime - previous.startTime` even when the previous event is untimed (start -1) or later than the new time, giving a nonsense or negative duration until the next reload clamps it.

### B12. LVM's CRT channel transition wraps and over-paints with transparency. Low, read.
`Source/Transitions.cpp:100-125`: jittered rows wrap round to the other side of the frame, and static is painted solid over transparent areas. Timing Lab's copy fixes both (`TimingLab/Source/Transitions.cpp:106-124`); LVM's does not. See D1.

### B13. Content history never shrinks. Low, read.
`Source/PluginProcessor.h:153`, `.cpp:113-128, 557-580`. Each undoable content edit adds a revision that is saved in the DAW session for good (up to 1,000,000). Saving searches the pool linearly for every revision. Once the limit is reached edits silently stop being undoable. A cap on kept revisions (say the last few hundred) would bound session size.

### B14. A failed first run of ffmpeg is remembered until the host restarts. Low, read.
`Source/VideoExporter.cpp:492-514`: the encoder list is asked for once and cached in a static. If that one run fails (Gatekeeper's first-launch check, antivirus holding the file), every export fails with "could not be run" until the process restarts.

### B15. Mono-in, stereo-out leaves the right channel silent. Low, to verify.
The processor does not override `isBusesLayoutSupported`, so any layout is accepted. With one input and two outputs, `processBlock` clears output channel 1 and passes the left through: the track goes left-only. Either restrict layouts to matching in/out or copy.

---

## 2. Security and untrusted input

`HANDOFF.md` ("Input that is not trusted") already covers NaN values, bank and look size limits, legal file names and atomic project saves, and that work holds up. What remains:

### S1. XML with a DTD is parsed as it comes. Medium, to verify.
Projects, looks, banks and DAW state go through `juce::XmlDocument`. JUCE's parser expands entities declared in a document's own DTD, recursively, and when parsing from a `File` it will read an external entity from disk next to that file. A crafted project or look could therefore expand to gigabytes on open, or pull a neighbouring file's text into the parsed tree. Neither gives code execution; the first is a hang or out-of-memory on opening a file from someone else. No project file is size-limited before parsing (`Source/AppProject.cpp:13`, and Timing Lab's loader), and `PresetManager::loadPresets` (`Source/PresetManager.cpp:32-38`) parses every `.xml` in the presets folder with no limit, unlike `importLookFiles`.

Direction: read the file into memory with a size cap, refuse any document containing `<!DOCTYPE`, then parse the string. Confirm the entity behaviour with a ten-line test first.

### S2. A project can name any path, including a network share. Medium on Windows, known.
`custom_font_path`, `lut_path`, the session's song, and Timing Lab's media paths are opened on load. On Windows a `\\server\share\...` path makes the PC contact that server with the user's credentials. `HANDOFF.md` records this as accepted. It also means a font file from an arbitrary location is handed to the system font parser on open. A "Collect project" feature (F-R3 below) with relative paths, plus asking before opening a network path the user did not choose, would close it.

### S3. Two ffmpeg runs still inherit the host's handles on Windows. Low, known.
The `-encoders` query and the audio mux use `juce::ChildProcess`; only the long-running encoder uses `EncoderProcess`.

### S4. Timing Lab has no project fuzz. Low.
LVM and AP have `ProjectFuzz` and `RenderFuzz`. Timing Lab's loader (`TimingProject::fromXml`) clamps values but places no limit on layer, clip, keyframe or stroke counts, and nothing fuzzes it. Its project format is the more complex of the two.

### S5. The masking model and runtime are loaded from beside the app without an integrity check. Low.
`TimingLab/Source/SubjectModel.cpp:149-160`. The build verifies ONNX Runtime's hash, and the paths are absolute (no search-path hijack). Once the app is signed and notarised this is fine; unsigned, anything that can write to the app folder can replace them. Tied to signing (H9).

---

## 3. Efficiency

### E1. Timing Lab restarts the decoder when the decode size changes. High, read.
`TimingRender.cpp:392-395` sets the reader's maximum size from the clip's shown scale every frame; `VideoReader::readFrame` (`VideoReader.cpp:139`) restarts on any size change, and a restart builds a new `AVAssetReader` and seeks. A keyframed or beat-pulsed scale changes the size on most frames whenever the source is larger than it is shown, which is the normal case in a reduced-quality preview. Stepping backwards also restarts on every step, and there is no cache of decoded frames. Direction: quantise the decode size to a few steps with hysteresis, and keep a small ring of recent frames per reader.

### E2. Cut-out mattes are expensive and single-threaded. High, read.
`TimingRender.cpp:59-83, 205-337`. Per cut-out, per frame: a full-frame float cover, a guided filter that allocates ten more full-area vectors and six double-precision integral images, and up to eight box-blur passes, none of it on the row pool and none of it from `LayerMemory`. At 4K each integral image is about 66 MB. This is exactly the allocation pattern `LayerMemory` was written to avoid.

### E3. Each lyric chunk is a full look render with the text cache off. Medium, read.
`TimingRender.cpp:500` passes `useTextCache = false`, and `LyricRenderContext::atTime` is rebuilt every frame. Every text layer is then composited through its own full-frame image.

### E4. A text-cache hit still copies the layers. Medium, read.
`Source/LookRenderer.cpp:280-286`: `textRgb = cache.lyric` copies three float channels the size of the frame (25 MB at 1080p, 100 MB at 4K) on every frame of an export. Sharing the cached layer by const pointer removes it. The cache also holds one entry, so a transition (two looks per frame) misses twice every frame.

### E5. Two extra full-frame copies per exported frame. Medium, read.
`FrameRenderer::render` draws the finished image into a `Graphics`; `renderFrameToBuffer` (`VideoExporter.cpp:979-1005`) then copies it row by row into the pipe buffer, and for alpha unpremultiplies each pixel on one thread. Returning the image and writing its rows straight to the pipe removes both.

### E6. Up to 1.5 GB of layer memory is kept per process. Medium, read.
`RenderKit.h:89`. Blocks are reused only at exactly the same size and are released only when an export ends (`VideoExporter.cpp:201`). In a DAW that is previewing and never exporting, every window resize or preview-quality change leaves blocks of the old sizes behind, shared by all instances, until the 1.5 GB limit evicts them. Release on editor close, or age blocks out.

### E7. The preview renders on four normal-priority threads while the DAW plays. Medium, read.
`Source/LyricPreview.cpp:111`, and the row pool's workers run at default priority. A heavy look can take CPU from the host's audio threads. During a DAW bounce the preview also animates and competes with the export for the same pool. Lower the workers' priority (utility QoS on the Mac), and pause the animated preview while an export is rendering.

### E8. The blur rebuilds its tap table every call. Medium, read.
`RenderKit.h:682-714`: `xTaps` is width x taps x 16 bytes from the ordinary heap, per blur, per frame (several megabytes at 4K with overscan), and the vertical pass allocates a vector per row. The taps are the same for every interior pixel.

### E9. The audio thread shares a spin lock with the render thread. Medium, read.
`Source/AudioVisual.cpp:80, 139`. `AudioVisualFeed::process` (audio thread) and `snapshot()` (render thread, copying the scope and column rings inside the lock) take the same `SpinLock`. If the render thread is descheduled while holding it, the audio thread spins. A lock-free ring, or a try-lock on the audio side that skips the block, avoids it.

### E10. Timing Lab rebuilds the whole project snapshot on every edit. Medium, read.
`TimingProject::getSnapshot` (`TimingProject.cpp:1377`) rebuilds every layer, clip, keyframe track and stroke whenever the edit version changes, which is every mouse move of a slider drag.

### E11. Per-pixel `pow` in the tone grade. Low to medium, read.
`LookRenderer.cpp:1299`, `TimingRender.cpp:867`: three `std::pow` per pixel when any tone control is on. A 1D table per frame does the same.

### E12. Slow per-pixel paths in LVM's opaque transitions. Low, read.
`Source/Transitions.cpp` (`crtChannel`, opaque branch): two unpremultiplies and two `juce::Colour` float interpolations per pixel.

### E13. Caches grow without limit. Medium, read.
Timing Lab's masking mattes (`SubjectTracker.cpp:2527-2550`), extracted and time-stretched clip audio, and compiled Core ML models are written to the user's cache folders and never pruned; the in-memory `spans` map is never evicted either. There is no "clear cache" or size display. See also H7.

### E14. Work on the message thread. Low, read.
A LUT of up to 256 MB is loaded and split into lines on the message thread (about 1 GB transient; `ColourLut.h:90`); the Windows M4A decode blocks it under a wait cursor (`AppEngine.cpp:71-73`); Timing Lab opens and probe-decodes every imported video on it (`TimingEditor.cpp:1388`).

### E15. Smaller items. Low.
Every export probes the encoder at full size first (a second ffmpeg start and a blank frame). `LyricManager::syncToState` rebuilds and compares the whole tree per edit. `getActiveLyricIndex` is a linear scan per call.

---

## 4. Half-implemented or poorly implemented

### H1. Windows. High, known.
`COMMERCIAL_CLEARANCE.md:30`: "Windows has not been built or run." That covers the Media Foundation song decoder (`SongDecoder.cpp`), Timing Lab's video decoder (`VideoDecoderWindows.cpp`, 417 lines), the Win32 half of `EncoderProcess`, the `h264_mf` path, the GPU encoder probe, both NSIS installers, and audio extraction. In addition, Timing Lab's masking on Windows runs ONNX on the CPU only (the Mac uses Core ML; there is no DirectML provider), so tracking will be far slower there. This is the largest single risk to selling the products.

### H2. Export settings are not saved. Medium, read.
Only `export_fps` is stored with the project (`ExportPanel.cpp:957-963`). Resolution, custom size, bitrate, format, destination, hardware toggle and CPU share reset each session. There are no export presets.

### H3. No autosave, no crash recovery, no backups. High, read.
Nothing in either source tree autosaves. The apps render long jobs and run a tracker and a model; a crash loses everything since the last manual save. Saving is atomic, but no earlier version is kept.

### H4. The export formats are thin for a paid video tool. Medium.
H.264 only for opaque video; ProRes 4444 (Mac) or QuickTime Animation (Windows, very large files) for alpha. No HEVC, no ProRes 422 master, no WebM/VP9 alpha, no image sequence, no GIF/WebP, no single-frame export. Audio is always 192 kbps AAC, through a 16-bit intermediate WAV. No `+faststart` for web upload. No in/out range. No queue. No free-space check before a render that can need hundreds of gigabytes (4K Animation). FFmpeg's own `prores_ks` encoder is LGPL and would give Windows ProRes 4444.

### H5. The DAW export depends on the host reporting an offline bounce. Medium, known.
"Known Issues" #1 in `HANDOFF.md`. There is no fallback (for example, recording a real-time pass) for a host that does not set the flag. Combined with B4 this is the part of the DAW workflow most likely to produce support requests.

### H6. The app's transport is minimal. Medium, read.
One tempo, fixed 4/4, no tempo map (`AppEngine.cpp:217-224`). LVM and AP have no tempo detection and no beat offset; Timing Lab has both (D5).

### H7. Timing Lab's media handling. Medium, read.
MOV, MP4 and M4V only on the Mac; no still images, GIFs or image sequences as clips (so no logos or artwork); no alpha (B8); no proxies. Mattes live only in a per-user cache keyed by hash, so a project moved to another machine re-tracks everything.

### H8. MIDI input is declared and never used. Low, read.
`NEEDS_MIDI_INPUT TRUE` in all three targets; `processBlock` ignores the buffer. Either use it (notes that advance cues or fire drops would be a real feature) or stop asking hosts for it.

### H9. Shipping gaps. Medium.
Signing and notarisation are documented but depend on certificates (`SIGNING.md`); the EULA and third-party notices are drafts; there is no update notice; tests are off by default and there is no CI, so nothing runs them automatically on either system.

### H10. Preset and bank files are written non-atomically. Low, read.
`PresetManager::savePreset` writes straight to the file; `LookLibrary::exportBank` deletes the destination before writing (`LookLibrary.cpp:124`). Look files carry no format version. Loading the library can rename and delete user files as a side effect (`PresetManager.cpp:62-71`).

### H11. Mux progress and cancel. Low, known.
While the audio is attached the progress bar does not move and cancel waits for ffmpeg.

### H12. Text shaping coverage is unknown. To verify.
No bidirectional, fallback-font or emoji handling was found in `LyricText` or `FontLibrary`. Check Arabic, Hebrew, CJK and emoji lyrics with the bundled fonts; missing glyphs in a lyric video are a refund.

### H13. Timing Lab is a plug-in target in name only. Low (maintenance).
It is built with `juce_add_plugin` as a Standalone, with LVM's class names (`LyricVSTAudioProcessor`) and plug-in settings it does not need, and its export still pumps audio blocks through `processBlock` to pace video frames. It works, but it makes the code harder to read and couples frame production to audio block size.

---

## 5. Where the apps have diverged

### D0. The root cause: two copies of the engine. High (maintenance).
`TimingLab/Source` began as a copy of `Source`. Today 57 files are byte-identical and 30 differ. A fix reaches the other app only when copied by hand. The differences in the engine files are small and already gated by context flags (`sceneApart`, `wordsTransform`, the event `id`, `inputGain`), so they could live in one copy without changing LVM's output.

Recommendation: one shared library (the render kit, look renderer, lyric text, letter effects, visualizers, analyser, encoder process, exporter core, fonts, colour picker, look and feel, song decoder and transport) that all three products link, with each product keeping only its own editor, project model and renderer front end.

| File | Lines differing | What Timing Lab changed |
|---|---|---|
| `LookRenderer.cpp` | 28 | Scene & frame skipped when `sceneApart`; words drawn through `wordsTransform` |
| `Transitions.cpp` | 10 | CRT channel: no wrap past the edge, static only where there is picture |
| `LyricManager.*` | 8 | Events carry an `id` |
| `CreativeEffects.h`, `LookControls.h` | 8 | Input gain control |
| `LyricRenderContext.h` | 11 | `sceneApart`, `wordsTransform` |
| `LyricLineEditor.cpp` | 9 | Typing carries on in the same box after the rows are rebuilt |
| `MonitorVolume.h`, `ExportPanel.cpp` | few | Sliders ignore the scroll wheel |
| `VideoExporter.*` | 159 | Renders a timeline snapshot instead of a look |
| `ExportPanel.*`, `DesignPanel.*`, `LyricLookAndFeel.h` | 50-90 each | Match clips, keyframe diamonds, page filter, transport icons |
| `AppEngine.*`, `AppProject.*`, `AppUndo.h`, `PluginProcessor.*`, `StandaloneApp.cpp` | large | A different app underneath |

### What should become universal

| # | Feature | LVM / AP | Timing Lab | Recommendation |
|---|---|---|---|---|
| D1 | Transitions | Blend, Weighted swipe, CRT channel, Tape tear, between adjacent snapshots, fixed easing (`Transitions.cpp`) | Dissolve, CRT channel, Tape tear, Watercolor, plus 14 subject entrances, placed on the timeline with a length (`TimingTransitions.cpp`) | One transition library. LVM lacks Watercolor although it owns the Watercolor stage; TL lacks swipe. The CRT alpha fixes exist only in TL (B12). |
| D2 | Undo | Content revisions through host parameters, plus `AppUndo` replaying parameter changes | `juce::UndoManager` on the project tree | Keep the host mechanism for the plug-in, but in the apps use one undo model. |
| D3 | Project files | XML wrapping base64 plug-in state; only the song is re-found | A readable project tree; missing media searched beside the project two folders deep; opens `.lyricvideo` | Same relinking and "missing file" handling for songs, fonts, LUTs and media in all three. LVM and AP cannot open a Timing Lab project's lyrics. |
| D4 | Change over time | Snapshots and the Blend lane | Keyframes on every slider | Offer keyframes in LVM and AP's app mode (in a DAW, host automation already does it). |
| D5 | Tempo | Detected in LVM's app (typed in AP); LVM's plug-in follows the DAW's project tempo; beat grid and Cmd-U quantise in LVM | Detected, with a beat offset, snap magnet and quantise | Done: `Core/TempoDetection`, `Core/TempoFinder.h` and `Core/BeatGrid.h` are shared. LVM has no snap magnet yet. |
| D6 | Preview | `LyricPreview`: adaptive frame rate, wall-clock time (B2) | `TimingPreview`: zoom and pan, timeline time, audio response while stopped or scrubbing | One preview component. LVM's levels freeze when stopped; TL analyses the timeline's sound at the playhead (`visualFrameAt`). |
| D7 | Export frame rate | Default 30, stored as an APVTS state property | Default "Match clips", stored in project settings | One place for all export settings (and see H2). |
| D8 | Small UI behaviours | Sliders take the scroll wheel; typing focus is lost when the script rows rebuild; no frame-step or rewind buttons | All three fixed or added | Copy across. The typing fix is a bug fix LVM does not have. |
| D9 | Looks library | `LookLibrary.cpp`, Macros page | `LooksLibrary.cpp`, no Macros, Input gain | One library; decide whether Input gain belongs in LVM (it would help quiet or loud masters). |
| D10 | Grade and scene maths | `LookRenderer::finish` | Its own copy of `finish` plus a third copy in `projectPass` | One function. Today the copies differ in rounding (B10) and in which luma weights the tint uses. |
| D11 | Timeline | `TimelineComponent` | `LayerTimeline`: zoom, rectangle select, clipboard, ripple delete | Shared lane and ruler code where the models allow. |
| D12 | Placing words | None | Position tab and on-preview transform tool | Offer Position for LVM's lyric. |
| D13 | Onboarding | Newcomer tour, quick start, demo | None | Timing Lab is the most complex app and has no first-run help. |
| D14 | Exporter | `VideoExporter.cpp` | A second copy | Split into a shared encoder/mux core and a per-product frame source, so B1, B4, H4 are fixed once. |

---

## 6. Suggestions: transitions

Already on the roadmap in `STYLE_ROADMAP.md` and `RENDER_STYLES.md` (not repeated here): Morph, Ink wash, Paper flip, Assemble, Signal loss, Burn.

First, three structural changes worth more than any single new transition:
- **Direction, easing and length for every transition.** Swipe goes left only, easing is fixed, and in LVM the length is whatever the Blend automation happens to be.
- **Transitions between any two snapshots**, not only neighbours.
- **A user matte.** Any greyscale image or clip drives the reveal. One feature, unlimited looks, and creatives already own libraries of these.

New transitions:

| Transition | What it does | Built from |
|---|---|---|
| **Luma dissolve** | The incoming look arrives in its bright (or dark) areas first | Per-pixel threshold on luminance; the base for the user matte |
| **Whip pan** | A fast directional push with motion-blur streaks, any direction | Swipe plus a 1D blur along the travel |
| **Flash through** | The frame overexposes to the light leak's colour, then resolves into the next look | Existing light leak and exposure |
| **Type window** | The next look shows first through the letters of the incoming line, which then open to fill the frame | The lyric coverage layer as a matte; unique to a lyric tool |
| **Waveform wipe** | The reveal edge is the live waveform or spectrum, so the cut is shaped by the music | `AudioVisualFrame`; unique to this suite |
| **Beat stutter** | Cuts back and forth between the two looks on beat subdivisions, then lands | The beat context |
| **Channel stagger** | Red, green and blue switch at slightly different moments | Three thresholds; cheap, pairs with Prism |
| **Gate slip** | The picture rolls vertically like film losing registration, with a frame line | A film counterpart to CRT channel and Tape tear |
| **Halftone dissolve** | Dots of the next look grow until they merge | Dot screen keyed by progress and luminance |
| **Slit scan** | Columns switch one after another with a time offset, smearing the change | Row/column progress offset |
| **Zoom through** | The outgoing look pushes in and blurs radially; the next arrives from small | Camera zoom and a radial blur |
| **Datamosh** | The outgoing picture is dragged along by the incoming picture's motion before it resolves | Block motion from frame differences; strongest on video in Timing Lab |
| **Brush stroke** | The next look is painted on in broad strokes along a direction | Watercolor's paper fibres and edge behaviour |

---

## 7. Suggestions: subject transitions (Timing Lab)

The existing fourteen are stylised renderings. The gaps are physical arrivals, arrivals that use the tracker's motion, and effects that sit between a subject and its background.

| Entrance | What it does |
|---|---|
| **Pop-up book** | The subject folds up from the ground on a paper hinge, with a fold shadow (Cut-Paper's paper and shadow) |
| **Sticker slap** | Lands as a die-cut sticker with a white border and a small bounce; exits by peeling from a corner |
| **Shatter assemble** | Shards fly in and lock together; in reverse, the subject breaks apart |
| **Dust** | Grains blow in and settle into the subject; exits by blowing away downwind |
| **Liquid fill** | The silhouette fills from the feet like a glass, with a sloshing surface, then becomes the photo |
| **Printer pass** | Built line by line under a moving print head, in a thermal-receipt or dot-matrix style |
| **Light sweep** | A black silhouette first, then a rim light travels across and reveals the detail (title-sequence style) |
| **Stencil spray** | Overspray gathers around the outline, then the picture fills in, with drips |
| **Block build** | Coarse blocks refine through several levels until the picture is exact |
| **Thermal / X-ray** | Arrives in a false-colour or X-ray rendering that cools into the real picture |
| **Shadow first** | The cast shadow arrives on the background before the subject does |
| **Motion arrival** | Slides in along the subject's own tracked direction of travel with speed lines (uses the tracker's motion, which no current entrance does) |

Beyond entrances, a cut-out makes these possible, and they are what people buy rotoscoping tools for:
- **Subject outline, glow and drop shadow** as ordinary Clip Effects.
- **Background-only effects**: blur, desaturate, darken or stylise everything except the subject.
- **Clones and trails**: delayed copies of the subject behind it.
- **Audio-reactive subject**: scale, glow or outline width on a band, separately from the background.
- **Text-behind-subject as a one-click preset**, since it is the headline use of masking.

---

## 8. Suggestions: new animation systems

Already on the roadmap (not repeated): Outline & trace, Particles, Neon tube, VHS & Film, Chrome & Glass, Topographic, Projector room, Spatial verse, Riso print, Condensation, Shadow theatre, Lyric highway. Of those, **VHS & Film** and **Neon** are the two most asked-for looks in this market and would sell the product on their own.

New systems, in the same sense as CRT (a lens) and Watercolor (a medium):

| System | Kind | What it is |
|---|---|---|
| **LED wall / dot matrix** | Lens | The frame shown on an LED panel, flip-dot board or seven-segment display: a pixel grid with bloom, refresh shimmer and dead pixels. Cheap to render, and the natural partner to CRT. |
| **Film stock** | Lens | 16 mm and Super 8: gate weave, dust and scratches, frame lines, and above all **halation** (red-orange glow around highlights). Could be folded into the planned VHS & Film. |
| **Anamorphic** | Lens | Horizontal streak flares on bright letters, oval highlights, edge softness, a 2.39:1 frame. |
| **Chalkboard** | Medium | Chalk with a hand-drawn boil; lines leave as eraser smears, with ghosts of earlier lines left on the board. |
| **Oil paint** | Medium | Thick strokes with a height map lit by a moving light; a complement to Watercolor's thin wash. |
| **Clay and felt** | Medium | Stop-motion plasticine with thumbprint texture, animated on twos. Shares Cut-Paper's stop-motion timing. |
| **Letterpress and foil** | Medium | Letters pressed into paper, or stamped in metallic foil that catches a moving light. |
| **Spray and stencil** | Medium | Paint on a wall: overspray, drips, texture showing through. |
| **Halftone comic** | Medium | Ben-Day dots, ink outlines, speed lines; emphasis words get a burst. |
| **Pixel art** | Lens | Low resolution, a limited palette and ordered dithering, with optional handheld-LCD ghosting. |
| **Depth and parallax** | Layout | Layers at different distances with a moving camera and depth of field. In Timing Lab this turns a cut-out, its background and the text into a 2.5D shot. |
| **Fluid** | Motion | A low-resolution 2D fluid that advects the letters' ink or light, stirred by the audio. Gives smoke, underwater and heat-haze looks from one system. |
| **Rotoscope** | Clip effect (TL) | The existing Rotoscope sketch entrance, held for a whole clip: posterised colour, boiling edge lines. |

Two cross-cutting quality features that every system gains from:
- **Motion blur** (sub-frame accumulation on animated transforms and transitions). It is the clearest difference between "made in a plug-in" and "made in a compositor".
- **Dithered output** (B10), so glows and vignettes survive compression.

---

## 9. Suggestions: features for products sold to creatives

Ordered by how much each protects a sale or prevents a refund.

### Reliability
- **F-R1. Autosave and crash recovery** (H3), with the last few saved versions kept beside the project.
- **F-R2. Correct, tagged colour** (B1), with a test.
- **F-R3. Collect project.** Copy the song, fonts, LUTs and media into a folder beside the project and store relative paths. It makes projects portable, makes collaboration possible, and removes the network-path issue (S2).
- **F-R4. A missing-file dialog for everything**, not only the song: fonts and LUTs currently fall back silently or with one line of text.
- **F-R5. Export preflight**: free disk space, estimated file size and time, a warning when a cut-out has not finished tracking (B7), and a warning for very large alpha exports.
- **F-R6. A real-time fallback for DAW export** (H5), and a visible warning instead of a silent early finish (B4).
- **F-R7. Saved export settings and presets** (H2): YouTube 1080p and 4K, Shorts / Reels / TikTok 9:16, Instagram 4:5, Spotify Canvas (9:16, 3 to 8 second loop).
- **F-R8. Windows parity, signing, notarisation, an update notice** (H1, H9), and a "copy diagnostics" button for support.
- **F-R9. Cache management** in Timing Lab: size shown, a clear button, a limit (E13), and mattes that can travel with a collected project (H7).

### Lyric workflow (LVM)
- **F-L1. Import and export LRC, SRT and VTT.** Import saves the tapping; SRT export gives creators captions for the same upload. Neither exists today.
- **F-L2. Word-level timing and a sung-word highlight** (karaoke). The single most expected feature of a lyric video tool.
- **F-L3. Automatic alignment** of pasted lyrics to the vocal, as a starting point the user then corrects by tapping. A strong differentiator.
- **F-L4. A background image or video layer.** LVM has a backdrop gradient and a transparent mode, but no way to put artwork or footage behind the words without a second app. Most lyric videos are words over album art.
- **F-L5. More than one text track**: backing vocals, translations, a second language.
- **F-L6. Script coverage** (H12): right-to-left, CJK, emoji, with font fallback.
- **F-L7. A tap-latency offset**, and nudging all timings by a few milliseconds.

### Audio
- **F-A1. A sidechain input** in the plug-in, so a look can react to the kick or the vocal stem alone instead of the whole mix.
- **F-A2. MIDI triggers** (H8): notes that advance cues, fire drops or switch snapshots.
- **F-A3. Tempo detection and a beat grid in LVM and AP** (D5).
- **F-A4. Rate-independent analysis** (B3) behind a per-project version switch, so old projects keep their look.
- **F-A5. Seamless loops for Audio Playground**: an export that ends where it began, for canvases and social loops.

### Timing Lab
- **F-T1. Still images, GIFs and alpha video as clips** (B8, H7).
- **F-T2. Proxies and a frame cache** for smooth scrubbing (E1).
- **F-T3. Blend modes per layer, adjustment layers, speed ramps** (keyframed speed), audio fades and ducking.
- **F-T4. Markers and section labels** shared with LVM's sections.
- **F-T5. First-run help** (D13).

### Output
- **F-O1. More formats** (H4): HEVC, ProRes 422, ProRes 4444 on Windows, image sequence, GIF/WebP, single frame (for thumbnails).
- **F-O2. A range export and an export queue.**
- **F-O3. A RAM or disk preview**, so a heavy look can be watched at full quality and speed before committing to a render.

### Reach
- **F-X1. Localisation.** There are no translated strings anywhere in the UI.
- **F-X2. A trial.** The licence system was removed on purpose; a time-limited or watermarked trial is still the normal way plug-ins and creative apps are sold, so the trade-off is worth revisiting.
- **F-X3. Look packs.** The bank format already exists; a documented, versioned pack is a product line.

---

## 10. Suggested order of work

1. B1 (colour), B2 (preview clock), B10 (rounding): small, self-contained, visible.
2. H3 (autosave) and H2 (export settings): the two cheapest protections against lost work.
3. D0: move the shared engine into one library before fixing anything else twice.
4. H1: build and run on Windows.
5. E1, E2, B7, B8: Timing Lab's video path.
6. S1, B4, B6: the hardening items.
7. Then features, starting with F-L1, F-L2, F-L4 and F-R3.

---

## What has been done since (10 November 2026)

Built and tested on the Mac only. The Windows code paths touched (the shared sources, `VideoDecoder.h`) have not been compiled on Windows since.

**Done**

| Finding | What changed |
|---|---|
| D0 | `Core/` holds every file the three products share (70 files, including `LookRenderer`, `Transitions`, `LyricManager`, `LookControls`, `DesignPanel`, `ExportPanel`, `VideoExporter`). `Source/` and `TimingLab/Source/` keep only what is each product's own. |
| D (export) | One `VideoExporter` and one `ExportPanel`. A product gives the exporter a `VideoExporter::FrameSource` (`LyricFrameSource`, `TimelineFrameSource`). |
| D (grade) | One colour grade (`Core/ColourGrade.h`) for lyric looks and Timing Lab's Project Design. |
| D (design panel) | One `DesignPanel`; the Macros page (Input gain, Energy, Grit, Chaos) is on the look stack in Lyric Video Maker and Timing Lab. Input gain is applied by the renderer itself. |
| D1 (part), B12 | One `Transitions.cpp` (Timing Lab's corrected CRT channel). |
| B1 | Exports are Rec. 709 and tagged. Colour space is an export setting: Rec. 709, Rec. 709 full range, sRGB, Rec. 601. |
| B2 | The preview clock counts from when the preview was made. |
| B3 (part) | The analyser sums both channels, leaves out DC, and resets on `prepare`. Levels still depend on sample rate (changing that would change how every look reacts). |
| B4 | The end-of-bounce wait is 4 s, and a bounce that carries on afterwards is reported ("ends early"). |
| B6 | State given off the message thread is kept and restored on the message thread; an undo still pending is applied on the message thread only. |
| B7 | An export that drew cut-out frames without their subject says how many. |
| B8 | Imported video keeps its alpha on the Mac (ProRes 4444). |
| B9 | HDR and wide-gamut clips are converted to Rec. 709 while decoding on the Mac. Not tested with a real HDR clip. |
| B10 | Opaque output is rounded and dithered. |
| B11, B13, B14, B15 | Durations checked; history capped at 400 revisions; ffmpeg's encoder list is asked for again after a failure; in and out layouts must match. |
| S1 | Projects, looks, banks and plug-in state with a DTD are refused, and files are size-limited before parsing (`Core/SafeFiles.h`). |
| H2 | Every export setting is saved with the project. |
| H4 (part) | `+faststart` on the muxed file. |
| H10 | Looks and banks are written atomically. |
| E5 | The exporter takes the renderer's image directly; alpha is unpremultiplied on the row pool. |
| E11 (part) | The tone grade skips its `pow` when Midtones is at rest. |
| E1 (part) | The render decodes video at a few size steps (with hysteresis), so a keyframed or pulsed scale no longer restarts the decoder every frame. Masking still reads at exact sizes (its caches depend on them). No frame cache yet. |
| E8 | The blur keeps its horizontal tap table per thread between calls and allocates nothing per row. |
| E2 | Cut-out mattes (cover, guided filter, blurs) run on the row pool with reused memory, bit for bit as before: about 6 ms a frame at 1080p (31 before), 25 ms at 4K (190). |
| H3 (part) | The apps write a copy of a project with unsaved changes every minute (`Core/Autosave.h`) and offer it at the next launch after a crash. No backups of earlier saved versions. |

**New features**

- **Colour curves** on the Colour grade page of all three: a master curve (five points) and red, green and blue curves (three points each), as a graph to drag and as sliders (automatable, keyframable in Timing Lab).
- **Font spam's list of fonts** is on the Font spam page ("Fonts in the cycle"); the Typeface's font browser no longer has the checkboxes.
- **Automatic subtitles in Timing Lab** (Edit > Generate Subtitles, and the song's menu): listens to the selected clip's sound or the song and adds timed lyric chunks on a new lyric track. whisper.cpp 1.9.5 with Whisper's base model, built in, on the Mac and Windows (Windows not built since). Tested end to end on the Mac with a spoken sentence.
- **Transition settings in Timing Lab:** every transition has a Timing setting (as designed, slow start, slow end, both, fast start); the subject entrances have their colours (Silkscreen pull's three inks and paper, the chalk, the pencil and paper, the smoke, Neon's tube, the lead, the sepia tone, the beam, the ink, the phosphor, the burning edge, the card, the cloth).
- **Masking:** a painted frame's cut is kept with its strokes as it was shown while painting, and tracking uses it as it is, so stepping away and back shows the same mask.
- **Solo** is no longer an undo step in Timing Lab.
- The eight transitions added on 10 November were removed at the owner's request; no new transitions are planned.

**Not done**

- B5 (levels once per block), the rest of B3.
- S2 (network paths), S3, S4 (Timing Lab project fuzz), S5.
- E1, E3, E4, E6, E7, E9, E10, E12, E13, E14, E15.
- H3 (backups), H4 (formats), H5, H6, H7, H8, H9, H11, H12, H13.
- D2 to D14 beyond what is listed above: undo, project files and relinking, keyframes, tempo detection and the preview are still each product's own (`PluginProcessor`, `AppEngine`, `AppProject`, `LookLibrary`, `StandaloneApp`).
- Suggestions: new transitions and subject entrances are declined (section 6, section 7's entrances); direction and length per transition in Lyric Video Maker; the user matte; the subject effects in section 7; every animation system in section 8; every product feature in section 9.
- E9 (the audio thread's spin lock): skipping a block when the renderer holds the lock would change exports, which feed audio the same way; left as it is.
