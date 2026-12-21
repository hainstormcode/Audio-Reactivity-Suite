# Timing Lab

The third app of the suite (after Lyric Video Maker and Audio Playground):
an app only (no VST3 or AU), on the Mac and on Windows, for music videos and
video projects. It began as a copy of Lyric Video Maker and keeps its
engine, its lyrics and its timing (tap Down Arrow while the song plays), and
adds video: a media script whose clips are timed the same way,
layers of video and text, effects per clip, transitions placed on the
timeline, and masking brush cut-outs: a clip's subject cut out and tracked
through its frames, as a clip of its own.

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
3. **Write the lyrics** in the lyric script, as in Lyric Video Maker
   (Enter makes the line, and typing carries on in the next box). A
   layer's first line starts with the factory look Tuff; each new line
   after it takes the look of the line before.
4. **Time them.** Start timing, play, and tap Down Arrow: each tap starts
   the next slot of the script on show (the next clip, or the next line).
5. **Arrange.** On the timeline, layers stack video and text; drag clip
   edges to refine, add layers, drag transitions onto the meeting points of
   clips.
6. **Style.** Select clips (or lyric chunks): Clip Effects and Looks apply
   to them alone. Project Design sets what is the same for the whole video
   (the scene and frame, movement, the background color).
7. **Cut out.** Right-click a video clip > Cut out its subject (Masking):
   a copy of it goes on a video track above, showing only the subject you
   paint roughly on the preview, tracked through the clip, so text can sit
   between the subject and the background.
8. **Export.**

## Quick start

The guided first run (`TimingLab/Source/QuickStart.h`, set up in
`TimingEditor::setUpQuickStart`), the workflow above as eight steps. It
takes the right column's place (the tab strip stays above it: clicking a
tab closes it and shows that tab). Each step has a button that does it, or
takes you to where it is done, and ticks itself off when the project shows
it done; the first step not done is highlighted. An optional step not done
is passed over (counted as done) once a step after it is done.

| Step | Its button | Done when |
|---|---|---|
| 1. Bring in your clips | Import clips (the Import dialog) | a video clip is in a media script |
| 2. Cut them into pieces (optional) | Subdivide clips: the media script, every clip selected (unless some are), Subdivide Clips' call-out (pieces of a set length, or Auto: the hard cuts). Each piece is then timed on its own, which is what makes step 4 cut on the beat | a video clip plays a piece of its file (or the song is in: short shots need no cutting) |
| 3. Add the song | Choose a song | the song is loaded |
| 4. Time the clips | Time the clips: the media script, timing armed | every video clip is timed |
| 5. Add the words | Write lyrics (the lyric script, a new line), then Time the lyrics (timing armed); Edit > Generate Subtitles is the other way | every lyric line is timed |
| 6. Join clips with a transition | Show transitions: the quick start steps aside for the Transitions tab, and comes back by itself once a transition is placed | a transition is on the timeline |
| 7. Give a clip a look | Browse looks (the first clip is selected if none is) | a video clip has a look of its own (a look applied, or a Clip Effects change) |
| 8. Export the video | Export video | an export has finished |

- **Opening it:** Help > Quick Start, or Project > Quick start (which also
  closes it). The app opens it by itself once ever: the first time it starts
  on an empty project (kept in the app's layout settings, beside the panels'
  sizes).
- **It steps aside** for the move tool (the Position tab), Masking, the
  export page and Focus; Close, or a tab clicked, closes it.
- Cut-outs (Masking) are not a step: they are for later, once the video
  stands.

## The window

```
┌ App bar ───────────────────────────────────────────────────────────────────────────┐
│ ▮▮▮▮ TL  Project ▾  [+ Import] [Looks] [∪]  Preview quality ━● 50% [Auto] [Export]  │
├ Scripts ───────────────┬ Stage ───────────────────────┬ Clip Effects  Position     │
│ Lyric script  Media script 3/7  Video 1 ▾       │       │  Transitions ‖ Project     │
│                        │       ┌──────────────┐       │  Design  Masking            │
│                        │       │   PREVIEW    │       │ the tab on show:            │
│                        │       │✥             │       │  the selected clips' look   │
│                        │       └──────────────┘       │  (playback, Looks, the look │
│ [● Start timing] [Subdivide clips]              │       │  stack), or where they sit  │
│ Down Arrow starts: beach                        │       │  (Position), or the         │
│  1 ▣ beach   0:00.0                             │       │  transitions, or Project    │
│  2 ▣ street  next                               │       │  Design, or Masking         │
│  + drop the next clip                           │       │                             │
│                        │ [▶ Play] 0:14 / 3:19 BPM ♪ ━  ⤢ │                             │
├ Timeline   (right-click the layers' names to add layers)       −  Fit  +             │
│ LAYERS     0:00   0:05   0:10 ...  (bars 1 2 3 below them; drops on the ruler)       │
│ T  Lyrics    ▭▭▭▭ ▭▭▭ ▭▭▭▭                                                         │
│ V  Video 1 cut-out  ▭▭▭▭     (a cut-out: dashed, dimmed)                           │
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
  window (**Clip Effects**, **Position** and **Transitions**) and, after a
  wider gap, the **Project** window (**Project Design** and **Masking**).
  Where the strip is too narrow its titles get smaller and closer, then
  short (Effects, Design). Selecting a clip
  on the timeline or in a script shows it in Clip Effects; clicking a
  transition on the timeline opens Transitions; Masking draws on the stage.
- **No quick macros:** Lyric Video Maker's Energy, Grit and Chaos are not
  in Timing Lab (a look from its library that has them shows without them).
- **Sliders never take the scroll wheel** (or a trackpad's scroll):
  scrolling over one scrolls the panel it is in.
- **Layers** are added from the right-click menu of the layers' names (on
  a layer: above or below it; below them all: a video, text, visualizer or
  audio layer).
  Drag a name's top edge (as in DaVinci Resolve) to make its track taller or shorter
  (double-click the edge: its usual height). **S** solos a track: only the
  soloed tracks of its sort play (video and text: what shows; audio, with
  the song's own S: what sounds). Scrolling over the names scrolls the
  tracks, as over the lanes; Command-scroll zooms (down: out, up: in).
- **Selecting on the timeline:** click a clip (Command: add or take out,
  Shift: a range; Option-click selects it alone); a double-click does not
  move the playhead; drag over empty space (in the lanes or the song's) to draw a
  rectangle selecting the clips it touches (Shift or Command: added to the
  selection); a click on empty space selects nothing. Only the ruler at the
  top moves the playhead.
- **The transport** (under the preview, icons): rewind (a second back a
  click, on and on while held; Shift: to the start), a frame back,
  play / pause (with nothing to play: add a song), a frame on, fast forward
  (Shift: to the end).
- **Keys:** Space plays (with nothing to play, it asks for a song), Home
  goes to the start, Left and Right step a frame (Shift: ten; always,
  unless a text field is being typed in: sliders and dropdowns never take
  the arrow keys, and Up and Down do nothing else), Down Arrow
  times while timing is armed, Delete removes the selected keyframe or clips (while
  timing: clears their timing), Command-F searches the effects, Command-I
  imports media, Command-X/C/V/D cut, copy, paste and duplicate clips,
  Command-U quantizes them to the beat, Escape leaves Focus. Clicked
  buttons do not keep the keys.
- **Trimming:** a clip's start dragged earlier shows more of its file
  before it (the picture stays where it is in time; a subdivided piece
  reveals the end of the piece before it), and stops at the file's
  beginning; dragged later it hides the start. Its end shows more or less
  of what follows; dragged past the start of the clip after it, it runs
  over that clip, as video editors overwrite: that one's head is trimmed
  as far (its picture stays where it was in time), and a clip it covers
  whole is taken off the timeline when the drag ends (a script's clip
  stays in its script; Undo brings it back). Its start dragged earlier
  than the clip before it ends runs over that one likewise: it ends there
  (and one covered whole is taken off). Dragging back, before letting go,
  gives them back. **Command-drag** either edge to stretch the clip instead,
  as Ableton warps one: the same stretch of its file over a longer time
  (slower) or a shorter one (faster), its speed shown by the pointer. Linked
  clips trim and stretch with it. Sound at another speed keeps its pitch:
  it is stretched in time (WSOLA) once in the background and kept beside
  its extraction; until then it plays resampled.
- **Several clips selected** move together: dragging one moves every one
  chosen, on whatever track each is, by as much (linked clips follow); up
  or down, each moves by as many tracks, as long as every one lands on a
  track of its own kind.
- **Pasting clips copied from several tracks** keeps their tracks: with no
  track chosen they go back onto the tracks they came from, as they were,
  at the playhead (`TimingProject::pasteTargets`). With a track chosen
  (its name clicked), the topmost track copied from goes onto it, and each
  one below goes as far below it as it was (else onto the next track of
  its kind further down; one is made when there is none).
- **Moving clips between tracks:** drag a clip (or the selected clips) up
  or down onto another track of its kind (video onto video, lyrics onto
  text); it goes into that track's script in time order, its transitions
  stay behind (they belong to a track).
- **Resizing the panels:** drag the edges between them (the timeline's top,
  the scripts' right edge, the right column's left edge); double-click an
  edge for its usual size. The sizes are kept for the next time.
- **Audio output** follows the system's (Audio Settings > Follow the system
  output, on by default): headphones plugged in, AirPods connected or
  another output chosen in the system's sound settings, the song moves to it
  while the app runs (checked every 2 seconds, as the Mac does not tell
  apps when the chosen output changes). Choosing a device in Audio Settings
  turns following off.

## Concepts

- **Media:** the video files the project's clips use (each one once, however
  many clips use it).
- **Layers:** video layers, text layers and visualizer tracks, stacked: a
  layer covers the ones below it. Projects from before cut-outs had **subject layers**; they
  open as video tracks of cut-outs, each with its clip's media and timing.
- **Clips:** a video clip is a stretch of a media file (its in and out
  points); a lyric chunk is a line of a text layer's lyric script. Each clip
  has its own look (Clip Effects) and its own place in time: it starts where
  it was timed and lasts until the next clip of its layer starts (or until
  its end is dragged).
- **Copy settings / Paste settings** (a clip's right-click, or Edit >
  Copy Settings and Paste Settings, Command-Option-C and V): one clip's
  settings onto the selected clips, to make them alike
  (`TimingProject::pasteClipSettings`). Across kinds as far as they share
  them: Clip Effects' settings both kinds have (a video clip's glow onto
  words, words' colors onto a visualizer; a video clip's grade only onto
  what has a grade of its own), the typeface (words to words), Position
  and the flips (any picture), the fades (any clip, audio too), the key
  and the fit (video to video), the volume (audio to audio). Each comes
  with its keyframes (a setting pasted without keys loses the target's;
  the target's keys of what is not pasted stay). What the target is, its
  file, words and timing, stays; one Undo takes it back.
- **Sharpen** (Light, right after Blur, in all three apps): an unsharp
  mask of the whole picture after the blur (`RenderKit::sharpenImage`):
  each pixel pushed away from a blur of it, about a pixel wide at 1080,
  up to twice the detail it finds. Like Blur, it is a later Beat target
  and a version 2 parameter.
- **Blur** (Light, right after Glow and Bloom, in all three apps): a
  Gaussian blur of the whole picture, its sigma up to 2% of the frame's
  height (`RenderKit::gaussianBlur`), last in the look (LookRenderer, and
  ClipEffects for video). Words, visualizers and video clips each have it.
  It is listed last among Beat choreography's targets, so the targets
  saved in older looks keep pointing at the same controls; hosts see it
  as a parameter of a later version (2), so their automation of the
  others is kept.
- **Clip Effects** are the look stack of Lyric Video Maker without the parts
  that belong to the whole video. Per clip: Quick, Words (lyric chunks),
  Color (the lyric's color, brightness, opacity, keep readable), Light
  and Lens, and for video clips their speed, in and out points and what
  happens at their end (hold the last frame, or loop). A video clip has no
  lyric colors: in their place (listed under Color) it has a **Color
  grade** of its own, Project Design's grade page (exposure, tone, split
  toning, curves; not the LUT, which is the project's), applied to its
  picture as it is decoded, before the project's grade goes over the whole
  frame. Every picture but a lyric chunk's has one (`TimingLooks::hasOwnGrade`):
  video clips, cut-outs and pictures, and visualizer clips (theirs listed
  under Color beside the visualizers' own colors, applied to their drawn
  picture). One set of controls serves both: while the Clip window shows,
  a clip's grade controls edit the clip's grade; in Project Design, the
  project's. Lyric chunks' Color page has no "Colors from an image"
  in Timing Lab. Visualizers are not
  in a lyric chunk's or a video clip's Clip Effects: they are a visualizer
  track's (below; in projects from before visualizer tracks, a chunk's or
  a clip's visualizers no longer show).
- **Key** (the Masking tab, under its cut-outs, for the selected video
  clips and cut-outs):
  a color of the clip made see-through, as a green or blue screen is
  (`ChromaKey.h`). Key out a color turns it on; Color is the color
  keyed (its swatch: Green screen, Blue screen, Pick from the preview, or
  any color), and **Pick** is the eyedropper: the next click on the
  preview takes the color there off the selected clip as its file shows
  it (no key, no effects, nothing over it), Escape lets it go (it works
  while a cut-out is being painted too).
  **Tolerance** is how far from the key color a color still goes (raise
  it until the screen is gone), **Softness** how soft the edge past that
  is, and **Spill** how much of the key color's tint is taken out of what
  stays (the green a screen throws on hair and edges). A pixel is told
  from the key by its chroma (Cb and Cr), and by its brightness the more,
  the grayer the key (a white or black key goes by brightness alone). The
  frame is keyed as it is decoded, before it is placed, so what is under
  the clip shows where the screen was; Masking paints on the clip
  unkeyed. Saved with the clip (only what differs from a key's defaults).
  **Invert** (beside the switch) keeps only the key color instead,
  everything else see-through (its tint is left as it is: no spill taken
  out). Tolerance, Softness and Spill take keyframes (their diamonds, as the
  Position page's settings: `ClipKeys::keySettings`); the color and
  whether it is on do not.
- **Opening a project** reads each folder its files are in once, first,
  on the message thread (`AppProject::touchFolders`): the Mac asks for
  access to a protected folder (Downloads, Desktop, Documents) on its
  first read, and asked from many threads at once (video readers,
  thumbnails, sound extraction) it asked once for every file. The app's
  Info.plist says why it asks (`PLIST_TO_MERGE` in TimingLab/CMakeLists.txt).
  Where a clip sits is the Position page's. A video clip shows only the
  pages that do something to video. Lyric chunks have all of Lyric Video
  Maker's lyric effects, its Medium stage too (Watercolor, Cut-Paper
  Stage), drawn by its own renderer as there, on a transparent background
  (the clips below show through). For video clips Watercolor is a
  transition.
- **Position** (the Clip window's second tab): where the selected clips'
  pictures sit, for any picture (a video clip, a cut-out, a lyric chunk,
  whose picture is its whole rendered line): **fit** (video: fill, fit,
  stretch), **position X and Y** (shares of the frame from its middle),
  **scale**, **width** and **height** (stretched over the scale),
  **rotation** (about the picture's center), **opacity**, **flip**
  horizontal and vertical, and **crop** (left, right, top, bottom: shares
  cut off the picture, before it is placed). Every slider has its keyframe
  diamond. Center puts it back in the middle; Reset position puts all of it
  back (and drops its keys). The settings are one table
  (`Placement::settings` in `TimingSnapshot.h`) that the snapshot, the keys,
  the render, the page and the move tool share.
- **The move tool** (✥, the icon at the bottom left of the preview,
  `TransformTool.cpp`): click a clip or a subject on the preview to select
  it (the topmost with a picture there: on a cut-out, only where its subject
  is; a lyric chunk, its words), and drag it. A rectangle outlines its
  bounds (a cut-out's subject, a lyric's words, a video's picture, as
  cropped), turned and stretched as it is: drag inside it to move it (Shift:
  along one axis; its center snaps to the frame's middle, Alt: freely), a
  corner to scale it with its shape kept (Shift: freely), a side to stretch
  it one way, and the circle above it to turn it (Shift: 15 degree steps;
  where there is no room above, the circle is inside its top). The corner
  or side opposite the one dragged stays where it is (Alt: its center
  does). Arrow keys nudge it a pixel (Shift: ten). A cut-out and the clip
  it came from are linked, so they move together; hold Command as the drag
  starts to move only the one clicked. The tool covers the whole preview,
  so its handles show past the frame's edges; turning it on shows the
  Position page, whose numbers follow the drag, and a whole drag is one Undo.
  Masking's brush takes the preview while Masking is open.
- **Locked tracks:** a padlock by each picture track's name (left of S),
  shut and lit when locked. The move tool passes over a locked track's
  clips (a click goes through them to what is under them, and a linked
  clip on it stays when its partner is dragged), and the Position page
  says the clip is on a locked track instead of moving it. Its caption
  says "locked"; the lock is saved with the project and undone like the eye.
- **Fades** (as DaVinci Resolve's): a small handle in each top corner of a
  clip (shown while it is hovered), dragged into the clip, fades it in from
  its start or out to its end: a picture's opacity, an audio clip's volume.
  The faded corner is shaded under the fade's line; double-click a handle
  for no fade.
- **Keyframes:** every slider of Clip Effects, and of Position (a lyric
  chunk's too), has a diamond before it. Click it to keyframe the
  setting (a key at the playhead with its value now); then any change at
  another moment keys it there, and the controls show the keyed values as
  the playhead moves (a filled diamond: a key here; click it to remove it;
  the last one gone, the setting keeps its value). A key is "at the playhead" on
  the frame its value first shows whole (a key a hair after a frame starts
  belongs to the next frame), and a change made there changes that key
  rather than adding a second; right-click a diamond > Clear all keyframes
  of this setting (it keeps the value it has at the playhead). Clicking the
  ruler snaps the playhead to the selected clips' keyframes too. Keys are kept from the
  clip's start, so they move with it. Between keys values move in straight
  lines; on the timeline a clip's keys show as purple diamonds near its top
  (Masking's painted frames stay ticks at its bottom): click one to select
  it (yellow while selected), drag it to move it (within its clip, snapped
  as clips are; Alt: freely), and Backspace or Delete removes it (every
  setting's key at that moment).
- **Project Design:** Scene & frame (backdrop, camera, frame, grade),
  Movement (audio response, beat choreography, repetition) and the
  background color (and transparency), once for the whole video.
- **Looks** apply to the selected clips (their clip settings only); saving a
  look saves the selected clip's look with the project's design.
- **Transitions** replace Blend: dissolve, CRT channel, tape tear, and
  **Watercolor** (the next clip soaks in like wet paint): dragged from the Transitions tab onto the meeting point of two
  touching clips (or lyric chunks), or onto the start or end of a clip to
  bring it in from nothing or take it out. They work on any layer, and on
  cut-outs too. Drag a transition's edge on the timeline to make it
  longer or shorter (a cut's grows both ways from its middle); it stops at
  its clips' bounds (between two clips, the shorter one). Selecting one shows
  its settings in Transitions; its back arrow shows the list, where picking
  another changes it to that one and goes back to its settings. The CRT
  channel's snow and static bars go only where the clips it changes between
  have picture: on a cut-out or a lyric, none past their edges (its rows
  jitter sideways, and what jitters past the frame's edge is gone, not
  wrapped round to the other side).
- **For subjects entering** (`SubjectEntrances.cpp`): twenty-four transitions
  for a cut-out, each for one kind of scene, on its silhouette, from nothing
  to exactly the subject. Chalk outline (a crime-scene chalk line traces it,
  then it fills in from the line), Silkscreen pull (a pop-art print, yellow,
  magenta and cyan halftones pulled into register, then the photo),
  Rotoscope sketch (a boiling pencil sketch hatched with flat color), Smoke
  conjuring (rising smoke condenses into it from its feet and core),
  Pixel-sort drip (its columns drip in, pixel-sorted runs shortening until it
  is itself), Neon ignition (its outline buzzes on as a neon tube, then
  lights it from within), Stained glass dawn (leaded panes of its colors lit
  one by one as the light passes, then the photo), Chronophotograph (sepia
  strobe exposures that collapse into it), Hologram projection (beamed
  up from an emitter in cyan scanlines), Rorschach blot (a mirrored ink blot
  resolving into it), Terminal type-in (green ASCII characters typed row by
  row), Film burn (a hole burns open from inside it, the edge glowing),
  Polaroid develop (it develops on an instant photo's card), Cross-stitch
  (stitched row by row up from its feet), Ransom-note collage (magazine
  scraps printed six ways slap on, taped, then flatten into it), Blueprint
  drafting (construction lines, compass arcs, dimensions, title block and
  hatching on blueprint paper, then the blue drains), Ferrofluid swarm
  (filings along field lines, a spiky crown, glossy fluid that thins into
  it), Shatter reassembly (mirror shards spin in and lock, cracks glow and
  heal), VHS tape eat (crinkled tape, chroma bleed, tracking bar, head
  switching, snow, a lock-in flash), Paper marbling (ink drops of its colors
  combed into marbling, printed on paper, unwinding into it), Lightning
  strike (arcs on its edge, bolts that flash it white and burn Lichtenberg
  figures), Frost bloom (crystals branch in to a frosted pane, then it thaws,
  beads running), Liquid chrome (mercury rises up it, rippling, then turns
  into its skin) and Thermal bloom (a heat camera's iron palette, sensor
  noise and spot meter, then real). Dropped on a clip's first moment
  it brings the subject in; on its last moment it takes it out, the same
  logic played in reverse. Between two clips the last fades under the next
  as it enters.
- **Watercolor on lyrics** is Lyric Video Maker's own Watercolor stage: the
  line soaks into the paper from the transition's start, letter by letter
  along its arrival angle (the line before held as a fading stain), keeps
  spreading, and from about three quarters of the way soaks back into the
  plain letters, which are exactly themselves at its end. A line leaving to
  nothing turns to ink and drains away.
- **Watercolor on a cut-out** is
  Lyric Video Maker's lyric stage applied to the subject's silhouette
  (`SubjectStages.cpp`): the ink enters the subject at its own seep point
  and runs through it along the paper's fibers, a pale wet edge ahead of
  the color and pigment crowding at the moving edge, over the first half
  of the transition; it stays wet and goes on bleeding into the paper
  around it (a soft halo of its colors, pooled and granulating), and from
  about three quarters of the way the halo and wash draw back into the
  subject, which is exactly itself on the last frame. On whole clips it
  stays the frame-wide wash.
- **Masking (the masking brush)**, as video editors' rotoscoping brushes work
  (`SubjectTracker.cpp`, `MaskEditor.cpp`). Cut out its subject (a video clip's
  right-click menu, its media script menu, or the Masking tab) makes a
  **cut-out**: a copy of the clip (its media, placement, look and timing)
  on a video track right above its own (the one made for that track's
  cut-outs when it is free then), showing only its subject, transparent
  elsewhere. It is a clip like any other: give it effects and transitions;
  it is **linked** to the clip it came from (they select, move and trim
  together; right-click > Unlink to move it on its own). Effects, looks and
  Delete go only to the clips you chose, not the linked ones that came along.
  - **A cut-out's effects** are applied with its matte, not after it: the
    clip's whole picture goes through them and the matte is applied channel
    by channel as they sample it (`ClipEffects::apply`). Inside the subject
    each pixel is exactly the clip's own with those effects, so over the
    clip it came from there is no seam (an RGB split no longer samples the
    nothing outside the subject and draws a colored line inside its edge);
    the split's fringes, echo and glow reach out from the subject only.
  - **Paint** by dragging roughly inside the subject on the preview (the
    clip shows whole under the brush, as placed but without its Clip
    Effects: the subject is found in the video file's own frames, so it is
    painted on those); Option (Alt) drags over what is not
    it. The selection grows as you drag: the frame is cut again from the
    strokes so far a few times a second, in the background, and shown (the
    rest dimmed, the edge magenta); the strokes themselves show as thin
    lines. Command-drag sideways, or [ and ], sizes the brush. **Spread**
    (beside the brush's size) is how much a stroke selects: with the model,
    low takes just the part painted on (a shirt), high all of the subject it
    belongs to (the person), and moves the edge a little in or out; without
    it, low keeps close to what is painted, high goes as far into like
    colors as they carry it. Changing it tracks every frame again.
  - **The Masking tab follows the selection:** with a cut-out selected (or
    a clip a cut-out was made of), going to Masking, or selecting one while
    it shows, opens that cut-out to paint, and takes the playhead into its
    clip when it is elsewhere.
  - **Transitions on a cut-out keep the subject inside its mask:** what
    shows of the subject (its picture, its edge) is no more than Masking's
    highlight shows. Those made to add something around it keep that
    (`SubjectEntrances::drawsPastMask`): Chronophotograph's trailing
    exposures, the Polaroid's card and its window of undeveloped emulsion
    (the subject develops in it only as far as its mask covers, so its
    edge stays the mask's), Smoke's wisps, Neon's glow, the Hologram's beam
    and glitches, Film burn's glowing rim and Rorschach's ink. The rest are
    kept to the mask: Watercolor's bleed, the sketch's boiling edge, the
    terminal's blocks, the drips, the dissolve, CRT channel and tape tear.
  - **Hide the cut-out's track** (its eye) to see the clip under it while
    masking: the brush and its overlay stand aside until it is shown again.
  - **The model (SAM 2.1):** masking knows what a subject is with Meta's
    Segment Anything 2.1 (its base plus size, Apache-2.0; `SubjectModel.cpp`,
    the model files in `TimingLab/Models`, how they were made in
    `TimingLab/Models/README.md`), run by ONNX Runtime (Microsoft, MIT),
    both installed with the app (Mac: the runtime in `Contents/Frameworks`,
    the model in `Contents/Resources/SubjectModel`; Windows: beside the
    app). It outlines the thing painted on (a person, an animal, a car, a
    drawn character) as a thing, whatever its colors, and follows it by
    what it remembers of it, so a subject whose colors are also around it,
    or that passes behind something, stays itself. A frame's strokes become
    clicks (along each stroke every few brush widths, the ends too, at most
    eight; Option strokes as clicks of what is not it); of the model's
    answers (one, and three: a part, more, the whole) the one kept is its
    own unless another keeps to the strokes clearly better (more of what was
    painted, less of what was painted out; or more of it while no larger);
    then, as a person using it would, another click goes in the middle of
    the largest piece it misses, up to three times. Strokes more than an
    eighth of the frame apart are things apart: each group is answered on
    its own (answered together, the model takes in what lies between them),
    and any stroke the cut still leaves out adds the thing it is on, so
    floating pieces painted each come in. **A painted frame is edits on the
    cut that arrived** (tracked to it, or the cut shown while painting it):
    that cut stays as it is; a stroke it leaves out adds the thing it is on;
    an Option stroke it takes in removes the thing under it (all of it, or,
    when the model takes that for the whole cut, only near the stroke). So
    a small correction to a frame tracked nearly right changes only what it
    touches. Strokes keep a middle at least two pixels across, so a thin
    stroke's line is always held as painted. Its outline (logits on a
    128 x 128 grid over the frame) is settled on the picture's own edge on
    the 640-pixel grid: more than a band (2.5% of the frame) inside or
    outside it, the model's word stands; along it, where the model is
    unsure, the local colors either side and the picture's edges decide,
    by graph cut (as below). A painted frame's strokes are held, and a piece
    of the cut that holds a stroke's middle, or where the model is sure, is
    kept however small (the tidying that drops stray specks of the cut no
    longer drops a small floating thing painted on). The brush's hint says
    whether masking is smart (SAM 2) or basic (the model not installed, or
    installed but unable to start: then the hint gives the reason, and the
    cut-outs track by colors and motion under a cache key of their own).
    **Tracking with it** is SAM 2's: the first frame painted (the base) is
    cut from its strokes alone; each frame after is found by memory
    attention over what is remembered (the painted frames nearest, at most
    eight, and the six frames cut just before it, with the object pointers
    of the fifteen before), and the model says whether the subject is there
    at all: when it is not (gone behind something, out of the frame, another
    shot), the frame is empty, and the subject is found again when it comes
    back. A later painted frame is found so, then its strokes correct it,
    and it is remembered as painted. Each way from the base is a chain of
    its own. Only the frames the clip shows are tracked (from its in point
    for as long as it is on the timeline; a clip without an out point was
    once tracked to the end of its file). The model runs on some fifteen of
    the file's frames a second (every second frame of a 24 or 30 fps file,
    every fourth of a 60 fps one; SAM 2 learned from videos annotated six
    times a second); the frames between are carried on from the one before
    by motion and colors (as without the model), and the next model frame
    puts any drift right. It runs on frames squeezed to 512 x 512 (read at
    twice the grid, so the shorter side is not blurred): SAM 2 is trained
    at 1024, but at 512 it is seven times quicker, and its masks agree with
    1024's to an IoU of about 0.9. It is SAM 2.1's base plus size (its
    encoder 81 million parameters against tiny's 28; the rest the same):
    on the frames between painted ones it holds a subject together where
    tiny broke it into pieces and holes, for twice tiny's encoding time. On
    the Mac its encoder and memory attention run in **Core ML**, on the
    graphics processor (encoding 120 ms a frame against 365 on the
    processor; tiny: 60 and 160), leaving the processor free; Core ML
    prepares them in the background (some 80 s the first time, 20 s after,
    from its cache: a folder for each model installed, marked when
    prepared all through, so one left half written by quitting is
    prepared again), and masking uses the processor until then
    (`TIMINGLAB_MODEL_CPU=1` keeps Core ML off). Tracking costs about
    0.12-0.19 s a slot on an M3 Pro (tiny: about 0.1). A frame held over slots, or by drawn
    animation, is cut once. Two trackings (on and back) run at once. The
    live cut while painting encodes its frame once and cuts it again as
    strokes come (a correction refines the cut tracked to it). On a real
    clip (two children jumping on a bed, one passing behind the other) the
    colors alone drift onto the other child within a second; the model
    keeps the boy painted for the whole clip (`TimingLabRotoProbe`).
    Without the model (not installed, one that cannot start, or a build without ONNX Runtime),
    masking cuts and tracks by colors and motion, below.
  - **The cut without the model:** graph cut of the frame (Boykov-Kolmogorov max flow), each
    pixel's color against color models of the subject and of the rest
    (Gaussian mixtures, refined over three passes as GrabCut does), the
    edge drawn where neighbors differ. A stroke's middle is held as
    painted; its rim leans that way but the colors decide there (strokes
    go over the edge). The edge's cost has a floor (about 9 levels a
    channel): on flat colors the picture's own contrast is near nothing,
    and specks of encoding noise would otherwise be edges. Then the edge is
    cut again twice with **local colors** (as below), which take in a rim
    just outside the subject in colors unlike the background beside it (an
    ink outline, a dark edge). Frames are cut at most 640 pixels across (thin
    outlines of drawn animation and hair survive), some 40-70 ms each.
  - **Tracking without the model** runs in the background from the first frame painted (the
    base) to both ends of the clip: each frame's cut is moved along the
    picture's motion (pyramidal Lucas-Kanade on points around the subject,
    smoothed on each side of its edge apart, so a leg moves apart from the
    scenery; where a point's motion disagrees with the subject's as a whole,
    an affine fit to its own points, whichever explains the picture better
    there is kept) and cut again there as Video SnapCut does: windows
    overlapping along the moved edge (5% of the frame across, a third of one
    apart), each with color models of its own from the previous frame,
    the subject's inside the edge and the background's beyond the rim.
    Each window knows how well its colors told the two apart on that
    frame; where they did, they decide the edge (as far as the window
    reaches); where they did not, the moved shape decides, soft at its
    edge, and the cut may follow the moved edge where the picture shows
    none (a green sleeve over a green hedge). Away from the windows the
    whole subject's colors (held to the base's, so it does not grow into
    what drifts in) and the moved shape decide. What comes into the frame
    from its edge is left to the colors. A frame's cut that suddenly
    leaves the shape carried to it (half or less in common, no strokes
    there) is taken for a mistake of that frame, and the moved shape stands.
    Tracking stops at a hard cut (another shot, told strictly: a flash or a
    quick turn of the camera is not one): paint that shot too, or Subdivide
    the clip first.
  - **Frames:** the tracker numbers a file's frames on slots of at least
    60 a second, each frame by when the reader says it starts, and reads
    each slot at its middle; slots on the same frame share its cut (it is
    cut once). Drawn animation and variable frame rates keep their own
    cuts: numbered by the file's frame rate, two drawings could share a
    number, one shown with the other's cut. The render looks a cut-out's
    matte up by the frame it decoded, and the brush keys a stroke to the
    frame the preview shows (as the render numbered it), so a stroke is on
    the picture it was painted on. A stroke undone takes its cut with it
    (the live cut is kept only for the strokes it was cut from; the frame
    is cut again from what is there).
  - **Corrections:** strokes on another frame correct the cut there (added
    to the shape that arrived) and on from it, away from the base; only
    those frames are tracked again. The Masking tab steps between the
    frames painted, clears one, or all; the timeline shows them as ticks and
    tracking's progress as a line along the cut-out.
  - **The edge:** feather, expand (or shrink) and invert; the matte is
    scaled up to the frame with its edge snapped to the picture's (a guided
    filter). Show the cut-out alone shows it as it is.
  - **Kept:** each stretch of tracking is kept compressed in the cache
    folder, named for what it depends on (the file, the strokes up to it,
    and whether the model cut it), so nothing is tracked twice (copies of a
    cut-out share it) and a project opened elsewhere tracks again by itself.
    With each frame the model's object pointer and score are kept, so
    tracking carries on from the frames cut (a correction taken away lets
    the stretch before it run on): what the model remembered is worked out
    again from them. The export waits for a frame still being tracked.
  - Projects from before the masking brush keep their outlines drawn point by
    point (keyed, moving in straight lines between keys) until a stroke is
    painted.
- **The song's tempo** is found when a song is imported (in the
  background, `Core/TempoDetection.cpp`, shared with Lyric Video Maker): its BPM, and where bar 1's downbeat
  falls, so the beats line up with the song rather than with 0:00. The BPM
  field under the preview shows it (type another to change it), the
  timeline draws the beats (bar lines stronger, bar numbers on the ruler),
  and the beat effects count from bar 1. The song selects like a clip (click
  its name or its waveform); right-click its name to replace or remove it
  or find the tempo again, or its waveform for those and **Bar 1 starts at
  the playhead**. A saved project
  keeps both, and is not analyzed again when opened.
  How (`Core/TempoDetection.cpp`, tuned on real songs with `TimingLabTempoProbe`):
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
  `<bpm>_...` is checked against that tempo) and analyzes each file again
  from a quarter and halfway in, to show it finds the same grid.
- **Quantize** (Edit > Quantize to the Beat, Cmd-U): the selected clips'
  starts (and their ends, where set) move to the nearest beat; with nothing
  selected, every clip of the script on show (time the lyrics by tapping,
  then quantize them all). One Undo puts them back.
- **Split at Playhead** (Edit > Split at Playhead, Cmd-E, or a clip's
  right-click menu): each selected video or audio clip under the playhead
  (none selected: the media script's clip there) becomes two clips there,
  each managed on its own. The first ends at the playhead; the second starts
  there, playing on from where the file had got to, with the keyframes from
  there on (the value at the cut its first key), the fade out and the
  transition out; linked clips split together stay linked in pairs. One
  Undo joins them. (Export is Cmd-Shift-E.)
- **Copy and paste** (Edit > Cut, Copy, Paste, Duplicate; Cmd-X, C, V, D). A pasted clip is a new clip, as in
  video editors: its own id and look, at the playhead, another reference to
  the same video file (a few numbers, never another copy of the media). No
  other clip's stored timing changes; a clip under a pasted one shows until
  it starts (overwrite). Pasted with the playhead on its original, a copy
  goes right after it, and the playhead moves to its end, so pasting again
  lays the next copy after it. Duplicate puts copies right after the
  selection. Click a track's name on the left and pastes go onto that track
  (it is outlined; click it again, or Escape, for each clip's
  own track). The clipboard is the app's: clips paste into another project
  too (their video file comes with them). A video clip keeps the length it
  showed; a lyric line shows until the next, as lines do. The renderer pools
  its video readers by file, as editors pool decoders: clips of one file
  taking turns share a reader, and a second opens only when two show in
  one frame (a transition between them).
- **The BPM magnet** (the magnet with "BPM" in the app bar, on by default,
  saved with the project): moved clips, their edges, transitions' edges and drops snap to the beats
  (to whole bars when zoomed far out). The playhead, other clips' edges and
  drops nearby still take priority. Hold Alt (Option) to place one freely.
- **The playhead magnet** (the magnet alone in the app bar, left of the
  BPM one, on by default, saved with the project): clicked or dragged on
  the ruler, the playhead goes to a clip's start or end when within a few
  pixels of one (on any track), never to the beats. Turn it off for the
  playhead to go where it is put; hold Alt (Option) for that once.
- **Delete on the timeline** takes a script's clip (a media script's
  video, a lyric line) off the timeline only: it stays in its script,
  untimed, to time again or drag back onto the timeline from the script.
  Cut-outs and audio clips, in no script, are removed. Clearing timing
  (Delete while timing is armed, a track's "Clear this layer's timing",
  Clear all timing) never untimes a cut-out or an audio clip, which no
  script could show again, nor a video's linked sound along with it.
- **Extending a clip** (its end dragged later) plays on into its file: its
  out point moves on with the end, as far as the file goes, instead of the
  clip holding its last frame. (Its start dragged earlier shows what comes
  before it in the file, as before.)
- **The song's lane** has a volume line like an audio clip's (drag it;
  double-click: 100%) and its end can be dragged left to cut the song off
  sooner (playback and the export stop it there, and the video rendered
  ends there too, unless clips run on past it).
- **Stopped or scrubbing**, the audio response shows the sound at the
  playhead: the half second before it (the song and the audio tracks) is
  heard by the analysis once, in order, and then nothing more, so the
  effects hold still on that moment (no flicker); the speakers stay quiet.
- **The audio visualizers show the frame they are on** (`TimelineVisuals`):
  what they would hold had the timeline's sound played from its start to
  that moment, as in the export. The song and audio tracks are analyzed
  once in the background (10 ms columns, 100 ms loudness blocks, the same
  filters as the live feed), again when they change; a frame takes what is
  up to its moment and the samples just before it. The skyline, the
  loudness art and the waveform go back when the playhead does, and
  nothing moves while it does not (resizing the window).
- **Visualizer tracks** (right-click the layers' names > Add a visualizer
  track above, or Visualizer track below them all): Audio Playground on a
  track, as a text layer is Lyric Video Maker. A new track has one clip,
  from the start to the project's end, selected; right-click the track >
  Add a visualizer clip at the playhead adds another. A visualizer clip
  shows until the next clip of its track starts (the last, to the
  project's end) unless its end is dragged, splits at the playhead, and
  moves, trims, fades, copies and pastes as other clips do; it is in no
  script, so Delete removes it. Its Clip Effects are Audio Playground's
  look stack (Color, the visualizers, Light, Lens: what is the project's
  stays Project Design's), and Looks shows Audio Playground's looks (its
  factory looks, and yours in its library; Save look keeps one there). It
  is drawn over a see-through background, so what is under it shows, and
  placed with Position as a lyric chunk is (its box is the whole frame;
  the move tool takes it only where no clip under it is). The song is
  analyzed for visualizers only while a visualizer track shows one
  (`TimingSnapshot::showsVisualizers`); its clips are named after what
  they show ("Spectrum + Level meters"), in Audio Playground's magenta.
- **Audio tracks** (right-click the layers' names > Audio track, at the bottom by the song): the sound of
  video files, in their own orange (the song is blue). Right-click a video
  clip > **Use its audio**: its sound goes onto the first audio track (one
  is made if there is none), at the same moment, from the same point of the
  file, at the same speed and as long as the clip shows, **linked** to it:
  the two select together and move together (either one dragged, or
  quantized), and trim together (an edge of either dragged, the other's
  moves by as much), shown "(linked)". Right-click either > Unlink to move them on
  their own; Link again keeps where each is now and moves them together
  from there (it never snaps the audio back). Copied together, the copies
  are linked to each other. Audio clips move, trim, copy, paste and
  quantize as other clips do, between audio tracks too. Each has a volume
  line: drag it up or down (0 to 200%, it catches at 100%; Shift for fine
  steps; double-click: 100%), or right-click for set volumes; a track's eye mutes it and its
  opacity is its volume. A file's sound is extracted once in the background
  (AVFoundation on the Mac, Media Foundation on Windows) into a WAV in the
  app's cache folder (`ClipAudio.cpp`), and mixed with the song as it plays
  and into the export, past the song's end and without a song too.
- **Without a song** the timeline still plays (a silent clock) and exports
  (a silent video), to the end of the last clip. With a song shorter than
  the clips, both go on past its end.

## How a frame is made

1. The background color (Project Design) and the backdrop gradient.
2. Each layer from the bottom up: its clip at that moment (two, during a
   transition) is rendered and laid over what is below:
   - a video clip: the decoded frame (its key color made see-through, if
     it has a key), placed in the frame, through its Clip Effects (light,
     lens);
   - a lyric chunk: Lyric Video Maker's renderer with the chunk's look, its
     background keyed out;
   - a visualizer clip: Audio Playground's frame (the same renderer, no
     words) with the clip's look, drawn from the song, its background keyed
     out, then placed as a lyric chunk is;
   - a cut-out: its frame through its tracked matte (nothing where it is
     not tracked yet), then its Clip Effects.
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
and `CutDetection` (Subdivide Clips > Auto). The Windows decoder has been built and run
(November 2026); `TimingLabChecks` makes its test videos with the ffmpeg on
the PATH. On the Mac a video's alpha channel is kept (ProRes 4444) and HDR or
wide-gamut video is converted to Rec. 709 while decoding.
The preview keeps the frames it decodes in memory (`FrameCache.h`), as
DaVinci Resolve keeps what it has played: a stretch played again, with
nothing changed in its files, is shown from memory instead of decoded
again. It is light: a sixteenth of the computer's memory, between 256 MB
and 1 GB, and past that the frames used longest ago go to make room. It
keeps each file's frames as decoded (before a clip's key, grade and
effects, so an edit never shows a stale picture), by when each starts and
until the next starts, at the size decoded (in steps of 64 pixels, so a
keyframed zoom reads the same frames); a file written over is another
file. It is let go with the project's preview; the export decodes for
itself and keeps nothing.
MP4, MOV and M4V with H.264, HEVC or ProRes on the Mac; MP4, MOV, M4V and
WMV with H.264 or HEVC on Windows (HEVC needs Microsoft's extension). Rotated
phone videos are turned upright. A clip's own sound is not used: the song is
the soundtrack.

### Pictures

Pictures import wherever videos do (the Import dialog, dropped on the window
or a script's slots): JPEG, PNG, GIF (its first frame), BMP, TIFF, WebP,
HEIC, HEIF and AVIF. `PictureDecoder` opens one as a *still*: a source of one
frame, `stillLength` (5 s) long, so its clip lasts five seconds unless its end
is set; dragged longer, it holds the picture. Trimming, splitting,
transitions, effects, masking and the export treat it as any clip. The media
item remembers it is a picture (`still`), and its script slot reads
"Picture". Photos are turned upright by their EXIF orientation, drawn in
sRGB, and read at most 8192 pixels on their long side.

- **Mac:** ImageIO (`PictureDecoderMac.mm`). HEIC and HEIF are built into
  macOS; AVIF needs macOS 13 or later.
- **Windows:** the Windows Imaging Component (`PictureDecoderWindows.cpp`).
  JPEG, PNG, GIF, BMP and TIFF are built in. HEIC and HEIF need Microsoft's
  free **HEIF Image Extensions** and **HEVC Video Extensions** from the
  Microsoft Store; AVIF needs the **AV1 Video Extension**; WebP needs
  **WebP Image Extensions** (Windows 10 1809 and later usually has it). When
  one is missing, the import says which to install.

`TimingLabChecks checkPictures` covers PNG, JPEG, an EXIF-sideways JPEG, and
on the Mac a HEIC made with `sips`. The Windows side has not been built yet.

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
  of `TimingLab/Tests/EditorSnapshot.cpp`; its `masking` scenario paints
  strokes, tracks them and shows the cut-out). `TimingLabRotoProbe video
  start frames "x,y x,y|..." radius out.png` tracks strokes on a video file
  and writes a sheet of the frames cut (the masking brush was tuned with it on
  drawn animation and on drone footage).
- The checks' masking brush: a disc painted roughly and tracked as it moves
  (against where it really is), a hard cut, strokes taking parts away, the
  tracker on a video both ways from a base in its middle, and the cache.
  Two harder subjects: a flat-color cartoon figure (an ink outline, a thin
  arm swinging, animated on twos) painted roughly on one frame and tracked
  through 40 (before the local colors its outline was left out on every
  frame, half its edge wrong; now all of it, its edge right), and a striped
  disc crossing a background in its own colors.
- The checks' positioning: every handle of the move tool dragged (on a
  clip turned and flipped too: the opposite corner or side held, Alt about
  the center, Shift's 15 degree steps, the snap to the middle), flips,
  stretch and crop in the picture, a lyric chunk placed and cropped and
  keyed, the tool in the window picking the clip under a click, passing
  over a locked track's, and a track's lock clicked on and off.

## Status

Built in phases (see the git log):

1. The app itself: a copy of Lyric Video Maker with its own identity
   (name, bundle, project files `.timinglab`, library folder, icon).
2. Video files: the readers (the media pool it began with was removed later).
3. The project: layers, clips, transitions, masks and Project Design,
   saved in `.timinglab`, with undo.
4. Rendering: video clips and their effects, layers, the project pass,
   transitions (with Watercolor), masks.
5. The window: the two scripts and timing, Subdivide Clips,
   the layered timeline, the right column (Clip Effects, Position,
   Transitions, Project Design, Masking), the stage and its move tool, the
   Looks library, the export page.
6. Export without a song, the installers and the build scripts.

Still to do or to know:

- The Windows video decoder has not been compiled (it was written on the
  Mac): the first Windows build may need small fixes there.
- A clip's sound plays only through an audio track (Use its audio); the
  Windows extraction (Media Foundation) has not been tried on .mov files.
- The app's icon is a placeholder (`TimingLab/Resources/make-icon.swift`).

## Automatic subtitles

Edit > Generate Subtitles for Selected Clip(s) listens to the sound of every
selected video or audio clip and adds the words heard as timed lyric chunks on
a new lyric track called Subtitles (one undo step). Each file is listened to
once however many clips play it; each clip keeps its own part, at its speed,
where it is on the timeline. Lines from clips that play at the same time go on
a second track (Subtitles 2, ...) so none overlaps another. It asks for the
language (or lets the sound tell it) and the longest line, in words (7 by
default). `TimingLab/Source/Subtitles.*`: whisper.cpp 1.9.5 (MIT), fetched by the
build (`TIMINGLAB_SUBTITLES`, on by default) and built in statically, Metal on
the Mac; Whisper's base model (148 MB, MIT) ships as `Whisper/ggml-base.bin`
in the app's Resources (Mac) or beside the app (Windows). Lines break at a
silence, after a sentence, and before they would have too many words or last too long.
A run of words Whisper hears at one moment (it does that over music) is
spread over the time up to the next word, and no line starts before the one
before it ends, so they make one track.

The song is not offered: Whisper is made for speech, and does poorly with
singing over music. It can still be had, deliberately unadvertised, by
selecting the song's waveform (nothing else selected) and choosing Edit >
Generate Subtitles for Selected Clip(s).

