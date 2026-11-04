# Timing Lab

The third app of the suite (after Lyric Video Maker and Audio Playground):
an app only (no VST3 or AU), on the Mac and on Windows, for music videos and
video projects. It began as a copy of Lyric Video Maker and keeps its
engine, its lyrics and its timing (tap Down Arrow while the song plays), and
adds video: a media script whose clips are timed the same way,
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

1. **Bring in the clips and the song.** Drop video files on the media
   script's slots (or anywhere on the window, or Import): they go straight
   into the script, in order. The song goes on the audio track.
2. **Put the clips in order.** The media script is a list of order slots:
   drop files onto a slot (they go in before it), click the empty slot to
   pick files, drag slots to reorder. **Subdivide Clips** cuts a clip into pieces of a set length, or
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
│ ▮▮▮▮ TL  Project ▾  [+ Import] [Looks] [∪]  Preview quality ━● 50% [Auto] [Export]  │
├ Scripts ───────────────┬ Stage ───────────────────────┬ Clip Effects  Transitions ‖ │
│ Lyric script  Media script 3/7  Video 1 ▾       │       │   Project Design  Masking   │
│                        │       ┌──────────────┐       │ the tab on show:            │
│                        │       │   PREVIEW    │       │  the selected clips' look   │
│                        │       └──────────────┘       │  (placement, playback,      │
│ [● Start timing] [Subdivide clips]              │       │  quick macros, Looks,       │
│ Down Arrow starts: beach                        │       │  the look stack), or the    │
│  1 ▣ beach   0:00.0                             │       │  transitions, or Project    │
│  2 ▣ street  next                               │       │  Design, or Masking         │
│  + drop the next clip                           │       │                             │
│                        │ [▶ Play] 0:14 / 3:19 BPM ♪ ━  ⤢ │                             │
├ Timeline  [+ Video layer] [+ Text layer]                       −  Fit  +             │
│ LAYERS     0:00   0:05   0:10 ...  (bars 1 2 3 below them; drops on the ruler)       │
│ T  Lyrics    ▭▭▭▭ ▭▭▭ ▭▭▭▭                                                         │
│ S  Subject   ▭▭▭▭▭▭▭▭                                                              │
│ V  Video 1   ▭▭▭▭◆▭▭▭▭▭◆▭▭▭      (◆ a transition)                                  │
│ ♪  Song      the waveform                                                          │
├ Status bar: help and notices            LOW MID HIGH   LOAD 12%   About ───────────┤
```

- **Left is the order of work:** the scripts, each a whole column tall. There
  is no media pool: every import goes straight into the media script shown
  (a missing file is found again from its slot's right-click menu, and a
  file leaves the project with its last clip).
- **The script panel** shows one script at a time: the tabs at its top
  switch between the **Lyric script** and the **Media script** (each with how
  much of it is timed), and the menu beside them picks the layer the script
  is for (a project can have several text and video layers), or makes a new
  one. Start timing times the script on show.
- **The right column** holds two windows as one strip of tabs: the **Clip**
  window (**Clip Effects** and **Transitions**) and, after a wider gap, the
  **Project** window (**Project Design** and **Masking**). Selecting a clip
  on the timeline or in a script shows it in Clip Effects; clicking a
  transition on the timeline opens Transitions; Masking draws on the stage.
- **The quick macros** (Energy, Grit, Chaos) are clip settings in Timing
  Lab, so they are in Clip Effects rather than in the app bar.
- **Keys:** Space plays (with nothing to play, it asks for a song), Home
  goes to the start, Left and Right step a frame (Shift: ten), Down Arrow
  times while timing is armed, Delete removes the selected clips (while
  timing: clears their timing), Command-F searches the effects, Command-I
  imports media, Command-X/C/V/D cut, copy, paste and duplicate clips,
  Command-U quantizes them to the beat, Escape leaves Focus. Clicked
  buttons do not keep the keys.
- **Moving clips between tracks:** drag a clip (or the selected clips) up
  or down onto another track of its kind (video onto video, lyrics onto
  text); it goes into that track's script in time order, its transitions
  stay behind (they belong to a track) and its masked subject goes with it.
- **Resizing the panels:** drag the edges between them (the timeline's top,
  the scripts' right edge, the right column's left edge); double-click an
  edge for its usual size. The sizes are kept for the next time.
- **Audio output** follows the system's (Audio Settings > Follow the system
  output, on by default): headphones plugged in, AirPods connected or
  another output chosen in the system's sound settings, the song moves to it
  while the app runs (checked a few times a second, as the Mac does not tell
  apps when the chosen output changes). Choosing a device in Audio Settings
  turns following off.

## Concepts

- **Media:** the video files the project's clips use (each one once, however
  many clips use it).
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
  Colour (the lyric's colour, brightness, opacity, keep readable),
  Visualizers, Light and Lens, and for video clips their placement (fit,
  scale, position, rotation), speed, in and out points and what happens at
  their end (hold the last frame, or loop). A video clip shows only the
  pages that do something to video. Lyric Video Maker's Medium stage
  (Watercolor, Cut-Paper Stage) is not there: those are transitions here.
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
  masked subjects too. Drag a transition's edge on the timeline to make it
  longer or shorter (a cut's grows both ways from its middle).
- **Watercolor and Cut paper on a masked subject** are Lyric Video Maker's
  lyric stages applied to the subject's silhouette (`SubjectStages.cpp`):
  the paint enters the subject at its own seep point and runs through it
  along the paper's fibres, a pale wet edge ahead of the colour and pigment
  crowding at the moving edge, with a bleed halo around it; or the subject
  is a card cut along its outline, flown in stop-motion from beyond the
  frame edge (scatter, tumble, its backing sheet below it) and laid flat.
  On whole clips they stay the frame-wide wash and torn pieces.
- **Masking:** a mask is a closed outline drawn on a video clip's frames, at
  keyframes; between keyframes its points move in straight lines. Feather,
  expand and invert. The subject (inside the outline) is lifted onto a
  subject layer above the clip's layer. On the preview: click around the
  subject to draw the outline (a click on the first point closes it), drag
  a point or the whole outline (a change between keys makes a key there),
  double-click an edge to add a point, Option-click (Alt-click) a point to
  remove it; the Masking tab steps between keys, adds and deletes them, and
  can show the subject alone.
- **The song's tempo** is found when a song is imported (in the
  background, `TempoDetection.cpp`): its BPM, and where bar 1's downbeat
  falls, so the beats line up with the song rather than with 0:00. The BPM
  field under the preview shows it (type another to change it), the
  timeline draws the beats (bar lines stronger, bar numbers on the ruler),
  and the beat effects count from bar 1. The song's right-click menu finds
  the tempo again, or puts bar 1 where it was clicked. A saved project
  keeps both, and is not analysed again when opened.
  How (`TempoDetection.cpp`, tuned on real songs with `TimingLabTempoProbe`):
  onset envelopes (spectral flux) at about 11 kHz; the strongest repeating
  periods (autocorrelation, preferring tempos near 120 BPM), of which the one
  whose bars come round best (a song repeats bar by bar), and between a tempo
  and its double the stronger; doubled only when the faster beats take turns
  between kick and snare (drum and bass), not for a slow groove's busy
  eighths; then to a hundredth from how the kick band repeats up to 32 bars
  ahead, and a whole BPM when that fits nearly as well (a song truly between
  two whole tempos keeps its own). Bar 1: each bar votes for its strongest
  kick and for the beat where its sound (its chords) changes most; the beat
  with the largest share of the votes and of the kicks' weight starts the
  bars. `TimingLabTempoProbe song.mp3 ...` prints what it finds (a file named
  `<bpm>_...` is checked against that tempo) and analyses each file again
  from a quarter and halfway in, to show it finds the same grid.
- **Quantize** (Edit > Quantize to the Beat, Cmd-U): the selected clips'
  starts (and their ends, where set) move to the nearest beat; with nothing
  selected, every clip of the script on show (time the lyrics by tapping,
  then quantize them all). One Undo puts them back.
- **Copy and paste** (Edit > Cut, Copy, Paste, Duplicate; Cmd-X, C, V, D;
  also on a clip's right-click menu). A pasted clip is a new clip, as in
  video editors: its own id and look, at the playhead, another reference to
  the same video file (a few numbers, never another copy of the media). No
  other clip's stored timing changes; a clip under a pasted one shows until
  it starts (overwrite). Pasted with the playhead on its original, a copy
  goes right after it, and the playhead moves to its end, so pasting again
  lays the next copy after it. Duplicate puts copies right after the
  selection. Click a track's name on the left and pastes go onto that track
  (its name says "Pastes here"; click it again, or Escape, for each clip's
  own track). The clipboard is the app's: clips paste into another project
  too (their video file comes with them). A video clip keeps the length it
  showed; a lyric line shows until the next, as lines do. The renderer pools
  its video readers by file, as editors pool decoders: clips of one file
  taking turns share a reader, and a second opens only when two show in
  one frame (a transition between them).
- **The magnet** (∪ in the app bar, on by default, saved with the project):
  moved clips, their edges, transitions' edges and drops snap to the beats
  (to whole bars when zoomed far out). The playhead, other clips' edges and
  drops nearby still take priority. Hold Alt (Option) to place one freely.
- **Audio tracks** (+ Audio layer, at the bottom by the song): the sound of
  video files, in their own orange (the song is blue). Right-click a video
  clip > **Use its audio**: its sound goes onto the first audio track (one
  is made if there is none), at the same moment, from the same point of the
  file, at the same speed and as long as the clip shows, **linked** to it:
  the two select together and move together (either one dragged, or
  quantized), shown "(linked)". Right-click either > Unlink to move them on
  their own; Link again keeps where each is now and moves them together
  from there (it never snaps the audio back). Copied together, the copies
  are linked to each other. Audio clips move, trim, copy, paste and
  quantize as other clips do, between audio tracks too. Each has a volume
  line: drag it up or down (0 to 200%, it catches at 100%; Shift for fine
  steps), or right-click for set volumes; a track's eye mutes it and its
  opacity is its volume. A file's sound is extracted once in the background
  (AVFoundation on the Mac, Media Foundation on Windows) into a WAV in the
  app's cache folder (`ClipAudio.cpp`), and mixed with the song as it plays
  and into the export, past the song's end and without a song too.
- **Without a song** the timeline still plays (a silent clock) and exports
  (a silent video), to the end of the last clip. With a song shorter than
  the clips, both go on past its end.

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

## Building it

- `./build-mac.sh` and `build-windows.ps1` build it after Lyric Video Maker
  and Audio Playground, on a step of its own (a problem there never stops
  them): `dist/mac/Timing Lab.app`, `dist\windows\Timing Lab\Timing Lab.exe`.
- Its installers have scripts of their own (the other two's are unchanged):
  `installer/mac/build-timinglab-installer.sh` (`TimingLab-<version>-mac.pkg`,
  `--sign`, `--notarize`) and `installer\windows\build-timinglab-installer.ps1`
  (`TimingLab-<version>-windows-setup.exe`, `-Sign`; `timinglab.nsi`, with
  `Timing Lab.ico` made from the app's icon by JUCE's juceaide).
- Checks: `TimingLabChecks` (in ctest with `-DLYRICVST_BUILD_TESTS=ON` and
  `-DLYRICVST_BUILD_TIMINGLAB=ON`): the project model, rendering, video
  files and the window (imports into slots, timing taps on both scripts,
  clip-only edits, transitions and media dropped on the timeline, masking,
  undo, the export page). With `REVIEW_DIR` set it saves pictures of the
  window. `TimingLabEditorSnapshot` draws the window to a PNG (see the top
  of `TimingLab/Tests/EditorSnapshot.cpp`).

## Status

Built in phases (see the git log):

1. The app itself: a copy of Lyric Video Maker with its own identity
   (name, bundle, project files `.timinglab`, library folder, icon).
2. Video files: the readers (the media pool it began with was removed later).
3. The project: layers, clips, transitions, masks and Project Design,
   saved in `.timinglab`, with undo.
4. Rendering: video clips and their effects, layers, the project pass,
   transitions (with Watercolor and Cut paper), masks.
5. The window: the two scripts and timing, Subdivide Clips,
   the layered timeline, the right column (Clip Effects, Transitions,
   Project Design, Masking), the stage, the Looks library, the export page.
6. Export without a song, the installers and the build scripts.

Still to do or to know:

- The Windows video decoder has not been compiled (it was written on the
  Mac): the first Windows build may need small fixes there.
- A clip's sound plays only through an audio track (Use its audio); the
  Windows extraction (Media Foundation) has not been tried on .mov files.
- The app's icon is a placeholder (`TimingLab/Resources/make-icon.swift`).
