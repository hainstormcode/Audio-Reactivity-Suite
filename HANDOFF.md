# Lyric Video Maker — Full Handoff Document

## Project Overview
A JUCE-based VST3/AU plugin that displays lyric text on a CRT-styled preview with audio-reactive visuals, allows recording timing via down arrow during playback, and renders a matching video during the DAW's own offline audio bounce. Built with C++20 and JUCE 8.0.15; the video is encoded by a bundled `ffmpeg` program (a separate LGPL program, never linked in).

### Two products: Lyric Video Maker and Audio Playground
**Names.** The products are **Lyric Video Maker** and **Audio Playground** (`Edition::productName`: plug-in and bundle names, menus, About, installers, library folders). Inside the app the wordmark, the app window's title and export file names use the short titles **LVM** and **AP** (`Edition::title`). They were called lyricVST and audioLAB until October 2026 ("VST" is Steinberg's trademark and may not be part of a product name; audioLAB is someone else's trademark). The code keeps those first names for its targets, classes, CMake options and file formats (`LyricVST`, `AudioLab`, `LYRICVST_*`, `LyricVSTTemplate`...), and the plug-in codes (`LYV2`, `AUDL`) are unchanged so saved DAW projects still load. Projects (`.lyricvst` / `.audiolab`), preset banks and libraries (`~/Library/Hainstorm/LyricVST`, `.../audioLAB`) saved under the former names still open: `Edition::former*`, and `PresetManager::getLibraryDirectory` copies a former library to the new folder once. Icons: Audio Playground has its own artwork (`audioPLAYicon.png`); Lyric Video Maker keeps its first icon (`lyricVSTicon.png`, the file's name only).

**Audio Playground** is the cheaper audio visualizer edition, built from this same code by a second plugin target (`AudioLab`, CMake option `LYRICVST_BUILD_AUDIOLAB`, default ON) with `LYRICVST_AUDIOLAB=1`. It has its own identity (`com.hainstorm.AudioPlayground`, plugin code `AUDL`, name `Audio Playground`), its own library folder (`~/Library/Hainstorm/Audio Playground`: looks) and its own factory looks (`audioLabBuiltInPresets` in PresetManager.cpp) and startup look (`audioLabStartupDefaults`: clean and bright, no visualizer shown; the spectrum gets a glowing colour when turned up).
- **The switch:** `Source/Edition.h` (`Edition::audioLab`, `Edition::lyrics`, `productName`, `libraryFolder`). `LookControls.h` keeps every control in `allLookControls`/`allLookPages`/`allLookStages`; `lookControls`, `lookPages` and `lookStages` are compile-time filtered copies for the edition (identical for Lyric Video Maker), so parameters, Design, presets, snapshots, search, randomise and beat targets follow. Audio Playground drops the Quick macros, Type, Melisma, Decode, Ransom, Living Letters, Watercolor, Cut-Paper and Repetition pages plus Keep readable, text shadow, Echo and Drop hits, and rewords controls that mention the lyric (`EditionDetail::audioLabWording`, page and stage wording). A dropped control's section heading passes to the next kept one.
- **Editor:** no script rail, timeline, timing buttons, status line, quick macros, quick start, tour or Newcomer Demo; `makeEditorRegions` gives the preview and Design side by side. The preview and the exporter never draw text in Audio Playground. The export checklist checks that a visualizer is on instead of the lyric checks. There is no typeface parameter (readers of `font_choice` must allow for its absence).
- **Tests:** `AudioLabChecks` (ctest; no lyric parameters, pages or wording, own library and looks, editor without lyric UI, rendering; `AUDIOLAB_DUMP=<dir>` writes each factory look's still (640x360, or `AUDIOLAB_DUMP_SIZE=<w>x<h>`)) and `AudioLabEditorSnapshot` (EditorSnapshot built against Audio Playground).
- The Looks library's stills render with `AudioVisual::demoFrame()` (a fixed moment of music), so visualizers show there in both products.

### The apps (Standalone): Lyric Video Maker and Audio Playground without a DAW
Both products also build as applications (JUCE's `Standalone` format, `LyricVST_Standalone` / `AudioLab_Standalone`, with `JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1`, so the window, menus and transport are ours, not JUCE's default holder). The app stands in for a DAW: it plays the project's song through the plug-in, keeps undo, saves projects and renders exports itself. They are products, built to be installed on other machines (see "Before the apps ship" below).
- **`AppMode.h`**: `AppMode::isStandalone()`, set once at startup; `AppMode::pick(plugin, app)` gives DAW-free wording (timing hints, the export page, tooltips, the tour, the checklist). In the app, `LyricManager::isFollowingBlendLane()` is always true (no automation, so Blend follows the lane).
- **`AppHost.h`**: what the editor asks of the app (the song, the transport, the tempo, `startExport`). The processor holds it (`setAppHost`, nullptr in a DAW); the editor's app features appear only when it is set.
- **`AppEngine`** (implements AppHost): the song is an `AudioTransportSource` over the file (resampled to the device), played by the device callback through `processBlock`; its position is the plug-in's play head (time, playing, and bpm/ppq/4-4 when a tempo is set), so preview, timeline, timing taps and beat effects follow it as they follow a DAW. Seeking works without a device. **Export** (`startExport`): the device leaves the plug-in alone (`exporting`), the plug-in is put non-realtime at the file's own sample rate, `armDawExport` gets `fromApp` + `expectedSeconds`, and a worker reads the whole file in 1024-sample blocks through `processBlock`, exactly like a DAW's offline bounce (the exporter's bounded queue paces it), then `VideoExporter::finishInput()` ends it at once (a DAW bounce ends on a timeout). Afterwards the plug-in is re-prepared at the device's rate. The session state (song path, absolute and relative to the project; tempo; position) is saved with the project.
- **`AppUndo.h`**: the app's undo host. It listens to the processor like a DAW (parameter changes and gestures; the content revision parameters bring script and snapshot edits back through `applyPendingContentEdit`): changes inside one gesture, or together in one message-loop pass, are one step. `render_scale` (preview quality) is not recorded. Undo while a text field has focus undoes the text instead. `onChange` marks the project edited (playing never does).
- **`AppProject`**: `.lyricvideo` / `.audioplayground` files, XML `<HainstormProject product version savedBy>` with `<Session>` (song, tempo) and `<PluginState>` (base64 `getStateInformation`: exactly what a DAW saves). Saving writes a sibling `.saving` file and moves it over (no half-written projects). Loading refuses other products, newer format versions and damaged files, and reports a missing song so the app asks where it went (relative path first, so a moved folder keeps its song).
- **`StandaloneApp.cpp`**: `StandaloneApp` (JUCEApplication, `START_JUCE_APPLICATION` under `JucePlugin_Build_Standalone`), one `AppSession` (processor + engine + undo) per project; New/Open build a fresh session and swap it in (the editor is deleted before its processor). `FileBasedDocument` handles save / save as / "save changes?" on New, Open and Quit; a new project's first save goes to `<Desktop>/Lyric Video Maker Saves` (`Audio Playground Saves`), created then (`ProjectDocument::getSuggestedSaveAsFile`); Open starts in the folder of the last project opened or saved (the Saves folder until then); recent projects, window position and the audio device live in `~/Library/Application Support/Hainstorm/<product>/<product>.settings` (Windows: `%APPDATA%\Hainstorm\...`). Menus: File (New, Open, Open Recent, Save, Save As, Add/Replace Song, Remove Song, Export Video), Edit (Undo, Redo), Transport (Play/Pause, Go to Start), Help (About); Audio Settings (output device, output only: no microphone permission) is in the app menu on the Mac and the File menu on Windows. Space plays and pauses, Home returns to the start, and Left / Right step the playhead one video frame (Shift: ten) at the export page's frame rate, pausing first (`LyricVSTAudioProcessorEditor::stepFrames`, from the frame the playhead is on, a position within a hundredth of a frame before a frame's start counting as that frame). Stopped, `AppEngine` keeps the play head exactly where it was put (`transportMoving`: it follows the transport only while the song plays, and once more when it stops or ends): `AudioTransportSource` keeps positions in whole samples converted between the song's and the device's rates, and a frame's start read back from it could fall a fraction of a sample into the frame before, so stepping stuck at such frames (2.3 s at 30 fps; at 24 fps, a 44.1 kHz song on a 48 kHz output, every other frame). AppChecks steps through a whole song both ways at 30 and 24 fps, unless a text field, menu or slider takes the key. One instance: a double-clicked project opens in the running app (`anotherInstanceStarted`); `DOCUMENT_EXTENSIONS` registers the file types. Dropping a project on the window opens it; dropping a song uses it. Quitting during an export asks first and stops it.
- **Blend in the apps:** Blend follows the timeline's Blend lane once it has points. `PresetBlendBar::updateCommanded` then greys out the Blend slider (it shows where the lane puts Blend at the playhead), hides the snapshot circles, and shows the note "Blend Automation Active" under it, until the lane is cleared (right-click the lane > Clear the lane). With no lane points the slider moves Blend by hand.
- **Editor in the app:** the timeline card holds the transport (Play/Pause, time / length, BPM, monitor volume) after its title; in a narrow window it tightens up (shorter gaps, a narrower volume slider and time), then the zoom buttons go (the mouse wheel still zooms), so nothing overlaps (before, at the narrowest window the BPM box covered the zoom buttons), and the "x / y TIMED" count shows only where it clears the transport. **Monitor volume** (`MonitorVolume.h`: a speaker that mutes and unmutes, and a slider; double-click for 100%): `AppHost::setMonitorVolume`, applied by `AppEngine::renderBlock` to the speakers' copy only, after `processBlock`, so the plug-in's analysis (the lyrics' audio response, the visualizers, the meters) and exports take the song as it is; gain = position squared, gliding over one block on a change. The app remembers it for the user (`monitorVolume` in the app's settings), not per project; the timeline gets an **audio track** under its lanes (`TimelineComponent::setAppHost`): the song's waveform (`AudioThumbnail`) with its name, a dashed drop zone when empty ("Drop a song here, or click to choose one"), highlighted while a file is dragged over the window; click or drag it (or the ruler) to move the playhead; right-click to replace, remove or reveal the song. A new song fits the timeline to its length. Audio Playground's app gets a timeline too (Blend lane over the whole track, no cues: `setShowsCues(false)`), since Blend has no DAW automation to follow. The export page renders straight away ("Export"), with real progress (the song's length is known) and the encoder in use in the status line; **Cancel export** shows while rendering or finishing (the same button as Export; it stops the render, deletes the unfinished video and returns to ready); in a DAW there is only Disarm before the bounce.
- **Encoders (none of them FFmpeg's own for H.264, AAC or ProRes).** The exporter runs the bundled `ffmpeg` program (see "How the video is written" below) and names the encoder: `VideoExporter::systemEncoderName()` is `h264_videotoolbox` on the Mac (Apple's, hardware when the Mac has it: `-allow_sw 1`) and `h264_mf` on Windows (Media Foundation, CPU). `ExportSettings::hardwareEncoding` first tries the GPU H.264 encoder this machine can run (`hardwareEncoderCandidates`: `h264_nvenc` then `h264_amf` on Windows, none elsewhere; probed once in the background with a real two-frame encode, `findHardwareEncoder`), falling back to the system's encoder when there is none or it fails at this size (and, on Windows, to a GPU encoder when Media Foundation's is missing: the N editions). The export page shows a "Hardware acceleration" checkbox wherever the build has candidates (Windows), enabled and on when the probe finds one ("Encodes with NVIDIA NVENC (GPU)"), otherwise disabled with the reason. This applies to the Windows plug-ins as well as the apps. The encoders load the NVIDIA / AMD driver at run time, so one build serves every PC. Tests exercise the path with Apple VideoToolbox (`setHardwareEncoderCandidatesForTesting`).
- **Songs:** WAV, AIFF, FLAC, Ogg and MP3 everywhere (`JUCE_USE_MP3AUDIOFORMAT`), WMA on Windows (`JUCE_USE_WINDOWS_MEDIA_FORMAT`: JUCE's Windows Media reader, which does **not** read M4A). M4A (AAC, Apple Lossless), AAC and MP4 audio: Core Audio reads them on the Mac; on Windows `SongDecoder` decodes them with Media Foundation (its DLLs loaded from System32 at run time, so the app still starts on Windows N without the Media Feature Pack, and then explains) into a 32-bit float WAV in the temp folder, which `AppEngine` plays, draws and exports from (`decodedSong`) while the project keeps the original file. The decoded copy is deleted when the song changes, is removed, or the app closes; copies left by a crash are deleted after a day (`removeStaleFiles`). Decoding runs on its own thread (multithreaded COM) while the app waits, with a wait cursor. **The Windows decoder has not been compiled or run yet** (written on the Mac; its WAV half, `FloatWavWriter`, is tested on the Mac by AppChecks). On Windows: build, drop an AAC and an Apple Lossless `.m4a` on the app (it should play, draw the waveform and export with sound), and try `LyricVSTProjectExport <project> out.mp4` with `PROJECT_EXPORT_SONG=<song.m4a>`. AppChecks' M4A part (ffmpeg converts the test song, then load, waveform, export) does the same, once AppChecks runs on Windows (see Build System: it is written for the Mac).
- **Tests:** `LyricVSTAppChecks` and `AudioLabAppChecks` (the same `Tests/AppChecks.cpp` for each edition): loading and refusing files, playback through the plug-in and its play head, seeking and tempo, whole-song exports with the system's and the probed encoder, checked with `ffprobe` (`Tests/VideoProbe.h`: length, audio and video streams), refusing to export without a song, undo (gestures, grouped looks, script edits, playback is not an edit), project save / reopen / moved folder / missing song / other product / junk, a project's snapshots imported (in the app, and in a DAW through the editor and a dropped project: every snapshot, Blend, the custom font, frame, safe areas and preview quality; not the script, Blend lane, song or tempo; one undo step; a missing font is said; non-number values), a project saved in a DAW (no song) that the app opens, and the editor's app features (timeline and transport shown, drops, Play, the export page), the monitor volume (the speakers at half volume get a quarter of the level and nothing muted, while the plug-in's analysis is the same at every volume; a change glides over a block; a muted app's export still has the song at full level; the slider, mute and unmute, and the narrowest window), and M4A songs in AAC and Apple Lossless (load, waveform, export). `APP_DUMP=<dir>` writes each app's window.

#### Before the apps ship
- **Installers: done** (`installer/`, see `installer/README.md`). Mac: `installer/mac/build-installers.sh` makes one .pkg per product from `dist/mac` (choices: app in /Applications, VST3 and AU in /Library/Audio/Plug-Ins; `BundleIsRelocatable` and `BundleIsVersionChecked` off, so it installs where it says and what it carries: with the version check on, the Installer skipped every bundle whose installed copy had a higher version, which after the renumbering from 2.0.0 to 1.0.0 meant it installed nothing while reporting success; a `preinstall` in the VST3 and AU packages removes this product's plug-ins under their earlier names (`lyricVST` / `LyricVSTv2`, `audioLAB`, 2.0.0, same plug-in IDs) from /Library and the console user's Library, only when their bundle identifier says they are ours (`com.hainstorm.LyricVSTv2`, `com.hainstorm.audioLAB`...): left installed, macOS loads the higher-versioned old Audio Unit instead of the new one (auval on the development Mac validated the September build), and DAWs list two VST3s; an AU postinstall restarts `AudioComponentRegistrar`), `--sign` / `--notarize` sign inside out, build with `productbuild --sign`, notarize and staple. Windows: `installer/windows/installer.nsi` (NSIS 3.09+, which the script insists on: the uninstallers of earlier versions have CVE-2023-37378; free with a zlib licence, one script for both products: `/DPRODUCT=`; chosen over Inno Setup 6.5+, which asks commercial users to buy a licence) via `build-installers.ps1` (components app + VST3 + optional desktop shortcut, Program Files + Common Files\VST3, Start menu, `.lyricvideo` / `.audioplayground` association, per-product uninstall key `Hainstorm <product>` that must never change; an update reuses the installed folder and parts and replaces the whole VST3 bundle), `-Sign` signs every .exe / .vst3 with `WINDOWS_SIGN_COMMAND` and NSIS signs the uninstaller and setup through `!uninstfinalize` / `!finalize` lines the script writes to `sign.nsh` (each with `= 0`: NSIS ignores a signing command's result otherwise, and an unsigned uninstaller would go unnoticed inside a signed setup). The .nsi was compiled with makensis 3.09 and installed / updated / uninstalled silently under Wine (files, shortcuts, registry, stale files removed on update, the other product untouched); `build-installers.ps1` has been run on Windows with makensis 3.12, unsigned (`-Sign` has not, and neither setup has been run there). With the app left out, the finish page's "Open" box is unticked as well as hidden: hidden but ticked, Finish ran `OpenApp` for an app that was not installed, and Explorer opened a folder window instead.
- **Signing: documented in `SIGNING.md`** (certificates, commands, and what skipping each part costs).
- **No activation or licence checks.** Buyers get the installer from the itch.io sale (first install and updates); there is no activation system, demo mode, watermark or export restriction. An earlier design (a one-time online activation with signed licence files, plus a watermarked demo) was built and removed; it is in git history (commits `2d07e4a` and `aaa5d27`).
- **Mac FFmpeg: done by `build-mac.sh`** (see Build System). A build configured without `LYRICVST_FFMPEG_EXE` (quick development builds) carries no ffmpeg and runs the one installed on the machine (Homebrew's): fine for development, not for shipping. A build configured with it (`LYRICVST_SHIPS_FFMPEG=1`) runs the ffmpeg beside it and no other: `VideoExporter::ffmpegPath` never falls back to the PATH (on Windows a bare `ffmpeg.exe` would be looked for in the current folder first, which is wherever the last project or song was opened from).
- **Licensing (the `commercial` branch: closed-source).** `COMMERCIAL_CLEARANCE.md` lists everything that needed clearance and what was done. In short: no x264 and no GPL anywhere; FFmpeg is built under the LGPL and is **never linked in** (the products run the `ffmpeg` program and pipe frames to it: `Source/EncoderProcess.h`), so the products themselves are not derived from it; H.264, AAC and ProRes are encoded by the operating system's or the GPU's encoders, not FFmpeg's; JUCE is 8.0.15, whose VST3 SDK (3.8) is MIT-licensed, under the commercial JUCE licence (Starter tier while revenue is under $20,000 a year; `JUCE_ASIO` must stay off: JUCE's ASIO SDK is GPLv3); `juce_opengl` is not linked. `build-mac.sh` and `build-windows.ps1` fail if the ffmpeg they are about to ship is a GPL build. The notices and the licence agreement are drafts in `THIRD_PARTY_NOTICES.md` and `installer/EULA.txt` (both carry a legal-review banner and [DECISION] markers), compiled into the apps and plug-ins by `juce_add_binary_data` together with the LGPL's text (`licenses/FFmpeg_LGPL.txt`) and shown by `Source/AboutNotices.h` (the apps' Help > About, the plug-in's About button in the footer). Still open: the Windows `ffmpeg.exe` is vcpkg's full build (LGPL, but with FFmpeg's unused codecs inside); the licence texts of JUCE's bundled libraries; counsel's review.
- **Icons and identity.** No app icon yet (`ICON_BIG` / `ICON_SMALL` in `juce_add_plugin`); the apps share their plug-in's bundle ID (`com.hainstorm.LyricVideoMaker`, `com.hainstorm.AudioPlayground`) and version (`project(... VERSION)`).

---

## Project Structure

```
lyric_vst_opus/
├── CMakeLists.txt, HANDOFF.md, plan.md, UX_PLAN.md
├── Source/
│   ├── PluginProcessor / PluginEditor     host state, snapshots, editor layout
│   ├── LyricManager, LyricRenderContext   script (sections, word marks), cue timing,
│   │                                      drops, Blend lane; per-frame cue facts
│   ├── AudioAnalyzer, AudioVisual         band levels, scope/waveform/loudness feed
│   │
│   │   The look
│   ├── LookParams.h        every visual setting of one look
│   ├── CreativeEffects.h   the effect values inside a look (data only)
│   ├── LookControls.h      THE registry: every control once, in look stack order
│   │                       (ID, name, page, section, range, unit, field). Parameters,
│   │                       presets, snapshots, search, randomise, beat targets and
│   │                       the colour picker all read it.
│   ├── LookAdvice.h        why a control does nothing (+ fix), interaction badges,
│   │                       first-use tips, contrast, solo / before-after, randomise ranges
│   ├── LookModifiers.h     per-frame changes: macros, Repetition, Beat choreography, drops
│   ├── PaletteTools.h      palette from an image (kept readable)
│   ├── ColourPicker        colour swatches and the picker overlay (hue + saturation/value or mix)
│   ├── ColourLut.h         .cube LUT loading (3D and 1D) and trilinear lookup
│   ├── FrameFormats.h      16:9 / 9:16 / 1:1 / 4:5: preview shape, safe areas, export sizes
│   │
│   │   Rendering (see "Rendering engine" below)
│   ├── FrameRenderer       one output frame: a look, or two snapshots + transition
│   ├── Transitions         dissolve, weighted swipe, CRT channel, tape tear
│   ├── LookRenderer        one look to an image, in named stages (LookFrame)
│   ├── RenderCost.h        per-stage timing of preview frames (the LOAD meter)
│   ├── LyricText           fonts, plain / letter-effect / posed layout, auto wrap
│   ├── RenderKit.h         float layers, blurs, noise, CRT warp, row thread pool
│   ├── LyricPreview        the preview component and its render thread
│   ├── LetterStyle         Melisma, Decode, Ransom, Living Letters vines, word marks
│   ├── PosedLayout         the Cut-Paper stage: word poses, stop-motion arrival
│   ├── Watercolor, CutPaperStage   the two materials
│   ├── MaterialPalette, MaterialLight, MaterialGlyphField, MaterialMath
│   │
│   │   Editor
│   ├── DesignPanel         the look stack (stages > pages > controls)
│   ├── QuickStart.h        the six-step guided first run
│   ├── AudioRoutes.h       Audio response > "Moved by audio" list
│   ├── PresetBlendBar.h    Blend slider, snapshot strip + snapshot tools, transition nodes
│   ├── TimelineComponent   cues, section band, drops, Blend lane (apps only)
│   ├── LyricLineEditor     script rows, sections, word marks, reading-speed warnings
│   ├── ExportPanel, NewcomerTour, QuickMacros, HoverHelp, ...
│   ├── PresetManager, LookLibrary, PresetBlend.h, StartupDefaults.h
│   ├── VideoExporter       offline export during the DAW bounce
│   └── EncoderProcess      the bundled ffmpeg program, fed frames on a pipe
└── Tests/                  checks (ctest) plus review tools:
    EffectGallery (contact sheets of every effect pair) and
    CompatMatrix (pairwise parameter compatibility report)
```

### Rendering engine
`FrameRenderer::render` is the entry point for preview and export. Without a
snapshot bank it renders one look with `LookRenderer::render`; with one it
renders the two snapshots either side of Blend and combines them with the
node's transition (`Transitions`). `LookRenderer` runs a `LookFrame` through:

1. `resolveLook`: quick macros (`LookModifiers::applyMacros`), bypass, type
   sized to the frame's shorter side (vertical frames), auto wrap, then
   Repetition / Beat / drop modifiers and the automatic effect combination
   (Cut-Paper poses the CRT lyric; CRT texture reaches the materials).
2. `buildLyricLayers`: shadow, lyric light, visualizations, unlit artwork
   (vines, Ransom scraps), with a per-thread cache for export.
3. `buildLightLayers`: glow, bloom, the vines' own glow.
4. `buildMaterials`: `WatercolorFrame`, `CutPaperStageFrame` and the
   artwork they lay in their own medium.
   Watercolor seeps: `MaterialGlyphField::seep()` (built once per field,
   on first use) seeds every piece of ink at a random, stable deep point and
   measures travel from it through the letter (Dijkstra; 2.4x slower into a
   28 px ring of paper). Letters start staggered along the ink direction
   plus a little randomness; the front spreads like capillary flow (sqrt of
   time), feathered by paper fibres, with water running ahead of the
   pigment and a darker rim just behind the moving edge. The front is only
   followed inside the letters: around them, the water, the colour and the
   Typography Glow / Bloom halo fade in as the ink reaches the letter
   (`letterClock` 0.08 to 0.95, in the letter's own absorb time), the halo
   growing outward (sqrt of time, soft front) to full reach by about 2,
   and each letter's delay gives way to the average across the ring, so
   nothing changes at the ring's edge. (Following the front out into the
   paper stopped everything at the 28 px ring, a hard-edged "bubble" round
   each letter, until the rest appeared at once: `checkWatercolorSoakIsSoft`.)
5. `prepareShading`: per-frame constants.
6. `shade`: per pixel, `shadeCrt` (coverage) -> palette -> `materialAt` ->
   `applyTubeSignal` -> `applySceneToMaterials` -> `finish` (vignette, grade).
   Materials are seen through the tube's curvature but continue past it
   (`signal`); their visualization and vine layers are drawn with the same
   margins past the frame as the CRT's (`buildMaterials`' `pad` / `rows`), so
   a scope, waveform or spectrum painted in Watercolor or Cut-Paper carries
   on past the curved edges instead of being drawn out into flat lines
   (`checkMaterialsCurveAtEdges`); the tube's scanlines/noise/static over them (`signalTexture`)
   are scaled by the materials' share of the frame, since the CRT share
   carries its own, so Blend out of a paper look has no end jump;
   (no pull to the background beyond the tube), so Blending from a paper
   look to a curved one shows no tube outline.
   RGB split on the materials is a per-row horizontal shift of the material
   term after they are sampled once (full quality, no extra material samples).
   On the CRT surface, when the lyric is darker than the background
   (`splitSign` < 1), the split's colour is mirrored around its brightness so
   the fringes stay red/blue instead of turning cyan/yellow.

**Transparent background** (Colour > Background, `bg_transparent`, a per-look
checkbox in both products) keys the background out at the end of `shade()`:
`LookFrame::keyed` un-composites each finished pixel from the key colour (the
palette background through the grade, `prepareShading`). Alpha is the larger
of the least alpha that reproduces the pixel over the key ("colour to alpha")
and how far the pixel lies along the palette from background to foreground, so
full-strength words are solid in their own colour (grey stays grey) while glow,
bloom, shadow, noise, static, grain, backdrop, light leak, paper, ink and
visualizations keep exactly their share: laid back over the background colour,
every frame is unchanged (CreativeEffectsChecks checks this for every effect
page and every factory look). Letterbox bars stay solid. Images carry
premultiplied alpha from there on: `FrameRenderer` passes `alpha` to the
transitions, whose alpha paths mix premultiplied pixels (the opaque paths are
unchanged, byte for byte); Blend fades `bgTransparent` continuously between
snapshots (`PresetBlend::interpolate`). `LyricRenderContext::opaque` renders
as if it were off. `PresetBlend::usesTransparency` (the look or any stored
snapshot) drives the rest: the preview and the Looks library draw the frame
over a checkerboard (`Transparency.h`); applying a look keeps transparency on
(`PresetBlend::keepTransparency`); randomise leaves it alone. Export: the
export page disables MP4 and offers "MOV - ProRes 4444 + alpha" on the Mac,
"MOV - QuickTime Animation + alpha" on Windows (`VideoExporter::alphaFormatName`;
bitrate and GPU encoding do not apply), and `VideoExporter::armExport` enforces
it for every caller (DAW or app): `requireAlpha` makes the output a `.mov`, and
the exporter encodes unpremultiplied BGRA with the first of
`alphaEncoderCandidates` that works: `prores_videotoolbox` (Apple's own ProRes
4444 encoder, Mac only, run as Apple's software encoder with `-require_sw 1`:
the Mac's ProRes engine gives up with "Error encoding frame: -12912"
(VideoToolbox's encoder malfunction) on frames of fine detail in colour and
alpha, such as CRT scanlines and noise over a transparent watercolor look
(the project kirky.lyricvideo failed at frame 310, and random noise fails at
640x360), after compressing the frames before to several times ProRes 4444's
usual size; the software encoder keeps to that size and is far faster than
rendering; FFmpeg's `prores_ks` is not used or built), then
`qtrle` (QuickTime Animation, lossless, ARGB). Then the ffmpeg program attaches
the AAC audio as usual. Factory looks made for it: "Waveform Surfer", "Master Overlay" and "Refreshing Phase" (Audio Playground). Tests: CreativeEffectsChecks
(`checkTransparentBackground`), `LyricVSTAlphaExportSmoke` (a DAW bounce asked
for MP4 writes a MOV with alpha, and frames of random noise encode through
`VideoExporter::encoderArguments` with the alpha encoder) and the AppChecks (the app's export page and
a whole-song alpha export).

Each stage is wrapped in a `RenderCost::Scope`; the preview's render thread
points `RenderCost::sink()` at a local cost so the LOAD meter and the export
estimate see real stage timings. Nothing else pays for it.

Everything depends only on cue time, song time, audio and seeds, so seeking,
preview and export agree. Refactors should keep renders byte-identical:
render the EffectGallery sheets before and after and compare them.

---

## Build System (CMakeLists.txt)

- **CMake 3.22+**, policy CMP0177 NEW, `LANGUAGES C CXX`, C++20
- **JUCE 8.0.15** via `FetchContent` (JUCE 7 did not compile on macOS 26; 8.0.11 and later carry the MIT-licensed VST3 SDK)
- **Plugin formats:** VST3 + AU on macOS; VST3 on Windows; plus the Standalone app on both (see "The apps")
- **Mac release builds:** `build-mac.sh` (`--install` also installs). It downloads pinned, checksummed sources into `build-mac/src` (nasm 2.16.03 as a build tool, FFmpeg 7.1.2), builds a minimal LGPL `ffmpeg` program for arm64 and x86_64 (`--disable-autodetect --disable-everything`, no `--enable-gpl`, plus only what the products use: the `h264_videotoolbox`, `prores_videotoolbox`, `qtrle` and `aac_at` encoders, the `rawvideo` and `pcm_s16le` decoders, mp4 / mov muxers, rawvideo / mov / wav demuxers, file / pipe, the filters the program needs; VideoToolbox and AudioToolbox), lipos the two into `build-mac/ffmpeg-7.1.2-lgpl-4/universal/bin/ffmpeg`, then builds all six targets universal (macOS 11+) with `-DLYRICVST_FFMPEG_EXE=<that>`. CMake links nothing of FFmpeg: it copies the program into each bundle's `Contents/Helpers`, where `VideoExporter::ffmpegPath` looks after the binary's own folder. The script collects `dist/mac` (`*.app`, `VST3/`, `Components/`) and fails if any binary links something outside `/System/Library` and `/usr/lib`, is not universal, or if the ffmpeg is a GPL build.
- **Windows:** built natively with MSVC by `build-windows.ps1` (Visual Studio 2022 or 2026, or the Build Tools of either, with "Desktop development with C++", plus Git). The newest Visual Studio installed is both the developer shell and CMake's generator (`Visual Studio 17 2022` / `Visual Studio 18 2026`, with `CMAKE_GENERATOR_INSTANCE`; a build folder made for another one is deleted and built again: CMake does not move a folder to another generator). It checks out vcpkg in `build-windows\vcpkg` at one commit (`$vcpkgCommit` in the script: FFmpeg's version, patches and source checksum follow from it; changing it removes vcpkg's `installed` folder so that FFmpeg is built again), builds a static `ffmpeg.exe` under the LGPL (`x64-windows-static`; features `core,avcodec,avformat,avfilter,swscale,swresample,ffmpeg`, never `gpl` or `x264`; vcpkg's port enables Media Foundation), checks that it has the `h264_mf`, `aac_mf` and `qtrle` encoders and is not a GPL build, builds both VST3s and both apps (`LyricVST_VST3`, `AudioLab_VST3`, `LyricVST_Standalone`, `AudioLab_Standalone`; static MSVC runtime; nothing from vcpkg is linked), copies `ffmpeg.exe` next to each plug-in binary and each app (`LYRICVST_FFMPEG_EXE`, which `VideoExporter::ffmpegPath` finds there first) and collects them in `dist\windows` (`VST3\*.vst3`, `Lyric Video Maker\`, `Audio Playground\`; `-Install` also copies the VST3s to `C:\Program Files\Common Files\VST3`). FFmpeg is built with the `nvcodec` and `amf` features for NVENC / AMF when vcpkg can (falling back without them; the script prints which GPU encoders the build has). JUCE 8 refuses MinGW (`#error` in juce_TargetPlatform.h), so cross-compiling from macOS would need clang-cl with Microsoft's SDK. **Run on Windows 10 (October 2026, MSVC 19.51 from the Visual Studio 2026 Build Tools, FFmpeg 9.0.2 from the pinned vcpkg, an NVIDIA card):** the script and `build-installers.ps1` (unsigned) from start to finish; the test programs that do not need macOS (AudioAnalyzerChecks, PresetBlendChecks, TemplateChecks (now LibraryChecks), HostUndoChecks, CreativeEffectsChecks, RenderFuzz, AudioLabChecks, EditorInteractions); and exports through the plug-in's exporter: H.264 by Media Foundation and by NVENC with AAC by Media Foundation, QuickTime Animation with alpha, Full HD, a destination with letters outside ASCII, a cancel while rendering. Not run on Windows: AMF (no AMD card), `-Sign`, the installers themselves (compiled only), and the tests that are written for the Mac: ExporterSmoke and EditorSnapshot write to `/private/tmp`, AppChecks expects VideoToolbox and paces playback on the Mac's timing, and `VideoProbe` needs an `ffprobe` (vcpkg's FFmpeg is built without one). With the Visual Studio generator the tests' ffmpeg is copied beside them per configuration (the `LyricVSTTestFfmpeg` target), and EditorInteractions is built with `_CONSOLE` (JUCE's `START_JUCE_APPLICATION` makes a `WinMain` otherwise, which a console program does not link).
- **Shipping product:** `Lyric Video Maker` by Hainstorm. The original V1 plugin is retired; both its VST3 and AU bundles were moved to Trash at the user's request.
- **App icons:** the 1024 px artwork is `lyricVSTicon.png` and `audioPLAYicon.png` in the repository root. CMake passes each target its icon as `ICON_BIG` (JUCE makes the `.icns` / `.ico`): on macOS the system-shaped copy `Resources/Icons/<name>-mac.png` (824 px rounded square on a transparent canvas), elsewhere the artwork itself. `swift Resources/Icons/make-icons.swift` (run from the repository root, on a Mac) remakes those copies and the Windows installers' `installer/windows/<product>.ico` (picked up by `installer.nsi` as `MUI_ICON`); run it whenever the artwork changes.
- **Visible branding:** `PLUGIN_NAME`, `PRODUCT_NAME` and the description are `Lyric Video Maker`; the wordmark and generated `LVM_...` export filenames use the short title (see Names, above). Plugin code `LYV2`, serialized state tags and source/build target names deliberately remain stable for compatibility. Do not change them to the retired V1 identity.
- **Plugin identity:** Company "Hainstorm" (HAIN), Plugin "LYV2"
- `EDITOR_WANTS_KEYBOARD_FOCUS TRUE`, `NEEDS_MIDI_INPUT TRUE`, `COPY_PLUGIN_AFTER_BUILD TRUE`
- `LYRICVST_COPY_PLUGIN_AFTER_BUILD` can be set OFF for sandboxed/CI builds; it defaults ON for normal local installation
- **How the video is written (no FFmpeg linking):** `VideoExporter::openEncoder` starts the `ffmpeg` program (`EncoderProcess`: a child process with a pipe on its standard input; POSIX `posix_spawn`, Windows `CreateProcess`. On Windows the program is given its three standard streams and nothing else of the host's, through a `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, and the pipe is made like `CreatePipe`'s but with our end overlapped, so that a write ffmpeg is not taking ends on a cancel, as `poll` allows on the Mac; a plain `WriteFile` to a pipe cannot be given up) with `-f rawvideo -pixel_format bgra ... -i pipe:0 -c:v <encoder>`, after `encoderWorks` has checked each candidate with two blank frames at the export's size. Each rendered frame is written to the pipe (`writeFrame`); closing the pipe ends the file (`finishEncoder`). What ffmpeg reports goes to a temporary log, whose first line is added to an error message (`encoderComplaint`). `ffmpegEncoders()` asks `ffmpeg -encoders` once for what the program has. `bindAudioWithFfmpeg` then joins the bounced WAV as AAC (`aac_at` / `aac_mf`; resampled to 48 kHz unless it is 44.1 or 48). No FFmpeg headers or libraries are needed to build the products or the tests; the tests read the results with `ffprobe` and `ffmpeg` from the development machine.
- **JUCE modules:** `juce_audio_utils`, `juce_audio_processors`, `juce_gui_extra`, `juce_dsp` (no OpenGL: the preview is software-rendered and presented as an image)
- **Compile defs:** `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_VST3_CAN_REPLACE_VST2=0`
- Installed to: `~/Library/Audio/Plug-Ins/VST3/Lyric Video Maker.vst3` and `~/Library/Audio/Plug-Ins/Components/Lyric Video Maker.component`. Retire any previously installed `LyricVSTv2.vst3` when installing the renamed bundle to avoid duplicate plugin identities. Old V1 sessions are not automatically migrated to V2.

---

## Renderer notes

### Renderer performance notes
- `RowThreadPool` (RenderKit.h) is a persistent worker pool shared by all renders; `runRowsParallel` hands it row chunks and the caller works too. Glow is a separable 7+7-tap pass, mathematically equal to the old 7×7 bilinear grid.
- **Custom fonts are per processor:** `refreshCustomFont` loads `CustomFontState` (file, key, typeface) whenever `custom_font_path` changes (selection, undo, any state restore via `restoreContentHistory`). `getRawLookParams` puts it in `LookParams::customFont`; `PresetBlend::resolve`/`interpolate` pass it to stored looks. The editor never sets fonts on the renderer. Thread-local caches compare the look without its font pointer plus the font key, so no typeface outlives its processor. The preview uses the per-thread text/shadow cache (`useTextCache = true`).
- The preview component is plain software (no OpenGL): the worker renders, sets `frameReady`, and the 15 Hz timer repaints only then. Scenes render through `LookRenderer::render`; `FrameRenderer::render` composites transitions from those images.
- `LookControls.h` (`lookControls`) is the single list of look controls. Parameters, preset XML (`PresetManager::toXml/fromXml`, which also reads older camelCase attributes), snapshot state and interpolation (`PresetBlend`), templates, the look layer, randomise, beat targets, search and history loop over it. Add a new control there (in its page's place) and it appears everywhere.
- `processBlock` must not read `LyricManager` (the message thread edits it).
- **Menus on Windows** (`LyricLookAndFeel`): opaque background and no drop-shadow windows (`getMenuWindowFlags() == 0`). A translucent JUCE popup menu on Windows is a layered window with four blurred shadow windows built on every open (about half a second for the snapshot and transition menus). Item text widths are cached (`popupTextWidths`).
- **Loudness art (sun / moon):** `lu_glow` (Glow) sets the sun disc's light (0% a dim crisp disc, 50% the usual soft sun, 100% twice the light: the sun never disappears) and the moon's shine (body, earthshine, craters); `lu_edge` (Edge glow) sets the sun's ring and the moon's halo. The moon's halo is annular (nothing at the centre, strongest at the rim): a centre-peaked halo shone through the moon's shadow as a bloom.
- **Off-screen images are software images** (`juce::Image(..., juce::SoftwareImageType())`) everywhere in the render pipeline. JUCE 8 on Windows makes a plain `juce::Image` a Direct2D (GPU) image, and drawing the audio visualizers (paths, strokes, gradients) into those and reading the pixels back left them invisible in Audio Playground on Windows, while everything computed in floats still showed. Software images draw and read back the same on every platform.

### Projects, look files, preset banks and the newcomer demo
The products keep two kinds of file: **projects** (`.lyricvideo` / `.audioplayground`: everything) and **look files** (one `.xml` per look). Templates (`.lyrictemplate`, `TemplateManager`) were removed in October 2026: a project carries every snapshot already, and a DAW's plug-in imports a project's snapshots. Old `Templates/` folders in libraries are left alone and read by nothing; the user's six templates were converted once into projects in `<Desktop>/Lyric Video Maker Saves/From templates` and `<Desktop>/Audio Playground Saves/From templates`.
- **Library folder:** `PresetManager::getLibraryDirectory()` = `~/Library/Hainstorm/<product>` (looks in `Presets/*.xml`). Tests call `PresetManager::setLibraryDirectoryForTesting(scratch)` and must never touch the real library. `PresetManager::toXml/fromXml` is the look format shared with banks.
- **Importing a project's snapshots** (`AppProject::readSnapshots` + `AppProject::importSnapshots`, in the app and in a DAW): from the project's plug-in state, every snapshot with its transition and the entered one (whose edits the saved bank already holds: the `layer` format, older than app projects), Blend, the custom font and LUT (used when the files exist on this computer, else named in the notice; a project without them keeps the current ones), the frame format, safe areas, auto quality and preview quality. Not its script, Blend lane, drops, song, tempo, playhead or undo history. `LyricVSTAudioProcessor::applySnapshotBank` applies the snapshots as one undoable content edit, loads the look layer, sets Blend (one gesture; a Blend that is not a number is 0) and keeps the entered snapshot until Blend moves. Another product's project, junk and unreadable projects are refused with a reason (`readProject`).
- **Saving a project in a DAW:** `AppProject::save(file, processor)` writes the plug-in's state as a project with no `Session` (no song), for the app to open or another project to import.
- **Look files:** `LookLibrary::importLookFiles` (Project > Import look file..., several at once, or look files dropped on the window) adds each look to the library of the product it is for (a look without `text_size` is Audio Playground's; that one goes to Audio Playground's library and the notice says so), skips a look already there (yours under its name or a renamed copy, or a factory look shared back) and renames clashes ("name (2)", also against factory names); files that are not looks, or larger than 4 MB, are named in the notice. **Show Look in Finder** ("Show Look in File Explorer" on Windows) in the Looks window shows any look's file: yours is its own file, a factory look is written out to the library's `Factory looks/` folder (which the library does not read) by `LookLibrary::fileToShow`.
- **Preset banks** (`.lyricbank`, `LookLibrary::exportBank/importBank`): a 12-byte `LYRICVSTBANK` header, an int version (2), then gzip XML `LyricVSTBank` with one `Product` element per product (`name` = `Lyric Video Maker` / `Audio Playground`), each with `Presets` (your looks). **Export** (from either product) reads both libraries' files (`PresetManager::getLibraryDirectory(bool audioLabEdition)`), as raw XML: one product does not know the other's controls. **Import** (in either product) puts each product's looks into that product's library (file based for both), skipping looks already there and renaming clashes, and the notice says how many went where. Banks from before templates were removed also carry `Templates`: those are counted and left out ("left out 2 templates (templates are now projects)"). Version 1 banks (one unnamed list) still import, sorted by their looks. With `setLibraryDirectoryForTesting`, the other product's library is the folder `Other product library` inside the scratch library.
- **Newcomer demo** (`LookLibrary::loadNewcomerDemo`): three factory looks as snapshots, **Tuff**, **CRT 1** and **Night Signal**, with transitions CRT channel then Blend, Blend at 0. Loading it adds `newcomerDemoLyrics()` to an empty script and starts `NewcomerTour` (11 steps: welcome, script, timing, preview, the look stack, Words, Colour, Looks, snapshots and Blend, export, "make it yours"). The tour dims the editor except the highlighted area, which stays clickable; Esc/arrows/Back/Next/"Skip to quick start". When the tour ends (or is skipped) the Newcomer Demo continues with `QuickStartPanel` in the right rail: six steps that each do their step (add lyrics and tag the chorus, arm timing, browse looks, Size/Colour/Energy sliders, one look per section, export) and tick off when done. The demo is reachable only as a whole: **Project > Newcomer Demo**, and by itself once, the first time Lyric Video Maker opens on a computer (`runFirstLaunchDemoIfDue`, 0.6 s after the editor opens and only while it is showing: an empty project, nothing open over the editor; remembered by `.newcomer-demo-shown` in the user's library, written before the demo starts, so a library that cannot be written never shows it again and again; never in a test program, whose processor has no wrapper type, unless `setFirstLaunchDemoForTesting(1)`). There is no separate tour or quick start entry, and no welcome panel: an empty project shows the preview itself (the wordmark in the look; the "Make every word move" panel over it was removed). *One look per section* tags sections from repeated lines, or, when nothing repeats and nothing is tagged, alternates Verse/Chorus every four lines; it makes the snapshots even before the lines are timed (the Blend lane needs timing).
- **Toolbar Project menu:** in the app first **Load recent saves** (the app's Open Recent list, newest first: opens the project itself through `AppHost::openProject`, asking to save changes first); then *Snapshots from a project*: **Import snapshots from a project...** and, in the app, **Import snapshots from a recent save**; in a DAW **Save as project file...**; then *Your looks*: **Import look file...**, **Export preset bank...**, **Import preset bank...** (native file choosers), **Show library folder**; and **Newcomer Demo** (Lyric Video Maker). Dropped on the window: look files are imported in both; a project opens in the app and has its snapshots imported in a DAW. Results appear as accent notices in the help strip (`HoverHelp::showNotice`).
- **Looks** (toolbar) opens the Looks library (`openLooksLibrary`, restored from the pre-gallery preset library): a window over most of the editor with every look (Hainstorm collection, then yours) in a scrolling list and a 16:9 still preview rendered with the project's lyric. Apply look (or double-click / Return) applies it to the edited snapshot (`loadPreset` -> `applyLook`, one host gesture per changed control, snapshot renamed). Every look has Show Look in Finder (see above); your looks also have Delete; Save current look... reopens the window in save mode (name field, picking a name overwrites after confirmation); saving also names the entered snapshot after the look, at once (`performSave`, one undoable bank edit). There are no recipes, stage looks or mood tags.

### The look stack (Design)
- `DesignPanel` home (page id 100, `DesignPanel::stackPageId`) lists the stages of `lookStages` in render order (the Quick stage's macros are in the toolbar, see below): Words, Colour, Medium, Artwork, Light, Lens, Scene & frame, Movement. Stage headers show only a title and purpose (no per-stage dice or locks); Randomise and Vary sit at the bottom of the stack. Each page row (`StackRow`) has a bypass dot (lit = on, Alt-click = solo in the preview) and an interaction badge from `LookAdvice::interactionBadge`. The control search field is in the toolbar (right of Project and Looks) and forwards to `DesignPanel::setSearchText` (Cmd-Backspace clears it; Escape only leaves the field); the stack then lists matching pages and controls, and a result reveals its control with a pulsing outline (a quick macro's, in the toolbar: `onRevealToolbarControl`).
- **Quick macros** (`QuickMacros.h`, Lyric Video Maker only): Energy, Grit and Chaos in the toolbar, right of the search, as three labelled sliders filled from the middle (-100% to +100%, 0% = the look as set; the `bipolar` slider property in `LyricLookAndFeel`). Each is its host parameter (`SliderAttachment`) and edits the entered snapshot (`setLayerValue`), shows the entered snapshot's value (`showValues`), opens the control menu on right-click (`DesignPanel::showMenuFor`) and resets on double-click. Without room for the three (a window narrower than about 1080 px), a **Quick** button opens them in a `CallOutBox` inside the editor; the toolbar's `QuickMacros` detaches a call-out still open when the editor goes. The Design panel keeps their rows, hidden, for search and the menus. EditorInteractions checks the layout, edits, snapshot values, the narrow call-out and closing the editor with it open.
- Pages: `DesignPanel::pageId(LookPage)` = enum index + 1. Each page has a back link and its blurb (no "Try" lines, no Before/after). Control names repeat across pages (Glow, Size, Height), so each slider's component ID is its control id; tests find sliders by that. The Colour page adds "Colours from an image" (`PaletteTools`).
- Bypass dots: clicking the dot of an effect whose controls are all at their defaults switches it on (its main amount) so it can be tried at once; clicking again before anything changes puts every control of that page back to its default (`DesignPanel::triedPages`). Otherwise the dot bypasses as before. There are no inactive-control hint lines.
- Colours: every hue control is a swatch (`ColourSwatchButton`) that opens `ColourPickerOverlay`, drawn over the editor in the Save look dialog's style with the preview left clear. The lyric and background colours pick hue, saturation and value; visualizations, vines and split toning pick hue and their "Colour mix"; the rest pick a hue. Done keeps the colour, Cancel or Escape restores it.
- Right-click any control (slider or name): Reset, Pulse on the beat (bar...eighth), Follow the level of bass/mids/treble (fills a free Beat choreography slot), Stop pulsing, Show in Moved by audio, Different per section (snapshot per section).
- Preview overrides (`PreviewOverride`: solo page, hidden page) are applied by the editor to the look and a cached copy of the bank; they are never saved or sent to the host.
- **Registry units:** `count`, `toggle` (checkbox), `choice` (menu; labels in `choices`, `"@targets"` = modulation targets grouped by page), `hertz`, `lufs`. Stepped units are published with interval 1. Snapshot blends switch stepped values at the midpoint.
- **Look modifiers** (`LookModifiers.h`): macros first (Energy: glow/bloom/sensitivity/brightness/beat amount; Grit: noise/static/grain/paper tooth/grain/roughness/bleed; Chaos: ransom/scatter/tumble/decode symbols/curl). Camera shake is no longer a control; `LookParams::shake` is only set internally (repetition tremor, drop punch), then per frame Repetition, Beat choreography and drops. They never write host parameters. `targets()` lists every continuous control (index 0 = None).
- **Repetition:** `LyricRenderContext::repeatIndex`/`wordCount` come from `atTime` (earlier script lines with the same normalised words). One-word lines are ignored unless *Single words* is on.
- **Beat choreography:** four slots: target, *Follows* (on the beat, or the bass/mids/treble level), depth (fraction of the target's range), rate, triplet, attack, curve, offset. `context.beat` (PPQ) comes from the playhead (preview) and per export block, with a 120 BPM fallback. *Drop hits* scales drop markers.
- **Word marks** (script right-click): `e` emphasise (Emphasis size/light on Type & layout), `h` hold (Melisma's held word), `x` hide. `LetterStyle::active/reshapes` take the context, so marked lines use the letter engine.
- **Letter engine** (`LetterStyle`): Melisma, Decode, Ransom, Living Letters (see the page tooltips); the text cache is bypassed while they are active. `lettersOf` gives one entry per character: glyph positions when glyphs match the characters one to one, otherwise (ligatures such as "fl", "fi") prefix-width measuring, so no letter is lost. Living Letters: tendrils tremble sideways with the bass (Bass tremble; the growth path stays put) and, on main tendrils that have finished growing, tiny flowers open at the tips, seen from the side and facing along the tendril (green calyx, a fan of petals in a rough semicircle, orange centre; any colour but green) (Flowers = share of tips, Flower size scales them; they close again as the vines wilt; blending towards a look without Living Letters sets `CreativeEffects::livFade`, a non-control that `PresetBlend::interpolate` sets to the remaining share, and the petals fall off one by one in a random order per flower, tumbling down and fading, centre and calyx last, while the vines shrink).
- **Audio visualization** (`AudioVisual.h/.cpp`): the Visualizers stage (enum `LookStage::artwork`) has five pages, each with its own bypass dot. *Scope & waveform* (Circle bends the scope into a ring; its last 64 of 512 points are pulled, with Circle, towards the samples just before the first, so at 100% the ring closes as one continuous loop instead of jumping at the top) and the *Loudness art* sun / moon (BS.1770 LUFS; Style fades the sun, its target ring and rays, into a crescent moon with earthshine, craters and a halo that brightens past the Target; Edge glow, default 50%, sets the brightness of the sun's short-term ring and dashed target ring and the soft light around the ring (the light at the centre keeps its size; Glow, default 50%, sets how brightly it shines, 0% off, 100% twice as bright), and the moon's halo, falling off quadratically below 50%: a faint ring and no halo at 0%, bright and wide at 100%) draw into the tube layer (curved, vignetted, feeding glow). *Level meters* (stereo peak meters at the sides: colour bars with yellow at -18 dB and red at 0 dB, a two-colour gradient, or Background: neutral light that moves the background toward the words' colour, so it brightens a dark background and darkens a light one, optionally as a hologram), the rest of *Loudness art* (a skyline of the last 10-60 s of loudness, one building per half second, scrolling smoothly, with windows that flicker on with the moment's loudness (Window colour diversity: a Yellow share of buildings, default 85%, light yellow with the bass band only, the rest orange with the mids only, from `bandLevels`: the last 50 ms of band RMS, -40..-6 dBFS, weighted ^1.6); an aurora curtain whose height follows short-term and shimmer momentary loudness, glowing brighter on hits with Reactive glow (bass/mid band levels and the moment, plus a soft band along its lower edge); both are weighted towards loud audio by `loudnessLevel` (0 at Target-20 LU, ((lufs-(T-20))/28)^2.2, full only at Target+8), so a -12 LUFS song sits mid-height; skyline and aurora can blend from a quiet to a loud colour by integrated loudness; all share the page's Target), *Spectrum* (log 20 Hz-20 kHz, 1024/2048/4096-point FFT, smoothing = weighted average of earlier windows, tilt in dB/oct; Height defaults to 50%; the baseline is always on the bottom edge, with no Position control) and *Stereometer* (polar or Lissajous, optional L / R labels, size up to 1.88x the frame's short side) draw into an overlay layer added after the tube's edge vignette and fixed to the frame (no camera), so meters at the frame edges stay bright; it still takes the CRT page like the tube layer: curvature (`hwCrtWarp` of the frame position), scanlines, noise, static, grain and the RGB split. Materials paint every visualization into the paper. `AudioVisualFeed` keeps 16384 recent samples, 100 columns/s with per-channel peak and RMS, and loudness; `AudioVisual::levels` and `spectrum` are deterministic functions of a frame. The RGB split (and Prism) applies to both visualization layers as to the lyric (`LookFrame::sampleSplit`).
- **Colour grade:** exposure, contrast, saturation, warmth, tint, vibrance; tone (shadows, midtones, highlights, fade); split toning (shadow and highlight colours with tint amounts and a balance); then the project's .cube LUT at *LUT strength*. The LUT is a project file like the custom font (`lut_path` state property, `LyricVSTAudioProcessor::setLutPath/getLut`), attached to every look and snapshot as `LookParams::lut`; each look keeps its own strength.

### Automatic combination (formerly the Style mix page)
The Style mix page and its parameters are gone. `layoutPose` and `signalOverMaterials` remain internal `CreativeEffects` members set in `resolveLook`: Cut-Paper poses the CRT lyric in proportion to its own amount, and the CRT texture always reaches the materials. The shared Layout & Motion stage is `PosedLayout::stage`.

### LookParams
`LookParams` holds the base look fields (glow, bloom, scanlines, warp, noise, chromatic, text size/brightness/opacity, shake, sensitivity, static, text hue/saturation, background transform, tracking, camera, band sensitivities, tint, shadow, grain, light leak, line spacing), `fontChoice` (0-5 built in, 6 custom), `CreativeEffects effects` (every effect value, the palette, macros, emphasis, beat slots, drop amount, contrast guard), and for rendering the immutable `blendBank`, `blendPosition` and `customFont`. Which member each control uses is in `LookControls.h`.

### LyricPreview
- **Curvature and the frame's edges (overscan).** `hwCrtWarp` looks beyond the frame: at Curvature 100% the frame fills only the middle two thirds of the screen, and the rest shows what lies up to half a frame past its left and right edges (more in the corners). With visualizations on, `LookFrame::overscan` makes the CRT light layers that much wider (`FloatRgb::setOverscan`: the frame's u in 0..1 maps into the wider layer, and past the extra columns a layer fades to nothing), and `AudioVisual::draw(..., overscan)` carries the width-spanning art on into them: the aurora and the skyline's back row and glow procedurally, the skyline's towers with the loudness before the frame (nothing is built past the right edge, which is now), the waveform band and the spectrum as their mirror image. Before this the layers' edge columns were drawn out sideways into streaks. The lyric's own images stay the frame's size (it ends inside the frame) and get empty columns. Without visualizations there is no overscan and nothing changes. The layers are also taller by half a frame above and below (`overscanRows`, `FloatRgb::v0` / `vScale`): the skyline's towers, with their windows, and the spectrum's fill go on under the frame's bottom edge, a straight scope trace that spans the frame carries on as its mirror image, and everything else (waveform bars, meters, aurora rays, the sun) is simply drawn whole and ends where it ends. Repeating the edge row gave stripes, and a bar flashing under any tower with a window on that row. Cost: overscanned glow and bloom are blurred at half size when the blur is at least 12 pixels wide, and `keepArtworkHue` runs on all threads, so a Full HD frame of skyline + aurora at Curvature 100% takes a little more than it did before (about 130 ms against 115 on the development Mac), and less than before at no curvature (about 78 ms).
- **Factory looks from files.** Every look file in `FactoryLooks/LyricVideoMaker/` and `FactoryLooks/AudioPlayground/` (the same `.xml` the app saves in the user's `Presets` folder) is compiled in as a factory look: `cmake/FactoryLooks.cmake` writes their text into `FactoryLooksData.cpp` in the build folder (re-run when a file is added, removed or edited), and `PresetManager`'s `factoryLooks()` parses them with `fromXml` after the looks written in the code; a file with the name of one of those replaces it. See `FactoryLooks/README.md`. `LyricVSTLibraryChecks` checks that every factory look has a name of its own (`LIST_FACTORY_LOOKS=1` prints them).
- Plain software component (no OpenGL): a dedicated render thread snapshots the look, text, context and audio, renders at `renderScale` (0.2-1.0, lowered by Auto quality while editing) and the message thread presents the finished image at once (an `AsyncUpdater`; the timer is the fallback). **The frame rate follows the headroom** (`LyricPreview::updateFrameRate`): 15 frames a second for a heavy look, stepping up through 20, 30 and 45 to 60 while a frame takes under 40% of its interval (stepping down over 50%: the load meter's green range), so a light look or a low Preview quality shows what is heard sooner and more smoothly. Above 15 the preview asks the editor for fresh inputs before every frame (`onFrame` -> `feedPreview`: levels, visualizer audio, the cue's time, the look), because the editor's own timer stays at 15 Hz. Animation-only re-renders are rate limited to the frame rate.
- Each frame is timed per stage (`RenderCost`), read by the LOAD meter and the export estimate.
- Text: font size is `textSize * height / 700` (after the look's text size is scaled to the frame's shorter side), fonts 0-5 are built in and 6 is the project's custom font (`CustomFontState`, per processor); line height is `fontSize * lineSpacing`.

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
- The audio's sample rate is the bounce's own (`processAudioBlock`'s `sampleRate`, from `getSampleRate()` of each block), not the rate the export was armed at: a DAW may play at 48 kHz and bounce at 44.1 kHz. The WAV, the visualizers' analysis (`visualFeed.prepare` at the first block) and the video's length follow it (`LyricVSTExporterSmoke --rate`).
- A cancel while the video is being finished (the encoder flushing, ffmpeg attaching the audio) is a cancel, not an error, and what ffmpeg had written of the finished video is deleted (`outputBegun`).
- The state machine is `idle -> armed -> capturing -> finalizing -> complete/error`; cancellation is safe from the editor or processor destructor.

### FFmpeg Pipeline
1. `openEncoder()` — starts the `ffmpeg` program on a unique temporary MP4 (MOV with alpha) with the first encoder that works at this size; H.264 at the chosen bitrate, no B-frames, GOP=fps
2. `writeFrame()` — writes each JUCE BGRA frame to the program's input; ffmpeg converts to YUV420P (bilinear) and encodes at the frame rate
3. `finishEncoder()` — closes the input, and ffmpeg finishes the file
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

### APVTS Parameters
In host order: `preset_blend` (**Blend**) first, then every `lookControls` entry in look stack order with `font_choice` just before `text_size`, then `render_scale`, `content_revision`, `script_revision`. Host names carry the page for effect controls ("Watercolor Edge bleed", "Beat 2 Depth"). The layout changed on purpose (pre-release; see UX_PLAN.md); do not add compatibility shims unless asked.

Fresh plugin instances use the user's `defaultIdea` look, captured in `StartupDefaults.h`. These are also the host/slider reset defaults. Existing project state overrides them; controls missing from an older project load at their defaults.

### Preset blending

- `PresetBlendBar.h` adds a 48px **snapshot** strip below the command bar (UI name: snapshots; the transition dots are **snapshot nodes**). Two snapshots by default, expandable up to 32 with horizontal scrolling. The + button sits right after the rightmost snapshot inside the scrolling strip.
- **Look layer (no host writes from snapshots):** the processor keeps an internal copy of every visual parameter (`layerFields`/`layerEffects`/`layerFontChoice`). It is what renders (`getRawLookParams`, `getCurrentLookParams`) and what Design shows. Real host parameter changes (slider drags, DAW automation, presets, host undo) are copied into it by `parameterChanged`, so they edit the entered snapshot. Entering a snapshot (click, Blend moving to a new home, removal, preset/reset on the entered snapshot) reloads it with `loadLayer` and bumps `layerVersion`: **no parameter values, gestures or undo steps reach the DAW**. The editor timer calls `DesignPanel::showValues` on a version change (sliders set with `dontSendNotification`). Host parameter values can therefore differ from what is shown until the next real edit. Because a host write equal to the host's current value never reaches `parameterChanged`, every editor edit (Design sliders, toggles, menus, `setControl`, the colour picker, Quick start) also goes straight to the layer through `setLayerValue` (`DesignPanel::onEdit`, `ColourPickerOverlay::onWrite`, `QuickStartPanel::onEdit`). `readHostLook()` reads the host values. Projects save the layer into the entered snapshot (`PresetBlend` state property `layer`); older projects load the layer from the host parameters. `loadPreset` also writes the preset into the layer, because a host value may already equal the preset's.
- **Playback:** while the DAW plays the preview always shows the blend (`getCurrentLook`), and playback starting enters the home snapshot if another was entered.
- **Preview while entered off-home:** `getPreviewLook` shows the entered snapshot alone only while it is not home *and* Blend has not moved since entering (`blendAtEnter`); once Blend moves it shows the blend, so the tick before `followBlendHome` enters the new home never flashes the old snapshot.
- **Entering snapshots:** every snapshot owns a complete look; new/default snapshots start with the plugin's default look (`defaultLook`, snapshotted from parameter defaults in the processor constructor). Exactly one snapshot is *entered* (`PresetBlendBank::activeSlot`). It renders from the live parameters, so Design controls, the main preset picker and ordinary automation edit it. Left-clicking another snapshot (`enterBlendSlot`) writes the live parameters into the snapshot being left and loads the clicked one's look into the look layer (`loadLayer`, silent). It **never changes Blend** (that would overwrite Blend automation). A left `Default` snapshot that was changed is renamed `Custom look`.
- **Home** is the snapshot nearest Blend (`getHomeSnapshot`: `round(blend * (count - 1))`; snapshot 1 at the default Blend of 0). Entering any other snapshot is a temporary edit: its button blinks and the preview shows it alone (`getPreviewLookParams` drops the bank; export and `getCurrentLookParams` still resolve the full bank). The processor timer (`followBlendHome`, 30 Hz, runs with the editor closed) enters the nearest snapshot whenever Blend differs from its last seen value (`blendAtEnter`, reset whenever a bank is restored), storing the left snapshot's parameters. So while Blend automation plays, the parameters swap to each snapshot as Blend passes the midpoint between snapshots.
- Right-click (or Ctrl-click) a snapshot for Factory presets, Your presets, Reset to default look, or Remove snapshot… (native OK/Cancel confirmation; minimum one snapshot, `processor.removeSnapshot`). Assigning a preset/reset to the entered snapshot also applies it to the parameters; removing the entered snapshot enters the new home snapshot. Menu callbacks re-read the current bank (it may be republished while a menu is open) rather than ignoring the click. A one-snapshot bank renders the live look and round-trips through project state.
- **Bypass:** `applyBypass` scales each bypassed page's amounts to zero at the start of every frame (`LookFrame::resolveLook`) and again, fully bypassed only, after the per-frame modifiers, so beat pulses, repetition and drops cannot revive one. Every effect is gated on its amount, so a bypassed one is not computed (no material frames, letter engine, CRT passes or visualizer drawing). `PresetBlend::interpolate` folds each end's bypasses into its amounts before blending (the switches are on/off and used to flip at the midpoint, ghosting a bypassed effect for half the blend). `AudioVisual::active` ignores bypassed pages; `PresetBlend::showsVisualizers` (look or any bank slot) gates the visualizer audio analysis: the processor's `visualsShown` flag (timer) for `visualFeed.process` on the audio thread, the exporter per chunk, and the editor's preview audio copy.
- **Undo scope:** `setBlendBank(bank, undoable)`. Adding/removing snapshots and preset/reset assignments create content revisions (host undo). Snapshot node transitions and entering/leaving use `undoable = false`: saved with the project and flagged via `updateHostDisplay`, but no content revision, so no undo step and no `content_revision` automation write. Restoring a content revision keeps the current transitions (per index) and entered snapshot.
- Script rows: `rebuildRows` moves keyboard focus to the script component before destroying rows, and `NavTextEditor::focusGained` ignores focus during rebuilds. Otherwise JUCE hands focus from a deleted row to row 1, selecting it and scrolling the list to the top.
- Legacy banks (no `active` property) migrate on restore: `Live look` slots snapshot the restored parameters (renamed `Custom look`) and the first of them becomes the entered slot. Restore placeholders (`legacyLive`, `pendingDefault`) are resolved in `restoreBlendBank` before a bank is published.
- Popup menus in the strip call `menu.setLookAndFeel(&getLookAndFeel())`; without it JUCE draws desktop menu windows with its stock grey look. `LyricLookAndFeel` draws themed popup backgrounds, rows, ticks, chevrons and separators.
- Slot positions are evenly spaced: `i / (slotCount - 1)`. Configure the bank before writing automation; adding/removing slots repositions existing automation. Active neighbours are highlighted. Transition dots select **Blend**, **Weighted swipe**, or **CRT channel**.
- Blend uses continuous floating-point interpolation across every numeric visual field, shortest-path circular hue/angle interpolation, and quintic easing near slot anchors. Different fonts dissolve while numeric settings interpolate. No timer-based smoothing, so scrubbing/seeking is deterministic.
- Weighted swipe pushes both fully rendered looks horizontally using a weighted ease-in/out. CRT channel crossfades the two looks underneath a detuned channel: faint snow over the whole frame and fully opaque static only in glitched horizontal bars (uneven bands, some partial width), all fading to zero at the endpoints and seeded from timeline time. Transition effects still run between identical looks.
- `LookParams` carries an immutable bank and position. Preview and offline export share the same resolver/compositor; the processor captures automation every offline audio block even without an editor. Only active neighbours are rendered (one scene for ordinary Blend, two for swipe/CRT/font dissolve), never every slot.
- **Content history storage:** `contentHistory` maps revision → `ContentSnapshot { lyrics, blend, customFontPath }`, holding references to immutable trees (`LyricManager::state` is always replaced, never mutated in place; `blendBankState` is the serialised published bank). `getStateInformation` writes `ContentHistory/Pool` (each distinct tree once, tagged `pool_id`) and `Content` entries with `revision`, `custom_font_path`, `lyrics_ref`, `blend_ref`. Legacy entries with inline `LyricManager`/`PresetBlend` children still load.
- `PresetBlend` state is embedded in the project and content journal, independent of files on disk. Slot edits report content gestures; undo/redo recalls bank configuration without changing numeric parameter undo or script grouping. Blend itself uses a standard SliderAttachment. A new project starts with two snapshots (`PresetBlendBank` default). Legacy state restores its Live look slots and Blend=0.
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
- Toolbar: branding, **Project**, **Looks** and **Export video** (undo is the DAW's)
- The snapshot strip (Blend slider, snapshots with their lane colours, transition nodes) sits below the toolbar. Right-click a snapshot for Duplicate, Vary a little, factory/your looks, remove. Cmd-click toggles snapshots into a selection (seeded with the entered one), Shift-click selects a run; right-clicking a selected snapshot opens the selection menu: vary each, conform all to a look, remove them (`removeSnapshots`, one undo step, the last snapshot stays). A plain click clears the selection. `PresetBlendBar::snapshotClicked` handles every click. Hovering a node loops that transition in the preview
- At widths of 1100px and above: script rail, central preview in the project's frame shape, right rail; narrower windows combine Script/Design into one tabbed rail. The right rail shows the look stack or the Quick start
- Preview header: LOAD (share of wall time the preview spent rendering, from `LyricPreview::getBusyMs`, over >= 250 ms windows, smoothed; unchanged frames are skipped so a paused idle preview reads near zero; click opens the heaviest part), the frame menu (16:9, 9:16, 1:1, 4:5, safe areas; stored as `frame_format`/`safe_areas` state properties), Preview quality with **Auto** (off by default, `auto_quality` state property; drafts at 30% while the look changes or the playhead scrubs), Focus. The title names previews ("trying a look", "1 | 3", "transition 2 > 3")
- Timeline: section band, cues (right-click opens the line menu; drag the middle to move a cue: later keeps its length, earlier keeps its end on the next line's start; drag an edge to change its start or end), drop markers on the ruler (right-click to add/change/delete, drag to move), and, **in the apps only**, the Blend lane (one row per snapshot; click to add points that snap to snapshots, Alt for any value, drag, double-click to delete; diamonds mark snapshot changes: hover previews, click picks the transition). A plugin in a DAW has no Blend lane: Blend is the DAW's automation (`TimelineComponent::showsBlendLane` needs `AppMode::isStandalone()`; `LyricManager::isFollowingBlendLane()` is the same test; old projects' stored lane points are ignored there). "Make a snapshot for each section" builds snapshots from section kinds (Verse 1/2 share "Verse") and, in the apps, writes the lane
- Empty projects show a first-use preview (Newcomer Demo, Add lyrics). This UI is never rendered into video. Nothing opens by itself
- **Export panel:** Arm/Bounce/Deliver steps, settings (sizes follow the frame), and "Before you bounce" (timed and readable lines, frame, lyric end, render estimate from the preview's stage timings, Blend source). A finished video can be played or shown in Finder
- First-use tips (`LookAdvice::firstUseTips`) appear once per project in the help strip when a combination first happens (e.g. Cut-Paper + glow)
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
- The processor's look layer holds one atomic per look control; host parameter changes are copied into it, entering a snapshot reloads it silently (`loadLayer`). `getRawLook` reads it; `getCurrentLook` adds the bank and the effective Blend (the Blend lane when followed).
- The editor's timer calls `updateLook()`, which applies preview-only overrides (transition loop, solo) before `LyricPreview::setParams`.

### Recording Mode
- Start timing arms Down Arrow (there is no Tap button, metronome or count-in). Delete/Backspace clears the selected line's timing
- **Clear timing** (timeline header) removes every line's timing after a confirmation (host undo restores it). There are no other timing tools.
- Armed timing has a subtle red breathing outline around the timeline card; it disarms on the first observed playback stop

---

## LyricLineEditor — Per-Line Editor

- `juce::Viewport` containing a `listContent` component; each 38px row has a number selector, timed-state dot, editable text, a status icon and a delete control. Wider rails show timestamps
- Sections: a heading above the first line of each section and a coloured bar on its rows (`LyricTheme::sectionColour`). Row positions come from `rowTops` (headings add space)
- Right-click a line (text or number): Section starts here (Intro, Verse n, Pre-chorus, Chorus, Bridge, Outro, custom, none; suggest from repeats via `suggestSections`; clear all), Mark a word (emphasise / hold / hide), Split line (evenly via `balancedSplit`, or after any word), Clear this line's timing
- Lines that are too long or too fast to read (`isHardToRead`: over 20 characters a second or 48 characters) show a "!" that splits the line in one click; a marked line shows an accent dot. Tooltips list the section, reading speed and marks
- Keys: Down/Up/Return move between rows; the "+" row accepts a line or a pasted verse; `commitPendingText()` flushes edits on focus loss
- Shared `LyricTextEditor` supports macOS Cmd-Backspace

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

See "The look stack (Design)" above. Values use percentages, degrees, x, EV, seconds, px, Hz or LUFS (`formatControlValue` in LookControls.h, also used for history labels); hue sliders show a spectrum; double-click restores defaults. `NonScrollSlider` forwards wheel gestures to the viewport. The typeface row (`font_choice`, 0-6) never opens a chooser on restore; Choose font file loads a custom font (`custom_font_path`).

---

## PresetManager

- Factory looks (Lyric Video Maker, October 2026): **Tuff** and **Night Signal**, written in `lyricBuiltInPresets`, then the files of `FactoryLooks/LyricVideoMaker/` in name order: CRT 1, Driven Sound, Falling Paper, Future Caligraphy, Ransom CRT, Simple Impact, TV City, Watercolor 1, Watercolor Garden (the user's own looks; the earlier written ones, Classic CRT to Clean Overlay, were removed). `LyricVSTLibraryChecks` checks the list. Audio Playground's are written in `audioLabBuiltInPresets`. A look file in the user's Presets folder identical to the factory look of its name (one of theirs that became a factory look) is not listed twice; one that differs is renamed "name (2)" as before.
- User presets are stored in `~/Library/Hainstorm/<product>/Presets/` as XML with one attribute per look control
- A look's name is its file's name: `PresetManager::legalName` (no path separators, nothing Windows refuses, no dots or spaces at the ends, no device names; `#`, `,` and the like stay). The name inside a look file is only a name: `userFiles` remembers the file each look was read from or saved to, and deleting or replacing a look touches that file only. Of two files with the same look name, the one named after the look keeps it and the other goes by its file's name.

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

## Input that is not trusted

Projects, DAW sessions, look files and preset banks come from other people, and hosts hand over whatever they have. What the code does about it (checked by `checkHostileInput` in CreativeEffectsChecks, the last block of LibraryChecks, AudioAnalyzerChecks, `LyricVSTRenderFuzz` and the project fuzz):

- **Numbers that are not numbers.** `FrameRenderer::render` replaces NaN, infinite and absurd (beyond 1e9) times, levels and beats before anything is drawn (`usable`); a saved parameter whose value is not a number (`nan`, `inf`) is restored at its default (`restoreParameterTree`: JUCE would have set the parameter to NaN, shown it to the host, written it back on the next save and rounded Blend and the content revisions from it; found by the project fuzz), and so is a template's Blend that is not a number (`applyTemplateBank`; clamping keeps a NaN); `getRawLook` / `readHostLook` give a NaN parameter its default; `FloatRgb::tapAt` and the blur's taps sample nothing at a NaN position (as an index it would be anywhere in memory on Intel); `AudioAnalyzer` and `AudioVisualFeed` take NaN / infinite samples as silence (one would otherwise stay in the smoothed levels and the loudness filters for good); `LyricManager::syncFromState` reads script times, drops and Blend keys as numbers or not at all, and brings a time beyond any song (`-1e9`, `1e308`) within 0 to 1,000,000 seconds (a negative line time is untimed): the timeline draws at those times, and a Blend key at -1e9 s overflowed JUCE's integer rectangles (found by the project fuzz under UBSan); `ColourLut` refuses a table or domain with a value that is not a number, and `apply` clamps without `(int)NaN`.
- **Paths in a project.** `custom_font_path` and `lut_path` are opened when a project loads: the font and the LUT are only read if the file has the size of one (256 MB at most), and the font only used if all of it was read. Still true: a project can name any file, including one on a network share (on Windows a `\\server\share` path makes the PC contact that server, as with any document that stores paths).
- **Preset banks and look files.** At most 64 MB of a bank is unpacked (`maximumBankBytes`; a few kilobytes of gzip can hold gigabytes), and a look file over 4 MB is not read. A bank carries looks only, so no path of this computer (templates, which held a song and a font path, are left out of old banks). An imported look's name is made a legal file name, so it stays in the Presets folder.
- **Look names** never leave the Presets folder (see PresetManager).
- **Project save** replaces the file in one step (`File::replaceFileIn`), never deleting the saved project first.
- **Render workers.** `RowThreadPool::User` (a member of every processor, declared first so it goes last) stops and joins the workers when the last plug-in instance goes; they start again on the next render. Joining them from the static destructor instead would hang a Windows host that unloads the plug-in (threads cannot finish while the loader's lock is held). On Windows the VST3 has been loaded by a small JUCE host (not a DAW yet): audio through it, state out and in, the editor opened, then closed and unloaded with the host carrying on, and the host ended at once with the plug-in still loaded.
- **The GPU encoder probe** (`hardwareProbe` in VideoExporter.cpp, started when the editor's export page is made; it only has work on Windows, where there are candidates) is a `std::async` task held in a static, and on Windows that static is never destroyed. Destroying it waits for the task, and when a process exits Windows stops every other thread before a DLL's statics are destroyed: a host that exited while the probe was still trying the GPU encoders never exited (seen with the plug-in in a host and an ffmpeg that took seconds, as a cold start or a stalled driver does; even after the plug-in had been closed and "unloaded", since MSVC's runtime keeps a DLL loaded until its tasks have returned, which is also why not waiting is safe).
- **Damaged projects.** `AppProject` refuses a project whose plug-in state cannot be read back as the plug-in's XML ("is damaged"): the plug-in ignores state it cannot read, so such a project used to open as an empty one, and saving it then wrote the empty project over it. **`LyricVSTProjectFuzz` / `AudioLabProjectFuzz [iterations] [seed] [project]`** (CTest: 30 each) saves a full project (the demo's snapshots, a timed script, a Blend lane, a song; or the project given), then loads it again, and imports its snapshots into another project as a DAW's plug-in does, with random damage: attributes set to NaN, infinities, huge or negative numbers, junk, 70,000-character strings and paths to anything (`/dev/zero`, a folder, a junk WAV, `../` paths); elements removed, repeated up to 400 times, renamed or moved; bytes flipped or cut; the session's song, tempo and position. Each loaded project plays, renders frames, paints its editor (every third) and must save and load again to the same state. About 2,900 damaged projects (the demo and two real projects), 1,850 of them under ASan and UBSan and 40 under TSan, found no crash, memory error or race; they found a NaN parameter being loaded, a Blend key far outside the song overflowing the timeline's drawing, and unreadable project data opening as an empty project (all fixed, above). Each loaded project's parameters must all be numbers. Not compared: the undo history's copy of the current revision, which a load rebuilds from the project as it is then (the entered snapshot and transitions, which undo never takes from it), so it can differ from the copy saved; harmless, as undo keeps the current entered snapshot and transitions. `PROJECT_FUZZ_VERBOSE=1` prints each damage.
- **`LyricVSTRenderFuzz [frames] [seed] [only frame]`** renders random looks (every control at its ends, defaults and between, menus at fractional values), snapshot banks and transitions, frame sizes from 1x1 up, scripts, audio and non-number host values. The CTest run is 120 frames; for a review, build the tests with `-fsanitize=address,undefined,float-cast-overflow` in `CMAKE_CXX_FLAGS` (and the linker flags) and run a few thousand (`RENDER_FUZZ_VERBOSE=1` names each frame).

Known and left: `VideoExporter::bindAudioWithFfmpeg` (both systems) reads ffmpeg's progress with `juce::ChildProcess::readProcessOutput`, which waits for a full buffer or the program's end, so while the audio is attached the progress does not move and a cancel waits for ffmpeg to finish; on Windows the two ffmpeg runs made with `juce::ChildProcess` (`-encoders`, and attaching the audio) still inherit the host's inheritable handles for the seconds they run (`EncoderProcess`, which runs for the whole render, does not: see "How the video is written"); `AudioAnalyzer::smooth` runs once per block with per-sample coefficients, so the reactive levels are hardly smoothed and depend a little on the block size (the looks are tuned to it as it is).

---

## Known Issues

1. **Host offline flag dependency:** Automatic start depends on the DAW reporting its bounce as non-realtime through VST3/AU. Supported hosts should do this, but a compatibility fallback may be needed for a host that does not.

2. **Static font globals (resolved):** custom fonts are now per processor (`CustomFontState` in `LookParams::customFont`); no font state is shared between plugin instances.

---

## UI Verification Targets

Configure with `LYRICVST_BUILD_TESTS=ON` and `LYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF` for local checks without installing a plugin.

- `LyricVSTPluginStress <plugin.vst3> [rounds] [seed]` is a small host with its own JUCE that loads a built VST3 from its file, as a DAW does, and works it: one to three instances at 22.05 to 192 kHz, blocks of every size up to 1 to 4096 samples (and empty ones), music, silence, full scale, denormals, NaN and infinity, random automation from the audio thread, offline passes with a moving transport, state saved and restored and junk state while audio runs, the editor opened, resized and closed while audio runs, release and prepare cycles. It checks the sound passes through untouched and never turns NaN, state round trips exactly, and counts blocks that take more than half their real-time length. Built with the sanitizers (both the host and the plug-in), it found nothing in October 2026.
- `LyricVSTProjectExport <project> <output video> [width] [height] [fps] [bitrate Mbps]` (with `PROJECT_EXPORT_SONG=<file>`, that song instead of the project's, also for a project whose song is missing) exports a saved project as the app does (its song through the plug-in, offline), without a window, printing the progress and the exporter's error: for reproducing a failed export.
- `LyricVSTLookFilm <look.xml> <output directory> [text] [seconds] [fps] [font] [width] [height]` renders one cue's arrival in a saved look, frame by frame (PNGs, with the demo music and a previous cue): for timing problems a still cannot show, such as Watercolor's soak.
- `LyricVSTEditorSnapshot <output.png> [width] [height] [scenario]` renders the actual JUCE editor with seeded lyric cues. Scenarios include `editor`, `empty`, `stack` (look stack), any page name (`design`, `palette`, `light`, `crt`, `beat`, ...), `looks` (the library window), `script-tools`, `arrangement`, `blend`, `blend-transition`, `vertical`, `vertical-export`, `focus`, `export`, `export-custom`, `export-armed`, `timing-armed`, `tour-N`, and factory looks by name (any case) or short name (`minimal` Simple Impact, `ink` Watercolor 1, `garden`, `paper` Falling Paper, `city`, `ransom`, `driven`) `SNAPSHOT_PROJECT=<project>` renders the app's editor on a saved project, `SNAPSHOT_SONG=<audio file>` on a new one with that song (both editions).
- `LyricVSTEditorInteractions` (also registered with CTest) checks non-animated progress painting and direct value updates, clean UI text/branding, export navigation, saved preview quality, legacy font automation mapping and silent restoration, multiline lyric paste, linked selection, responsive timeline fitting, Command-Backspace, outside-click commits and native focus release, timing glow/transport-stop disarming, and safe teardown with preset overlays. Native focus checks require a macOS desktop session and window-services access; the command-line test registers itself as a UI process
- `LyricVSTExporterSmoke` feeds synthetic stereo audio through an offline processor pass and verifies decoded video frames. Default checks grading/gradient/letterboxing; `--ink`, `--paper` and `--paper-dark` compare actual encoded cue frames with the shared renderer. `--blend`, `--blend-swipe`, and `--blend-crt` automate Blend per offline block and compare the later encoded frame with its captured recipe (not the arm-time or final value). Each removes its temporary output. `--rate` arms at 44.1 kHz and bounces at 48 kHz, and checks the audio's rate and length. All of them are registered with CTest
- `LyricVSTAudioAnalyzerChecks` checks calibrated band levels across 44.1/48/96 kHz, different block sizes, input levels, mono/stereo/antiphase audio, silence, and reset
- `LyricVSTCreativeEffectsChecks` covers registry/defaults, automation ordering, new/legacy state, visible effects, caches/threads, palette inversion, material blend colour consistency, watercolor spread over time, cut-paper pose hold/arrivals/audio, and low-quality geometry stability. Optional directory argument writes visual review PNGs
- `LyricVSTHostUndoChecks` simulates host parameter callbacks and checks saved text vs live typing, single-gesture word split, punctuation/whitespace handling, exact timing restore, redo branches, project/legacy persistence, immediate edit-after-undo, custom font selection, slider gestures, preset callbacks and visible row refresh. It does not require or claim validation in a particular DAW.
- `LyricVSTPresetBlendChecks` covers continuous host gestures/automation, stable index 77, default slots, interpolation/hue wrap, immutable export snapshots, bank undo/redo, project and legacy restore, deterministic transitions/exact endpoints, identical-look CRT static, additional slot dots, the sixth-slot warning, safety limit, and compact layout. Optional directory argument writes transition review PNGs. The complete CTest suite now has 13 tests (`LyricVSTLibraryChecks` covers factory looks, look files, banks, the demo and the tour).
- Additional snapshot scenarios: `grade`, `prism`, `atmosphere`, `afterhours`, `neon`, `silver`, `golden`, `ink`, `palette`, `paper`, `blend`, `blend-warning`, `blend-entered`. Interaction tests check all eleven narrow inspector layouts and value-unit round trips
