# Design: Lyric Video Maker and Audio Playground

The redesign of November 2026, for both products (Lyric Video Maker, Audio
Playground), as plug-ins and as apps, on the Mac and on Windows. Part 1 is
where things are and why; part 2 is how they look. In the code, the layout is
`makeEditorRegions` in `PluginEditor.cpp` (paint and resized both follow it),
and the colours, type, button styles and icons are in `LyricLookAndFeel.h`.

## Part 1: workflow and layout

### What people do, and how often

| Task | Lyric Video Maker | Audio Playground | How often |
|---|---|---|---|
| Write or paste the script | yes | | at the start |
| Time the lines (tap Down Arrow while the song plays) | yes | | once, then fixes |
| Fix cues on the timeline | yes | | often while timing |
| Watch the preview | yes | yes | all the time |
| Pick a look from the library | yes | yes | now and then |
| Adjust the look (Design) | yes | yes | most of the session |
| Snapshots and Blend (looks over time) | yes | yes | a few times |
| Quick macros (Energy, Grit, Chaos) | yes | | now and then |
| Play, stop, step (app) | yes | yes | all the time |
| Frame, preview quality, focus | yes | yes | rarely |
| Export | yes | yes | once at the end |
| Project: import, banks, demo | yes | yes | rarely |

### Principles

1. **The stage is the product.** The preview gets the largest, calmest area.
   Nothing crowds the frame; its few view options sit in one slim bar under
   it.
2. **The window reads like the work.** Left: the words (what is said).
   Centre: the stage (what is seen). Right: the design (how it looks).
   Bottom: time (when). Top: the project (open, share, export).
3. **A control sits next to what it changes.** Timing with the lines it
   times; snapshots and Blend above the preview they change; search and the
   Looks library on top of the Design controls they find and replace; Play
   under the picture it plays; Clear timing and zoom on the timeline.
4. **One place for help.** Hover help, notices and warnings share the status
   bar at the bottom, with the audio and render meters. The timing state
   stays with the script it is about.
5. **Fewer lines and boxes.** Panels are docked edge to edge, divided by hair
   lines, instead of floating cards with gutters. The space goes to the work.
6. **Same places in both products and both formats.** Audio Playground is
   Lyric Video Maker without the Script column and the macros; the app adds
   the transport, the tempo and the song; nothing else moves.

### The window

```
┌ App bar ─────────────────────────────────────────────────────────────────────────────┐
│ ▮▮▮▮ LVM   Project ▾        Energy ━●━   Grit ━●━   Chaos ━●━       [Export video]   │
├ Script ────────────────┬ Stage ───────────────────────────┬ Design ──────────────────┤
│ Script     6 / 8 timed │ BLEND ━●━ [1 Tuff]◇[2 CRT 1] [+] │ Design  ● Editing 1 Tuff │
│ [● Start timing][Split]│──────────────────────────────────│ [Search controls][Looks] │
│ Armed: tap Down Arrow  │                                  │ WORDS                    │
│  1 We turn the static  │       ┌──────────────────┐       │   Type & layout        › │
│  2 into something new  │       │     PREVIEW      │       │   Melisma              › │
│  + Add a line          │       └──────────────────┘       │ COLOUR                   │
│                        │──────────────────────────────────│   Palette              › │
│                        │ ▶ 0:14 / 3:19 ━━   16:9 ━● Auto ⤢│   …                      │
├ Timeline ──────────────┴──────────────────────────────────┴──────────────────────────┤
│ Timeline   BPM [120]                                 Clear timing    −  Fit  +       │
│ ruler · sections · cues · Blend lane (app) · the song (app)                          │
├ Status bar ──────────────────────────────────────────────────────────────────────────┤
│ Hover over a control to learn what it does.               LOW MID HIGH  LOAD  About  │
└──────────────────────────────────────────────────────────────────────────────────────┘
```

**App bar (top).** The mark (four accent bars), the product's short name and
HAINSTORM. **Project**: open a recent save (app), import another project's
snapshots, save as a project (DAW), look files and banks, the Newcomer Demo.
The **quick macros** in Lyric Video Maker: Energy, Grit and Chaos move the
whole look, so they stay in reach and out of the Design pages. **Export
video** is the window's one primary button, at the far right where the work
ends.

**Script (left, Lyric Video Maker).** The title, with the count of timed
lines (in the accent once every line is timed). The tool row: **Start
timing** (it records each line's cue, so it sits with the lines; armed it
turns red, as recording does everywhere) and **Split words**. Under them one
line of timing state ("Down Arrow records the next line: ..."). Then the
lines. Clear timing, which removes cues from the timeline, is on the
timeline.

**Stage (centre).** At its top the **snapshot strip**: Blend and the
snapshots it travels through, with the transitions between them, directly
above the picture they change. The preview fills the middle on the darkest
surface. Under it the **stage bar**: on the left, in the app, the transport
(Play, the time, the monitor volume), in a DAW what the DAW is doing
(Playing or Standby, and the time); on the right the view options: the frame
(16:9, 9:16, ...), **Preview quality** with Auto, and Focus. While a
transition node is hovered, the middle of the bar says which transition the
preview is looping.

**Design (right).** The title, and on the right the snapshot every edit goes
to (its colour, number and name). The tool row: **search** (it finds any
Design control) and **Looks** (the library: apply a look to this snapshot).
Then the look stack and its pages, or the quick start during the Newcomer
Demo. Audio Playground has the same column.

**Timeline (bottom).** The title; in the app the tempo (BPM); on the right
the timeline's own tools: **Clear timing** (Lyric Video Maker) and zoom (out,
fit, in). Then the lanes: the ruler, sections and cues, and in the app the
Blend lane and the song. Armed timing breathes a red outline around it.

**Status bar (bottom edge).** Hover help on the left (up to two lines: it is
the only help the window has, and help texts run to two hundred characters),
notices in the accent colour, warnings in amber. On the right the audio the
plug-in hears (LOW, MID, HIGH), the render load (LOAD; click it for the
heaviest part) and **About**.

### Narrow windows

- **Under 1100 px (Lyric Video Maker):** Script and Design share the left
  rail, with a two-way switch (**Script | Design**) in its header; choosing a
  search result or opening a page from elsewhere switches it to Design.
- **The app bar** folds the macros into a **Quick** button (a call-out) when
  the room between Project and Export video is narrower than the three (a
  window under about 790 px).
- **The snapshot strip** keeps Blend and scrolls its snapshots.
- **The stage bar** gives way in this order: the Preview quality label goes,
  the volume slider and the time narrow, the quality slider narrows and then
  goes, Play shows its icon only, and last the volume goes. The frame, Auto
  and Focus stay.

### Other surfaces

- **Focus:** the preview alone on the stage colour, with Exit focus at the
  top right and the hover help under it.
- **Export:** a page of its own (steps, settings, checklist), its order
  unchanged, restyled with the components below.
- **Looks library, colour picker, Newcomer tour, quick start, menus and
  dialogs:** unchanged in behaviour, restyled with the components below.
- **The app's window** keeps the system's title bar, and on the Mac the
  system's menu bar; on Windows the menu bar inside the window is drawn in
  the panel colour.

## Part 2: visual language

### Character

A dark, quiet studio surface (cool graphite) where colour means something.
Colour is spent on three things only: **what you can do next** (the
accent), **what state things are in** (record, warning, audio), and **which
thing is which** (snapshots, sections, look stages). Everything else is
greyscale, so the user's own colours in the preview stay the loudest thing on
screen.

### Colour

**Surfaces** (darkest to lightest):

| Token | Hex | Use |
|---|---|---|
| `stage` | `#07080B` | Around the preview, Focus |
| `canvas` | `#0C0E12` | Wells: the timeline's lanes, fields, value boxes, the status bar |
| `panel` | `#13161C` | Docked panels, the app bar, the snapshot strip, the stage bar |
| `raised` | `#1B1F27` | Controls: buttons, rows, chips, cues |
| `elevated` | `#252A35` | Hover, selection, toggles that are on, menus, popovers, tooltips |
| `borderSoft` | `#1F232B` | Dividers between panels, row outlines |
| `border` | `#2D3340` | Control outlines |
| `borderStrong` | `#3C4352` | Hovered outlines, the highlighted menu item |

**Text:** `text` `#EEF0F5` (titles, values), `muted` `#A1A8B7` (labels,
secondary), `subtle` `#6B7384` (captions, placeholders, disabled).

**Meaning:**

| Token | Hex | Means | Where |
|---|---|---|---|
| `accent` (Volt) | `#C9F25A` | Act here, or this one is on | The primary button (Export video, Apply look, Export), the outline of the selected row, cue and toggle, the entered snapshot, slider fills, switches that are on, timed lines' dots, the cue at the playhead, Play's icon, notices |
| `onAccent` | `#0D1006` | Text and icons on the accent | |
| `record` | `#FF5266` | Recording, the playhead, removing | Start timing when armed and its glow, the playhead, remove buttons when hovered, a render load that is too heavy |
| `warning` | `#FFB84D` | Mind this | Warnings in the status bar, lines too fast or long to read, an export armed and waiting for the bounce, a heavy render load; guides to keep to (safe areas, drops) |
| `audio` | `#3ED8D0` | Comes from the sound | The level meters, the song's waveform, the Visualizers stage |
| `info` | `#6FAEFF` | Pointing at something | The keyboard focus ring, selected text, snapshots picked into a selection, transitions (the Blend lane's diamonds, the stage bar's note), interaction badges, search results' pages, marked lines |

Rules:

1. The accent marks one primary action per surface, never two.
2. Selection is a lighter surface with the accent outline; hover is a
   lighter surface or a stronger outline, never a colour. There are no tints
   of the accent: on graphite they turn olive.
3. A colour that means something is never decoration: no accent headings,
   no red that is not recording, the playhead or removing.
4. Text on a coloured fill is `onAccent` (dark) on the accent, white on
   record.
5. Play is used all the time but is not the window's primary action (Export
   video is), so it is a neutral button with an accent icon.

**Identity colours** tell things apart; they never mean a state:

- **Snapshots** (chips, the Blend lane), in order: violet `#A08CFF`, sky
  `#5CB8FF`, pink `#FF7EB6`, mint `#7FE0A6`, orchid `#D69BFF`, periwinkle
  `#8AA4FF`, peach `#FFA48A`, aqua `#6FD8E8`. None of them is the accent,
  record, warning or audio colour.
- **Song sections** (script and timeline): chorus pink, verse sky, bridge
  amber `#FFC46B`, intro and outro mint, pre-chorus violet, any other name a
  steady hue of its own.
- **Look stages** (the look stack): Quick the accent, Words ink `#E6E9F0`,
  Colour a spectrum, Medium sand `#E2C49B`, Visualizers the audio teal, Light
  amber `#FFC46B`, Lens sky, Scene and frame violet, Movement pink. Each
  stage's heading carries a mark in its colour, and a page of that stage
  lights its dot in it when it is on.

### Type

The interface font is named, not left to JUCE's default (Lucida Grande on
the Mac, Verdana on Windows): San Francisco on the Mac (Helvetica Neue where
the system font cannot be named), Segoe UI on Windows
(`LyricTheme::uiFontName`, `LyricTheme::ui`). The lyrics' own "Default Sans"
stays JUCE's default sans-serif, so exported videos do not change.

| Role | Size | Weight | Case |
|---|---|---|---|
| Brand | 15 | bold | |
| Panel title | 13 | bold | Sentence |
| Body, buttons, fields | 12.5 | regular (buttons bold) | Sentence |
| Label | 11.5 | regular | Sentence |
| Caption, meta | 11 | regular | Sentence |
| Overline (stages, sections, meters) | 10 | bold, spaced 6% | UPPER |

### Space and shape

- A **4 px grid**.
- The app bar **52 px**, panel headers **40 px**, tool rows **36 px**, the
  snapshot strip **48 px**, the stage bar **40 px**, the status bar
  **34 px**; buttons and fields **28 to 30 px**.
- Radius: panels **0** (docked), controls and script lines **7**, chips and look stack rows **6**, menus
  and popovers **10** on the Mac (square on Windows, whose translucent menus
  open slowly).
- Dividers are **1 px** `borderSoft` (the gaps between the panels);
  outlines are **1 px** `border`.
- No drop shadows in the window; on the Mac, menus and popovers float with
  one soft shadow.

### Components

- **Buttons**, by role (`LyricTheme::setStyle`):
  - *primary*: accent fill, dark text; one per surface (Export video, Apply
    look, Export).
  - *secondary*: raised fill, hair outline; the default (Looks, Play, Split
    words, Randomise, Vary).
  - *quiet*: no fill until hovered; for menus and tools that sit in a header
    (Project, the frame menu, Clear timing, zoom, Focus, About).
  - *tab*: segmented switches (Script | Design); on, an elevated fill.
  - *toggle*: off like secondary; on, an elevated fill with the accent
    outline and accent text (Auto).
  - *record*: a red dot icon; armed, a red fill with white text (Start
    timing, Timing armed).

  A button can carry an icon before its text or be icon-only (square), with
  its name as tooltip and accessible title. Keyboard focus draws an `info`
  ring.
- **Icons:** line icons drawn in code (`LyricIcons::draw`, 1.5 px strokes,
  round caps): play, pause, record, search, plus, minus, fit, focus,
  unfocus, chevrons, more, looks, export, project, split, music, info,
  close, frame, dice, sparkle.
- **Sliders:** a 3 px track, the accent fill from the start (from the middle
  for the macros, which go both ways), a light 12 px thumb with a dark rim, a
  soft halo when hovered.
- **Switches** replace checkboxes: a 28 by 16 px pill, accent when on.
- **Fields and drop-downs:** a dark fill, a hair outline, the accent outline
  when focused; chevrons in `muted`.
- **Chips** (snapshots): raised, a 3 px bar in the snapshot's colour on the
  left, the number as a caption (accent when entered) and the name in bold;
  the entered chip has the accent outline and underline (blinking while it
  is a temporary edit); chips picked into a selection have an `info`
  outline. The nearer Blend is to a chip, the lighter it gets.
- **Rows** (script lines, look stack pages): raised, a soft outline, 6 to
  7 px radius; a hovered page is elevated with a stronger outline; the
  selected script line is elevated with the accent outline. A timed line has
  an accent dot and its time in `muted` (UNTIMED in `subtle`).
- **Timeline cues:** raised; hovered, elevated; selected, elevated with the
  accent outline; the cue at the playhead is filled with the accent. The
  playhead is `record`, the song's waveform `audio`; Blend lane points are
  outlined in their snapshot's colour.
- **Menus, popovers and tooltips:** `elevated`, a hair outline; the
  highlighted item `borderStrong` (no accent tint), ticks as check marks,
  section headers as overlines.
- **Scroll bars:** thin, `subtle`, only the thumb.
- **Meters** (status bar): overline labels, 4 px bars in `audio`; LOAD goes
  from `muted` to `warning` to `record`.
