# Lyric Video Maker style roadmap: new settings and visual ideas

This follows the first combiner stage (`59d4055`, **Design > Style mix**) and builds on the architecture in `RENDER_STYLES.md`.

Every item here follows the same rules as the shipped work:
- **continuous controls**, so snapshot nodes can blend them;
- **neutral defaults**, so existing projects don't change;
- **parameter IDs appended at the end**, so automation never shifts;
- **deterministic rendering** from cue time, seed and audio, so preview, seeking and export agree.

Sizes are rough: **S** is about a day, **M** a few days, **L** a week or more.

---

## 1. Fixes and gaps found while building the combiner

These are problems I ran into directly. They come first because they affect every look.

| # | Issue | Proposed setting / fix | Size |
|---|---|---|---|
| 1.1 | **Long CRT lines are clipped** at the frame edge. The regular text layer never wraps or shrinks (Cut-Paper and Posed layout already do). | **Fit to frame** (0–100%): shrink and wrap the centred CRT line into a safe area, using the same row logic as the shared layout. Default 0 keeps today's behaviour. | S |
| 1.2 | **Glow shows vertical stripes** at larger Glow / type sizes. Its 7×7 taps spread further apart as Glow rises, and stop overlapping. | Make glow radius independent of the tap spacing (multi-scale blur: blur a downsampled copy, as the ink stain now does), and add **Glow softness** so the radius is its own control rather than a side effect of Glow. | M |
| 1.3 | **Curvature only bends the CRT layer.** Materials line up with posed CRT glow only when CRT over materials is 100% or Curvature is 0. | Keep it as it is (it's physically right), but show a hint on the Style mix page when Posed layout + Paper are used with partial CRT over materials. | S |
| 1.4 | **Posed layout skips the text cache**, costing about +2.6 ms per preview frame. | Cache the text layer per stop-motion pose index: poses only change every *Pose hold* seconds, so most frames could reuse the layer. | M |
| 1.5 | **Ink doesn't follow Posed layout.** Ink always uses the centred single-field layout. | **Ink follows layout** (0–100%): per-word ink fields placed by the shared layout (the same data Cut-Paper uses), interpolated like the CRT words. | M |
| 1.6 | **CRT over materials skips RGB split** (too costly to sample materials three times per pixel). | Split in palette space on a downsampled copy of the material layer, or only at edges where the material coverage changes. | M |

---

## 2. New settings for existing systems

Small, high-value controls that extend what's already there.

### CRT texture
- **Static size** (grain scale of the snow) and **Static rate** (how many times a second the snow changes; currently fixed at 30). A slow rate gives a lazy, gritty VHS feel; a high rate gives a live broadcast. **S**
- **Static tint**: hue/saturation for coloured snow (green phosphor, amber monitor). **S**
- **Keep static off text** (0–100%): today the text mask strength is fixed at 80%. **S**
- **Scanline density** and **Scanline thickness**: the line count is currently tied to the frame height. **S**
- **Tube corners** (roundness) and **Bezel** colour/amount: frame the curved screen instead of fading to the background. **S**
- **Phosphor mask** (aperture grille / shadow mask / slot mask), visible when zoomed in. **M**
- **Roll / V-hold**: occasional vertical roll on onsets, seeded by cue. **S**

### Typography
- **Weight** (thicken/thin) and **Outline** (width, fill vs outline), using the glyph distance fields that already exist. **M**
- **Active word highlight**: for multi-word cues, lift or colour the word under the playhead when word timing exists. This is the start of a karaoke mode. **M**
- **Case** (as typed / UPPER / lower) and **Letter spacing** as true tracking, separate from the current horizontal-scale "Letter width". **S**

### Motion (shared layout)
- **Entrance style** and **Exit style** as weights rather than a menu: *slide* (today), *fade*, *scale*, *drop*, *type-on*. Several can be mixed, e.g. slide 60% + fade 40%. **M**
- **Exit direction** separate from arrival (today exits continue the arrival direction). **S**
- **Stagger order**: left-to-right, right-to-left, centre-out, random (seeded), as a continuous blend between orders. **S**
- **Hold drift**: slow float of settled words, audio-reactive. **S**

### Ink Bloom
- **Drip**: gravity runs on heavy pigment at the end of a word's hold. **M**
- **Salt texture**: crystalline blooms in the wash. **S**
- **Wet-on-wet with previous cue**: the new word bleeds into the previous word's stain (it only fades today). **M**

### Cut-Paper Stage
- **Paper colour per word** (from the palette's accents, seeded). **S**
- **Tape / pin** attachment marks on settled words. **S**
- **Tear-off exit**: words rip away rather than sliding. This is a new exit-style weight. **M**

### Palette
- **Two accent colours** (today only foreground/background plus derived hues), used by ink separation, print offset, neon sheath and particles. **S**
- **Perceptual blending** (OKLab) for all palette interpolation, so snapshot blends between hues don't pass through grey. **S**

---

## 3. New styles (modules), in suggested order

Each is a module on one axis of `RENDER_STYLES.md`, designed to mix with the existing ones.

### 3.1 Outline & trace (Glyph Form) — **M**
Letter contours draw themselves on, then fill.
- **Controls:** stroke width, trace duration, fill catch-up, dash length, taper, glow on the drawing tip.
- **Mixes:** Outline + Phosphor is a CRT vector display; + Ink is brush calligraphy writing itself; + Paper is a pencil sketch before the cutout drops in; + Posed layout is words drawn in their posed angles.
- **Implementation:** distance-field contour band with an arc-length-like reveal. Approximate with angle/position ordering around each word's bounds; true stroke order needs font outlines.

### 3.2 Particles: assemble & disperse (Glyph Form) — **L**
Words form from points and break apart on exit.
- **Controls:** density, point size and shape, assemble time, scatter distance, drift, links between nearby points, and **Particle material** (light / ink droplets / paper confetti).
- **Mixes:** with Ink, droplets bloom where they land; with Paper, confetti settles into cutouts; with CRT over materials, phosphor dots.
- **Implementation:** points sampled deterministically from the glyph fields, positions as closed-form functions of cue time (no simulation), drawn as sprites. Point count scales with preview quality; export runs at full density.

### 3.3 Neon tube (Material) — **M**
An emissive stroke with a white-hot core, coloured sheath and room glow.
- **Controls:** tube width, core heat, sheath hue (palette accent), flicker (audio or seeded), buzz-on entrance.
- **Mixes:** best with Outline; with Paper it becomes a lit sign on a paper wall; with Glow stains ink, neon light on watercolour.

### 3.4 VHS & Film (Lens & Signal) — **M**
Two signal modules alongside the CRT tube.
- **VHS:** tracking wobble, head-switch noise band, chroma smear, dropouts, tape-age amount.
- **Film:** gate weave, dust and scratches, halation, flicker, frame-rate step (12/18/24).
- **Mixes:** with Ink or Paper, a scanned art film; with CRT, a tape of a TV. Both apply over any material, like CRT over materials.

### 3.5 Chrome & Glass (Material) — **L**
Bevelled metal with moving light ribbons, and transparent refracting letters.
- **Controls:** bevel depth, roughness, reflection travel, iridescence (chrome); thickness, refraction, tint, dispersion (glass).
- **Mixes:** Glass refracts whatever surface is active (paper fibres, topographic lines, CRT static). Chrome reflects the palette gradient.
- **Implementation:** normals from the glyph distance field; procedural environment only (no ray tracing).

### 3.6 Topographic (Surface) — **M**
Contour-line terrain where the letters are the peaks.
- **Controls:** line spacing, elevation, erosion, sweep, relief light.
- **Mixes:** with Glass, lens-like letters over contours; with Ink, contours printed in pigment.

### 3.7 Projector room (Surface + Light) — **L**
Letters as windows onto moving light that spills onto a wall.

### 3.8 Spatial verse (Layout) — **L**
Previous cues stay in 2.5D depth and the camera glides between them. This needs neighbouring cues beyond the previous one, plus depth-of-field in Lens.

---

## 4. Snapshot-node transitions that reuse modules

| Transition | Built from | Size |
|---|---|---|
| **Morph** | Pure structural interpolation (already how Blend works for numeric fields); becomes explicit once layouts and forms interpolate | S |
| **Ink wash** | The Ink module's wet reveal, driven by transition progress instead of cue time | M |
| **Paper flip** | Cut-Paper exit applied to the whole frame as one sheet | M |
| **Assemble** | Particles: the outgoing look disperses, the incoming one assembles | L (after 3.2) |
| **Signal loss** | CRT channel variant: roll + VHS dropouts | S (after 3.4) |

---

## 5. Controls, modulation and presets

- **Modulation slots** on any continuous control: source (bass / mid / treble / onset / cue progress / LFO), amount, smoothing. This replaces the scattered per-effect "Audio" knobs and lets any combiner control move with the music, e.g. *bass → Posed layout* for words that jump into poses on hits. **M**
- **Style mix page grows into the module stack**: one row per active module with amount, mute and solo. The axis pages stay for detailed controls. **M**
- **Factory presets that show off mixes** (starting points, not separate styles):
  - *Glowing Paper*: Posed layout + Cut-Paper 60% + CRT over materials 100% + Glow.
  - *Broadcast Watercolour*: Ink 100% + CRT over materials 70% + Static.
  - *Stop-motion Phosphor*: Posed layout 100% + CRT, no paper.
  - *Halo Ink*: Ink + Glow stains ink.

  **S**
- **Cost meter**: estimate render cost from the active modules, next to the 6+ snapshot warning. **S**

---

## 6. Suggested order of work

1. Section 1 fixes: **Fit to frame**, **Glow softness**, the pose-indexed text cache, **Ink follows layout**.
2. Quick settings from section 2: static size/rate/tint, scanline density, entrance/exit style weights, exit direction, the two accent colours, OKLab blending.
3. **Outline & trace**, then **Neon**, the first new form and material, chosen for how many mixes they unlock.
4. **Modulation slots**, then showcase factory presets.
5. **VHS & Film**.
6. **Particles** and the **Assemble** transition.
7. **Chrome & Glass**, **Topographic**, then **Spatial verse** and **Projector room**.

Each step keeps the verification method used so far. With new controls at their defaults, a golden-frame comparison must show byte-identical output. New controls get tests for their effect, continuity (snapshot blending) and determinism.
