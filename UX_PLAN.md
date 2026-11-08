# Lyric Video Maker: plan for intuitive use and creative design

> **Layout superseded (2026-11):** DESIGN.md replaces this plan's window
> layout and visual style; its workflow order and look stack order still hold.
>
> **Status (2026-09-27): implemented.** Everything in Parts 1 and 2 is in
> the plugin; see "Implementation status" at the end for where each item
> lives. Compatibility with earlier projects was dropped on purpose (the
> plugin is pre-release): parameters now follow the look stack's order.

Two parts:

- **Part 1 — Workflow order.** In what order someone makes a lyric video,
  where each menu should live, and how the Creative Effects should be ordered
  so that their order matches how they affect each other.
- **Part 2 — Intuitive use and creative design.** Improvements area by area,
  then a phased roadmap.

Earlier idea documents (CREATIVE_DIRECTIONS.md, CREATIVE_SUITE_IDEAS.md,
STYLE_ROADMAP.md, RENDER_STYLES.md) cover *new visual styles*. This plan is
about *using* the plugin: finding things, understanding them, and getting to a
great-looking video quickly. It only mentions new styles where the workflow
needs them.

---

## Where things stand

What works well today:

- Everything renders from one pipeline, and every effect now combines with
  every other (checked pairwise by `Tests/CompatMatrix.cpp`).
- Snapshots + Blend + transition nodes give a whole-song arrangement.
- Bypass dots, the "Moved by audio" list with click-to-find, and the newcomer
  tour already point in the right direction.

What makes it hard to use:

1. **The Design menu is not in the order you work, or the order effects
   stack.** Audio response is second (you can't judge it until a look
   exists); Glow/Bloom live in Typography while Shadow and Light leak live in
   Scene & light; colours are a separate page from the type they colour;
   CRT texture, the base "lens", is buried in Creative Effects.
2. **The Creative Effects list mixes different kinds of thing.** Materials
   that *replace the surface* (Watercolor, Cut-Paper), letter effects that
   *reshape words* (Melisma, Decode, Ransom, Living Letters), a lens (CRT
   texture, Prism & echo), artwork (Audio visualization) and modulators that
   *change other controls over time* (Repetition, Beat choreography) all sit
   in one flat list.
3. **Hidden relationships.** Several behaviours are automatic and invisible:
   Cut-Paper poses the CRT lyric, CRT texture reaches the materials, the
   readability guard can change the lyric colour, glow on light paper becomes
   lift, a hue does nothing at zero saturation.
4. **Timing and look-making are separate worlds.** Blend is automated in the
   DAW, but nothing on the timeline shows where snapshots change.
5. **Presets, Library, Save as, Templates and snapshots overlap.** Five
   concepts for "a look" or "a set of looks".

---

# Part 1 — Workflow order

## 1.1 The natural order of making a lyric video

This is the order a person actually thinks in. Each stage depends on the ones
before it, so the UI should lead through them in this order and let people
jump back freely.

| # | Stage | Question it answers | Why it comes here |
|---|---|---|---|
| 1 | **Song & script** | What are the words? | Everything else is about the words. |
| 2 | **Timing** | When is each line sung? | Arrival animations, Melisma, Decode, Repetition and Living Letters all need cue times to preview properly. |
| 3 | **Starting look** | What mood? | Picking from finished looks is faster and more inspiring than building from zero. |
| 4 | **Words** | How are the words laid out and shaped? | Every later stage draws or paints *these* letters. |
| 5 | **Colour** | Foreground and background | Every material, light and effect reads the palette. |
| 6 | **Medium** | Light on glass, paint on paper, or paper cutouts? | Decides how light, texture and scene behave (glow becomes a pigment halo or lift on paper). |
| 7 | **Light** | Glow, bloom, shadow | Needs the words and medium to exist. |
| 8 | **Lens** | CRT texture, prism & echo, grain | Films the whole picture: goes over everything above. |
| 9 | **Scene & frame** | Backdrop, light leak, tint, camera, vignette, letterbox, grade | The last word on the whole frame. |
| 10 | **Movement** | What reacts to the music and the song structure? | Modulates any control from stages 4–9; tuning it needs those to exist. |
| 11 | **Arrangement** | Which look for which section, and how do they change? | Snapshots, Blend automation and transitions work on finished looks. |
| 12 | **Export** | Render it | Last. |

## 1.2 Where each menu should live

### Proposed layout

```
┌────────────────────────────────────────────────────────────────────────────────┐
│ Lyric Video Maker   [Project ▾]  [Looks ▾]                         [Undo] [Export ▸]    │  toolbar
├───────────────┬──────────────────────────────────────────┬─────────────────────┤
│ 1 SCRIPT      │                                          │ LOOK STACK          │
│  lines, split │              PREVIEW                     │  Words              │
│  sections     │     (safe-area / aspect guides)          │  Colour             │
│  (verse,      │                                          │  Medium             │
│   chorus...)  │                                          │  Light              │
│               │                                          │  Lens               │
│               │                                          │  Scene & frame      │
│               │                                          │  ─────────────      │
│               │                                          │  Movement           │
│               │                                          │  + Add effect       │
├───────────────┴──────────────────────────────────────────┴─────────────────────┤
│ 2 TIMELINE   cues ▮▮▮▮▮  | sections  VERSE ── CHORUS ── | snapshots ●──◆──●     │
│              Blend lane ╱‾‾‾╲___╱‾‾  (shows DAW automation, click to set)       │
└────────────────────────────────────────────────────────────────────────────────┘
```

Moves from today's layout, and why:

| Today | Proposed | Why |
|---|---|---|
| Design dropdown of pages + a separate Creative Effects list | One **Look stack**: fixed stages (Words → Scene & frame) with the optional effects slotted into their stage | One place to look; the order is the render order, so what is above feeds what is below. |
| Glow, Bloom in Typography; Shadow, Light leak in Scene & light | All in **Light** | "Where is the glow?" has one answer. |
| Background / Foreground its own page, far from type | **Colour** right under Words | You pick type and colour together; every effect uses them. |
| CRT texture inside Creative Effects | **Lens** stage, always present (off by default in new looks) | It is the camera/tube everything is filmed through, not an add-on. |
| Watercolor, Cut-Paper in the effect list | **Medium** stage: a three-way choice *Light / Watercolor / Cut-Paper* with a mix slider | The medium changes the meaning of every other control; make it a primary decision. |
| Audio response second in the menu | **Movement** at the bottom of the stack | Tune reactions after the look exists; the "Moved by audio" list then reads naturally. |
| Repetition, Beat choreography in the effect list | **Movement** stage, next to Audio response | They are modulators: they change other controls over time. |
| Blend slider + snapshot strip above the editor | **Timeline** gets a snapshot lane and a Blend lane | Blend is a function of song time; seeing it against the cues makes arrangement obvious. |
| Presets / Library / Save as / Templates | **Looks** menu (one look) and **Project** menu (all snapshots, templates, banks) | Two concepts instead of five. |
| Export button that "arms" | **Export ▸** opens a short checklist panel | Makes the arm-then-bounce step explicit. |

### Menu contents (proposed)

- **Project ▾**: New from template…, Save as template…, Templates library,
  Import/Export preset bank, Take the tour, Newcomer demo.
- **Looks ▾**: gallery of looks (thumbnails rendered with *your* current
  lyric), Save look…, Replace snapshot with look, Show library folder.
- **Snapshot lane (timeline)**: click a snapshot to edit it; right-click for
  Looks, Duplicate, Reset, Remove; the ◆ between snapshots is the transition
  node (menu: transition type + amount).
- **Export ▸**: resolution/aspect, format, "Bounce the song in your DAW now",
  progress, open folder.

## 1.3 Order of the Creative Effects (by how they interact)

The render pipeline already has a fixed order (see `LookRenderer`: layout →
lyric layers → light → materials → tube signal → scene → frame and grade).
The UI should show effects in the same order, so the rule "things above
shape things below" is always true.

| Stage | Effects, in order | Why this order |
|---|---|---|
| **Words** | Typeface & size, Auto wrap, Line height, Letter width → **Cut-Paper staging** (where words sit) → **Melisma**, **Decode**, **Ransom & Chaos**, **Font spam** (letter shape) → **Living Letters** | Layout first; letter effects reshape the laid-out words; vines grow from the *final* letter outlines, so they come last. |
| **Colour** | Foreground, Background (+ readability guard indicator) | Read by every stage below. |
| **Medium** | Light / Watercolor / Cut-Paper, mix | Takes the shaped words and decides what they are made of. Watercolor soaks into styled letters; paper is cut from them. |
| **Artwork** | Audio visualization (behind the words), vines (on top) | Laid in the chosen medium: light on the CRT, paint in Watercolor, card on paper. |
| **Light** | Glow, Bloom, Shadow | Needs the words and the medium: on paper, glow becomes lift; on Watercolor, a pigment halo. |
| **Lens** | CRT texture (curvature, scanlines, noise, static, RGB split), Prism & echo, Film grain | Films everything above; curvature and static go over the materials too. |
| **Scene & frame** | Gradient backdrop, Background transform, Light leak, Scene tint, Camera (zoom, rotation, shake), Vignette, Letterbox, Colour grade | Whole-frame finish; grade is always last. |
| **Movement** | Audio response (+ Moved-by-audio list), Beat choreography, Repetition | Not a layer: modulates controls above. Placed last and visually separated. |

Inside the list, each effect row keeps its bypass dot and gains:

- **Dependency hints**: e.g. Paper tooth shows "needs Watercolor", Leak hue
  shows "needs Light leak"; clicking the hint turns the dependency on.
- **Interaction badges**: e.g. Glow shows "→ lift on light paper" when
  Cut-Paper is on; CRT texture shows "→ also over Watercolor".
- **Solo** (alt-click the dot): hear-the-instrument for visuals, showing only
  that effect's contribution for a moment.

## 1.4 Guided first run, in the same order

The newcomer tour becomes a real first-run path that *does* each step rather
than just describing it:

1. Paste lyrics → auto-split into lines, detect repeated lines (chorus).
2. "Tap along" timing pass, with a count-in and a big tap target.
3. Pick a look from the gallery (rendered with your lyric).
4. Three quick sliders: **Size**, **Colour**, **Energy** (a macro, see 2.4).
5. Tag sections (verse/chorus) → offer "one snapshot per section".
6. Preview the whole song at low quality → Export.

---

# Part 2 — Intuitive use and creative design

## 2.1 Script and timing

- **Sections in the script**: mark lines as Verse / Chorus / Bridge / custom
  (auto-suggested from repeated lines, which Repetition already detects).
  Sections drive snapshots, Repetition and the timeline lane colours.
- **Per-word emphasis**: select a word in the script → *Emphasise* (bigger,
  colour, glow), *Hold* (Melisma target), *Hide*. Replaces guessing with
  intent; the effects already work per letter.
- **Tap timing improvements**: count-in, visual metronome from host tempo,
  "tap words" mode (one tap per word for word-by-word videos), nudge all
  cues ±, snap to beat option.
- **Timing from audio (optional, later)**: suggest cue starts from vocal
  onsets for the user to accept or adjust. The user asked for Melisma to
  avoid speech recognition; this would be an explicit, reviewable
  suggestion, never automatic.
- **Line length warnings**: flag lines too long to read in their cue time
  (characters per second), with a one-click split.

## 2.2 Finding and understanding controls

- **One Look stack** (Part 1.2) with search: type "glow", "blur" or "red" to
  filter every control across stages.
- **Right-click any control**: *Reset*, *Pulse on beat…* (creates a Beat
  choreography slot), *Follow bass / mids / treble*, *Different per
  section*, *Find in Moved-by-audio*. Modulation starts from the thing you
  want to move, not from a separate page.
- **Why doesn't this do anything?** When a control currently has no visible
  effect, grey it and say why: "Hue needs Saturation", "Leak hue needs Light
  leak", "Hidden by 100% Cut-Paper", "Opacity is 0".
  `Tests/CompatMatrix.cpp` already computes exactly these relationships.
- **Readability guard indicator**: when the guard changes the lyric colour,
  show a small badge on Colour ("adjusted for contrast") with a toggle.
- **Before/after**: hold a key to see the look without the selected stage or
  effect.
- **Consistent units and names**: parameter IDs stay for compatibility, but
  every visible label should match the stage vocabulary (Medium, Light,
  Lens...).

## 2.3 Looks, presets and snapshots

- **Look gallery with live thumbnails** of your lyric in each look (the
  EffectGallery renderer already makes contact sheets); hover to preview
  full-size in the main preview.
- **Families and tags**: *Retro CRT*, *Paper & ink*, *Clean*, *Glitch*,
  *Organic*; filter by mood or energy.
- **Save partial looks**: save only a stage ("Lens: Worn VHS") and apply it
  on top of another look. Stages make looks composable.
- **Snapshot tools**: duplicate, "vary" (small random changes), copy one
  stage from another snapshot, compare two snapshots side by side.
- **Per-section snapshots**: with sections tagged, "Make a snapshot per
  section" writes Blend automation suggestions the user can drag into the
  DAW, or a Blend lane the plugin follows when the host has none.

## 2.4 Creative helpers

- **Macro knobs**: *Energy* (glow, shake, audio intensity, beat depth),
  *Grit* (noise, static, grain, roughness), *Warmth* (tint, grade warmth,
  hues), *Chaos* (Ransom, scatter, tumble, decode symbols). One knob moves
  several controls along a designed curve; each control stays editable.
- **Randomise with locks**: dice button per stage and for the whole look,
  with padlocks on stages you like. Randomisation respects the readability
  guard and the compatibility rules.
- **Recipes**: named combinations that show how to layer effects ("Neon
  graffiti": Ransom + CRT + glow + beat-pulsed size), applied as a starting
  point with a short "what's going on" note.
- **Palette helpers**: colour from album art (drop an image, extract two
  colours), complementary/analogous suggestions, contrast meter.
- **Beat & structure-aware motion**: a *Drop* marker on the timeline that
  triggers a one-shot (flash, zoom punch, tear transition) at that moment.
- **Safe areas and formats**: 16:9, 9:16, 1:1, 4:5 previews with platform
  safe-area guides; auto wrap already fits text to the frame.

## 2.5 Arrangement over the song

- **Timeline snapshot lane**: shows which snapshot is active and where
  transitions happen; drag a transition node's edges to set its length.
- **Blend lane**: shows the DAW's Blend automation; when there is none, the
  plugin can follow its own lane (drawn in the plugin), so arrangement works
  without touching host automation.
- **Transition previews**: hover a node to see a short loop of the
  transition; the amount slider stays in the node menu.

## 2.6 Feedback, speed and trust

- **Render cost meter**: a small indicator of how heavy the current look is,
  and which stage costs the most (the stages are now separate functions,
  so they can be timed individually).
- **Preview quality auto**: drop quality while scrubbing, restore when idle.
- **Clear export checklist** (codec, size, length, "bounce now"), and a
  post-export "open folder / play".
- **History panel**: named undo steps ("Glow 40% → 70%") with jump-to.

## 2.7 Onboarding and help

- First run follows Part 1.4.
- Each stage header has a one-line purpose and a "try this" suggestion.
- Short in-context tips when a combination is first used ("Cut-Paper is on:
  glow now lifts the cutouts off the page").

---

## 2.8 Roadmap

Sizes: S (a day or two), M (a week), L (several weeks).

**Phase A — Reorder and explain (mostly UI, no new rendering)**

1. Look stack with stages in render order; move Glow/Bloom/Shadow/Leak into
   Light, CRT texture into Lens, Watercolor/Cut-Paper into Medium,
   Repetition/Beat/Audio into Movement. **M**
2. "Why doesn't this do anything?" hints from the compatibility rules. **M**
3. Readability-guard badge and toggle. **S**
4. Right-click on any control: Pulse on beat / Follow band. **M**
5. Looks and Project menus replace Presets/Library/Save as/Templates. **M**
6. Control search. **S**

**Phase B — Timeline-centred arrangement**

7. Sections in the script (auto-suggested from repeats). **M**
8. Snapshot lane and Blend lane on the timeline. **L**
9. "Snapshot per section" and Drop markers. **M**

**Phase C — Creative helpers**

10. Look gallery with live thumbnails. **M**
11. Macro knobs (Energy, Grit, Warmth, Chaos). **M**
12. Randomise with locks; Vary snapshot. **M**
13. Per-word emphasis from the script. **M**
14. Palette from image; contrast meter. **S**
15. Partial looks (save/apply one stage). **M**

**Phase D — Output and polish**

16. Aspect-ratio formats with safe areas. **M**
17. Export checklist panel; render cost meter; history panel. **M**
18. Optional onset-based timing suggestions. **L**

Suggested first step: Phase A items 1–3. They change no rendering, make every
existing feature easier to find and understand, and set up the stage
vocabulary the rest of the plan builds on.


---

## Implementation status

| Plan item | Where it lives |
|---|---|
| Look stack in render order, stages, bypass dots, solo, badges | `DesignPanel` (home page), `LookControls.h` (`lookStages`, `lookPages`), `LookAdvice::interactionBadge` |
| One control registry (parameters in stack order) | `LookControls.h` (`lookControls`); `PluginProcessor::createParameterLayout` |
| Glow/Bloom/Shadow in Light, CRT in Lens, materials in Medium, modulators in Movement | `LookPage` / `LookStage` in `LookControls.h` |
| Dependency hints with one-click fixes | Removed at the user's request (too cluttered); the bypass dot switches an untouched effect on to try it |
| Readability guard badge and toggle, contrast meter | Colour page (`contrast_guard`, `LookAdvice::contrastOf`) |
| Before/after, solo | Before / after button or backslash key; Alt-click a stack dot (`PreviewOverride`) |
| Control search | Search field on the look stack |
| Right-click: reset, pulse on beat, follow band, different per section, find in Moved by audio | `DesignPanel::showControlMenu` |
| Looks and Project menus | Toolbar (`LookGallery`, `showProjectMenu`) |
| Look gallery with live thumbnails, tags, hover preview | `LookGallery`, `LookLibrary::tagsFor`, editor `hoverLook` |
| Recipes | `LookLibrary::recipes()` (Looks > Recipes) |
| Partial (stage) looks | `LookLibrary` stage looks (Looks > Stages, Save a stage...) |
| Macros (Energy, Grit, Chaos; Warmth removed) | Quick stage; `LookModifiers::applyMacros` |
| Randomise with locks, Vary | Look stack Randomise / Vary, per-stage Dice and Lock |
| Snapshot tools: duplicate, vary, copy stage, compare | Snapshot right-click menu (`PresetBlendBar::slotMenu`) |
| Sections in the script, suggested from repeats | Line menu > Section starts here; `suggestSections` |
| Per-word emphasis / hold / hide | Line menu > Mark a word; `LetterStyle` |
| Line length warnings and one-click split | "!" on script rows; `isHardToRead`, `balancedSplit` |
| Tap timing: count-in, metronome, tap button, tap words, nudge, snap to beat | Timeline header while armed; Tools menu |
| Timing from heard vocals (explicit suggestion) | Tools > Snap to the vocals heard (asks first); onset ticks on the timeline |
| Section band, snapshot lane, Blend lane (plugin lane mode), transition previews | `TimelineComponent` lanes; editor transition loop |
| Snapshot per section | Blend lane menu, control menu, Quick start step 5 (`makeSnapshotPerSection`) |
| Drop markers | Right-click the ruler; `LookModifiers::applyDrop` |
| Palette from image, contrast meter (harmony buttons removed), colour picker | Colour page (`PaletteTools`, `ColourPicker`) |
| Formats and safe areas | Preview frame menu (`FrameFormats`), export sizes follow |
| Render cost meter, auto preview quality | Preview header LOAD and Auto (`RenderCost`) |
| Export checklist, play after export | Export panel "Before you bounce", Play video |
| History panel | Removed at the user's request: the DAW's undo covers it |
| Guided first run | Quick start (`QuickStartPanel`), opens in new empty projects |
| Stage headers with purpose and "try this", in-context tips | Look stack stage headers and page "Try" lines; `LookAdvice::firstUseTips` |

> **Update:** the Blend lane exists only in the apps (Standalone). A plugin in a DAW has no Blend lane: Blend is the DAW's automation, and the plugin no longer has a "follow this lane" mode. Mentions of a plugin-mode Blend lane above are superseded.
