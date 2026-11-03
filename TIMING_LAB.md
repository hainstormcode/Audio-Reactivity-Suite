# Timing Lab

The third app of the suite (after Lyric Video Maker and Audio Playground):
an app only (no VST3 or AU), on the Mac and on Windows, for music videos and
video projects. It began as a copy of Lyric Video Maker and keeps its
engine, its lyrics and its timing (tap Down Arrow while the song plays), and
adds video: a media pool, a media script whose clips are timed the same way,
layers of video and text, effects per clip, transitions placed on the
timeline, and masks that lift a subject onto a layer of its own.

## Where the code is

Everything is in `TimingLab/`: its own copy of the sources
(`TimingLab/Source`, started from `Source/` in November 2026), its tests
(`TimingLab/Tests`), its factory looks and its CMake file. Lyric Video
Maker and Audio Playground do not build any of it, and nothing in `Source/`
was changed for it: the two products are exactly as they were. The price is
that a later fix in `Source/` does not reach Timing Lab by itself; it has to
be copied across (most of the engine files are still the same as their
originals, so `diff -r Source TimingLab/Source` shows what differs).

CMake builds it with `-DLYRICVST_BUILD_TIMINGLAB=ON` (off by default, so
the other products' builds stay as they were), as `TimingLab_Standalone`:
`Timing Lab.app` on the Mac, `Timing Lab.exe` on Windows.

## The workflow

1. **Bring in the media and the song.** Drop video files on the media pool
   (or Import media), and the song on the audio track.
2. **Put the clips in order.** The media script is a list of order slots:
   drag clips from the pool into the slots (or click an empty slot and pick
   a file). **Subdivide Clips** cuts a clip into pieces of a set length, or
   finds its hard cuts (Auto) and makes a slot of each shot.
3. **Write the lyrics** in the lyric script, as in Lyric Video Maker.
4. **Time them.** Start timing, play, and tap Down Arrow: each tap starts
   the next slot of the script on show (the next clip, or the next line).
5. **Arrange.** On the timeline, layers stack video and text; drag clip
   edges to refine, add layers, drag transitions onto the meeting points of
   clips.
6. **Style.** Select clips (or lyric chunks): Clip Effects and Looks apply
   to them alone. Project Design sets what is the same for the whole video
   (the scene and frame, movement, the background colour).
7. **Mask.** On a video clip, draw the subject's outline at a few moments
   (Masking): the subject goes onto a new layer above the clip, so text can
   sit between the subject and the background.
8. **Export.**

## The window

```
┌ App bar ───────────────────────────────────────────────────────────────────────────┐
│ ▮▮▮▮ TL  Project ▾  Import media      Preview quality ━● [Auto]      [Export video] │
├ Media ──────────────────┬ Stage ──────────────────────────────┬ Inspector ───────────┤
│ MEDIA POOL         [+]  │                                     │ [  Clip  | Project  ] │
│ ▣ ▣ ▣ ▣ (thumbnails)    │          ┌──────────────┐           │ [Effects|Transitions] │
├ Script ─────────────────┤          │   PREVIEW    │           │  look stack, pages    │
│[Lyric script|Media script]         └──────────────┘           │  or transitions       │
│ Layer: Video 1 ▾        │ ▶ 0:14 / 3:19 ━━        16:9  ⤢     │  or Project Design    │
│ [● Start timing][Subdivide Clips]                             │  or Masking           │
│  1 ▣ beach.mov 0:00-4.2 │                                     │                       │
│  2 + drop a clip        │                                     │                       │
├ Timeline ──────────────────────────────────────────────────────────────────────────┤
│ [+ Layer ▾]  BPM [ ]                                   Clear timing    −  Fit  +   │
│ T  Lyrics    ▭▭▭▭ ▭▭▭ ▭▭▭▭                                                         │
│ S  Subject   ▭▭▭▭▭▭▭▭                                                              │
│ V  Video 1   ▭▭▭▭◆▭▭▭▭▭◆▭▭▭                                                        │
│ ♪  the song                                                                        │
├ Status bar ────────────────────────────────────────────────────────────────────────┤
```

- **Left, top to bottom, is the order of work:** what you have (the media
  pool), how it is ordered (the script), then the stage and the timeline.
  The pool sits right above the media script, so a clip is dragged a short
  way into its slot.
- **The script panel** shows one script at a time: the tabs above it switch
  between the **Lyric script** and the **Media script**, and the layer menu
  under them picks which layer's script it is (a project can have several
  text and video layers). Start timing times the script on show.
- **The inspector (right)** has two windows: **Clip** (its tabs: **Clip
  Effects** and **Transitions**) and **Project** (its tabs: **Project
  Design** and **Masking**). Selecting a clip on the timeline or in a script
  shows its Clip Effects; Masking draws on the stage.
- **The quick macros** (Energy, Grit, Chaos) are clip settings in Timing
  Lab, so they are at the top of Clip Effects rather than in the app bar.

## Concepts

- **Media pool:** the video files of the project (shown with a thumbnail,
  length and size). A file can be used by any number of clips.
- **Layers:** video layers and text layers, stacked: a layer covers the ones
  below it. A **subject layer** is a video layer made by Masking: its clips
  are the masked subjects of the clips of the layer below it, and follow
  their timing.
- **Clips:** a video clip is a stretch of a media file (its in and out
  points); a lyric chunk is a line of a text layer's lyric script. Each clip
  has its own look (Clip Effects) and its own place in time: it starts where
  it was timed and lasts until the next clip of its layer starts (or until
  its end is dragged).
- **Clip Effects** are the look stack of Lyric Video Maker without the parts
  that belong to the whole video. Per clip: Quick, Words (lyric chunks),
  Colour (the lyric's colour, brightness, opacity, keep readable), Medium,
  Visualizers, Light and Lens, and for video clips their placement (fit,
  scale, position, rotation), speed and what happens at their end.
- **Project Design:** Scene & frame (backdrop, camera, frame, grade),
  Movement (audio response, beat choreography, repetition) and the
  background colour (and transparency), once for the whole video.
- **Looks** apply to the selected clips (their clip settings only); saving a
  look saves the selected clip's look with the project's design.
- **Transitions** replace Blend: dissolve, weighted swipe, CRT channel, tape
  tear, and the two stage effects as transitions, **Watercolor** (the next
  clip soaks in like wet paint) and **Cut paper** (it arrives as torn paper
  pieces): dragged from the Transitions tab onto the meeting point of two
  touching clips (or lyric chunks), or onto the start or end of a clip to
  bring it in from nothing or take it out. They work on any layer, and on
  masked subjects too.
- **Masking:** a mask is a closed outline drawn on a video clip's frames, at
  keyframes; between keyframes its points move in straight lines. Feather,
  expand and invert. The subject (inside the outline) is lifted onto a
  subject layer above the clip's layer.

## How a frame is made

1. The background colour (Project Design) and the backdrop gradient.
2. Each layer from the bottom up: its clip at that moment (two, during a
   transition) is rendered and laid over what is below:
   - a video clip: the decoded frame, placed in the frame, through its Clip
     Effects (light, lens, visualizers);
   - a lyric chunk: Lyric Video Maker's renderer with the chunk's look, its
     background keyed out;
   - a subject clip: the source clip's frame through its mask, then its own
     Clip Effects.
3. Scene & frame over the whole picture: camera, light leak, scene tint,
   vignette, letterbox, grade and LUT.

Movement (audio response, beat pulses, drops, repetition) is applied to each
clip's look as it renders, so a beat pulse on glow pulses every clip.

## Video files

Decoded with each system's own decoder (no FFmpeg decoder ships with the
products): AVFoundation on the Mac (`TimingLab/Source/VideoDecoderMac.mm`),
Media Foundation on Windows (`TimingLab/Source/VideoDecoderWindows.cpp`),
under `VideoReader` (the frame on show at a moment, upright, at a size),
`MediaService` (facts and thumbnails for the window, on a thread of its own)
and `CutDetection` (Subdivide Clips > Auto). The Windows decoder has not been
compiled yet (it was written on the Mac): build it on Windows and run
`TimingLabChecks`, which makes its test videos with the ffmpeg on the PATH.
MP4, MOV and M4V with H.264, HEVC or ProRes on the Mac; MP4, MOV, M4V and
WMV with H.264 or HEVC on Windows (HEVC needs Microsoft's extension). Rotated
phone videos are turned upright. A clip's own sound is not used: the song is
the soundtrack.

## Status

Built in phases (see the git log):

1. The app itself: a copy of Lyric Video Maker with its own identity
   (name, bundle, project files `.timinglab`, library folder, icon).
2. Video files: the readers, the media pool.
3. The project: layers, clips, transitions, masks and Project Design,
   saved in `.timinglab`, with undo.
4. Rendering: video clips and their effects, layers, the project pass,
   transitions (with Watercolor and Cut paper), masks.
5. The window: the media pool, the two scripts and timing, Subdivide Clips,
   the layered timeline, the inspector (Clip Effects, Transitions, Project
   Design, Masking), the stage.
6. Export, the installers and the build scripts.
