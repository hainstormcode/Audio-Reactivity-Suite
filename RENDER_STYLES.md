# Lyric Video Maker render styles: a mixable, blendable style system

This is a design proposal. Apart from the "Today" notes and the first combiner stage below, nothing here is implemented yet.

**Implemented so far (Design > Style mix):** the Layout & Motion axis is a shared module (`StyleLayout`). Three combiner controls exist, all continuous and snapshot-blendable:
- **Posed layout** puts CRT lyrics into the Cut-Paper staging (Layout axis × Phosphor material);
- **CRT over materials** puts the CRT tube over Ink/Paper (Lens axis × any material);
- **Glow stains ink** turns CRT emission into ink wetness (Phosphor × Ink).

The goal is maximum customisability without a pile of unrelated presets. Every look should be built from **modules that share one render contract**, so they:

1. **mix**: several can run at once, and they influence each other through shared data, rather than being stacked as separate finished images;
2. **blend**: every control is a continuous number, so snapshot nodes can travel from any combination to any other, the way Blend already moves between snapshots.

---

## 1. Why the current styles don't mix yet

Today there are three systems, and each one owns the whole picture:

| System | What it actually contains |
|---|---|
| **CRT** | Text raster → shadow/glow/bloom light → CRT signal (warp, scanlines, RGB split, noise, static) → background → grade |
| **Ink Bloom** | Glyph distance field → reveal/soak motion → watercolour pigment → paper surface |
| **Cut-Paper Stage** | Word layout and stop-motion poses → cutout edges and relief → paper surface |

They combine only through final-image crossfades (`inkAmount`, `cutAmount`). Cut-Paper's posed layout can't move CRT text, CRT scanlines can't sit on paper, and Ink can't soak into glowing phosphor. Each is several ideas fused into one block.

The proposal: split every style along the **same axes**, and have each axis read and write **shared buffers**. A "style" then becomes a combination of modules, and any module can be combined with any other.

---

## 2. The shared render contract

Every frame passes through fixed stages. Each stage reads the shared data below and adds to it. Modules never render a whole independent picture.

### Shared data (per frame)

| Buffer / value | Meaning | Produced by | Used by |
|---|---|---|---|
| **Cue context** | active/previous/next cue, elapsed, duration, timeline time | host timeline (exists: `LyricRenderContext`) | everything time-based |
| **Modulation bus** | bass, mid, treble, RMS, onset, cue progress, 2 LFOs, beat phase | analyzer + timeline | any continuous control |
| **Word instances** | per word: glyph field, 2D/2.5D transform, depth, opacity, age, seed, entrance/exit phase | Layout & Motion | Glyph Form, Material, Lens |
| **Glyph field** | signed distance to the letter edge (cached per word, exists: `MaterialGlyphField`) | Glyph cache | Form, Material |
| **Coverage** | how much each pixel is "letter" (0–1) after Form | Glyph Form | Material, Surface, Light |
| **Height / normal** | surface relief of letters and substrate | Form, Material, Surface | Light, Lens (refraction) |
| **Albedo / pigment** | colour laid down (ink, paper, paint, chrome base) | Material, Surface | final composite |
| **Emission** | light given off (phosphor, neon, light-trace) | Material, Light | Light spill, Lens bloom, other materials (see §4) |
| **Wetness / heat** | generic "energy" field that materials can react to | Material, Surface, audio | Material, Lens |
| **Palette** | foreground, background, 2 accents, in perceptual space | Palette page (exists, extended) | all colour decisions |
| **Depth** | per-pixel distance from the camera | Layout (2.5D) | Lens (focus), fog |

The contract is what makes mixing meaningful. Ink doesn't need to know that CRT exists: it reads **Emission**, and CRT happens to write to it.

### Fixed stage order

```
Layout & Motion ─► Glyph Form ─► Material ─► Surface / Environment ─► Light ─► Lens & Signal ─► Grade & Frame
       (where)          (shape)      (what it's made of)   (what's behind)     (how it's lit)   (how it's filmed)   (finish)
```

Within a stage, several modules can be active at once, each with an **amount** (0–1). How their outputs combine depends on the buffer:

- **transforms** (Layout): weighted average of each word's transform, so words physically travel between layouts;
- **fields** (coverage, height, wetness): weighted combination, with a per-module *combine mode* (mix, max, multiply, add);
- **colour** (albedo, emission): perceptual-space mix (OKLab) for albedo, additive for emission.

---

## 3. The style catalogue, by axis

Every module lists what it reads (R) and writes (W). "Today" marks things that already exist and would be split out of the current systems.

### Axis A — Layout & Motion (where the words are)

Writes per-word transforms, depth, entrance/exit phase. Continuous weights mean words **interpolate their positions** between layouts, so a snapshot node can "fly" words from a centred line into a scattered wall.

| Module | Description | Key controls |
|---|---|---|
| **Centre stack** *(Today: CRT/Ink layout)* | Current centred lines | line spacing, alignment, safe area |
| **Posed cutouts** *(Today: Cut-Paper)* | Scatter, tilt, stop-motion poses, directional arrival/exit | scatter, pose hold, arrival angle, tumble |
| **Spatial verse** | Previous cues stay in 2.5D depth; the camera glides to the active phrase | retained cues, depth spacing, camera path, pull-back |
| **Karaoke line** | Whole line visible, active word highlighted/lifted | lift, highlight width, lookahead |
| **Typewriter / ticker** | Characters appear at a rate; line scrolls | chars per second, cursor, scroll speed |
| **Orbit / ring** | Words arranged on a circle or spiral, rotating on the beat | radius, twist, beat lock |
| **Word wall** | Grid of recent words; active one scales up | grid density, history length, emphasis |
| **Kinetic emphasis** | Per-word scale/weight driven by audio or manual emphasis marks | emphasis source, overshoot, spring |

Shared motion controls (every layout): **entrance**, **hold**, **exit** curves, stagger, and direction. The exit behaviour added this session (cutouts leave the way they came in) becomes a generic exit mode usable by any layout.

### Axis B — Glyph Form (the shape of each letter)

Reads the glyph field; writes coverage and height. Forms blend by morphing distance-field thresholds and bands, not by crossfading images.

| Module | Description | Key controls |
|---|---|---|
| **Solid** *(Today)* | Filled letter | weight (dilate/erode), softness |
| **Outline / trace** | Contour line drawn on over time ("letters of light") | stroke width, trace progress, dash, taper |
| **Cut edge** *(Today: Cut-Paper roughness)* | Irregular, hand-cut contour | roughness, grain scale |
| **Particles** | Letter built from points that assemble and disperse | density, point shape, assemble/scatter, drift |
| **Halftone / dot** | Letter as a dot screen | cell size, angle, dot shape |
| **LED / pixel matrix** | Letter quantised to a grid of lamps | grid size, gap, lamp roundness |
| **Stitch / thread** | Satin-stitch fill following the letter direction | stitch length, angle, fray |
| **Carve / emboss** | Letter as relief (height only, no fill) | depth, bevel, direction |

Because the output is *coverage + height*, forms combine naturally. For example, **Outline 0.6 + Particles 0.4** gives a traced outline shedding sparks.

### Axis C — Material (what the letters are made of)

Reads coverage, height, emission and wetness; writes albedo, emission and wetness.

| Module | Description | Interacts via |
|---|---|---|
| **Phosphor** *(Today: CRT text light)* | Letters emit light, with glow falloff | W: emission |
| **Ink** *(Today: Ink Bloom)* | Pigment soaks outward over time, separating into two tones | R: wetness, emission; W: albedo, wetness |
| **Paper cutout** *(Today: Cut-Paper layers)* | Stacked paper layers with contact shadow and print offset | W: albedo, height |
| **Chrome / metal** | Bevelled reflective surface with moving light ribbons | R: height, environment; W: albedo, emission (highlights) |
| **Glass** | Transparent letters that refract and tint what's behind | R: height, surface; W: albedo (refracted) |
| **Neon tube** | Emissive stroke with a hot core and coloured sheath; flicker | R: form (outline); W: emission |
| **Chalk / pastel** | Dusty, grainy strokes that catch on the surface texture | R: surface height; W: albedo |
| **Paint / gouache** | Thick opaque paint with brush direction and impasto | W: albedo, height |
| **Fire / heat** | Letters burn in or out; heat distortion | W: emission, heat → Lens |
| **Liquid** | Letters as fluid surface: ripples on bass, drips on exit | W: height, wetness |

### Axis D — Surface / Environment (what's behind and around)

Writes background albedo, height, emission and depth.

| Module | Description |
|---|---|
| **Void / flat** *(Today: palette background)* | Solid background colour |
| **Gradient** *(Today)* | Two-colour angled gradient |
| **Screen glass** *(Today: part of CRT)* | Curved tube face with phosphor mask and reflections |
| **Paper** *(Today: Ink/Cut-Paper paper)* | Fibre, tooth, grain; can be wet |
| **Topographic** | Contour lines; the letters rise as terrain |
| **Projector room** | Letters as windows; light and caustics spill onto a wall |
| **Sky / field** | Procedural clouds, stars, dust, fog layers with parallax |
| **Fabric / canvas** | Woven texture that paint and stitch catch on |
| **Water surface** | Reflective plane under the text, rippling with bass |

### Axis E — Light

Reads emission, height and normals; writes emission and spill.

| Module | Description |
|---|---|
| **Glow & bloom** *(Today)* | Blur-based light spread from emission |
| **Drop / contact shadow** *(Today: shadow + paper contact shadow)* | Offset or relief-based shadow |
| **Key light** | Directional light shading anything with height (chrome, emboss, paint, paper) |
| **Light leak** *(Today)* | Corner leaks |
| **Volumetric rays** | God rays from bright emission through fog |
| **Caustics** | Light patterns from glass/liquid onto the surface |

### Axis F — Lens & Signal (how it's filmed or transmitted)

Post-image modules. Most exist today inside CRT and would move here, so they can apply to *any* material.

| Module | Description |
|---|---|
| **CRT tube** *(Today)* | Warp, scanlines, mask, flicker |
| **Analogue signal** *(Today: noise, static, RGB split)* | Noise, static snow (now random per frame), chroma bleed |
| **VHS** | Tracking wobble, head-switch noise, tape dropouts, colour smear |
| **Film** *(Today: film grain)* | Grain, gate weave, dust, halation, flicker |
| **Glitch / datamosh** | Block displacement, frame smearing, bit-crush colour |
| **Print** | Halftone screen, misregistration, paper show-through (whole image) |
| **Lens** | Depth of field (uses depth), chromatic aberration, anamorphic streaks, vignette |
| **Camera** *(Today: zoom, rotation, shake)* | Framing, handheld motion, beat punch-in |
| **Dither / posterise** | Limited palettes, ordered or error-diffusion dithering |

### Axis G — Grade & Frame

*(Today: colour grade, tint, vignette, letterbox.)* Adds LUT-style looks, split toning, and aspect/safe-area framing.

---

## 4. Mixing: modules that react to each other

These are **interactions through shared buffers**, not special cases. Each one falls out of the contract once both modules exist.

| Combination | What happens | Mechanism |
|---|---|---|
| **Phosphor + Ink** | Glowing letters stain the paper: glow becomes a soft pigment halo that soaks outward | Ink reads Emission as extra wetness |
| **Ink + CRT tube** | A watercolour page seen through a TV: scanlines and warp over wet pigment | Lens runs after Material; no special code |
| **Paper cutout + Phosphor** | Glowing paper: cutouts backlit, light leaking around their edges | Paper writes height; Light uses height for rim light from emission |
| **Particles + Ink** | Words assemble from ink droplets that land and bloom | Particle form feeds coverage and wetness at each landing point |
| **Particles + Paper** | Confetti that settles into cut-paper letters | Form = particles, Material = paper, Layout = posed |
| **Particles + Phosphor + CRT** | Phosphor dots resolving into text on a tube | Form × Material × Lens |
| **Outline + Neon** | Hand-traced neon signs that flicker on | Form trace progress drives the emissive stroke |
| **Outline + Ink** | Brush calligraphy writing itself | Trace progress becomes ink deposit order |
| **Chrome + Environment** | Metal letters reflecting whatever background is active | Chrome samples Surface albedo/emission |
| **Glass + Topographic** | Lens-like letters magnifying contour lines | Glass refracts Surface using letter height |
| **Fire + Paper** | Letters burn in, leaving charred paper edges on exit | Fire writes heat; Paper darkens where heat was high |
| **Liquid + Ink** | Bass ripples push the wet ink around | Liquid writes wetness and height; Ink diffuses along it |
| **Spatial verse + Lens DOF** | Old lyrics fall out of focus in depth | Layout writes depth; Lens blurs by depth |
| **Any layout + any exit** | e.g. CRT text flies off like cutouts; ink words dissolve like particles | Exit is part of Layout & Motion, shared by all |

Audio lands on the same bus for every module. Any continuous control can take a **modulation slot** (source, amount, smoothing, polarity). Examples: "bass → ink spread", "onset → particle scatter", "treble → neon flicker".

---

## 5. Blending with snapshot nodes

Snapshots already interpolate every numeric field. The module system keeps this working by following four rules.

1. **Everything is a weight.** There are no dropdowns for "style". Each module has an amount, and "switching" style means one amount going down while another goes up. A snapshot with only Ink and one with only Neon blend into a state where both are partially present, and the shared buffers make the in-between coherent (a glowing stain), not a double exposure.
2. **Structure interpolates.** Layout blends per-word transforms, so words travel. Glyph Form blends distance-field bands, so solid letters morph into outlines. Colour blends in perceptual space, so hues don't pass through grey. Cameras blend position and zoom.
3. **Only truly discrete things cross-dissolve.** Font face, text content, and grid/cell counts where fractional values are meaningless use the existing dissolve fallback, as fonts already do today.
4. **Time stays exact.** Every module is a pure function of cue context, timeline time, seed and audio, with no frame history. Scrubbing, preview and export stay identical, as they are today.

### New snapshot-node transitions this enables

The existing **Blend**, **Weighted swipe** and **CRT channel** remain. With shared modules, transitions can reuse them for a few frames:

| Transition | Idea |
|---|---|
| **Morph** | Pure structural interpolation (rule 2): the default when both snapshots use compatible modules |
| **Ink wash** | The outgoing look soaks away through a wet wash into the incoming one |
| **Paper flip** | The frame tears or turns like a page |
| **Assemble** | The outgoing letters scatter into particles that reassemble as the incoming look |
| **Burn** | The outgoing look chars away from the edges |

---

## 6. Controls and UI

- **Design page per axis** (Layout, Form, Material, Surface, Light, Lens, Grade), each showing its active modules as a small stack with amount sliders and mute/solo.
- **Module presets** save one module's settings, for example "Wet navy ink". Look presets and snapshots save everything, as they do now.
- **Modulation slots** show beside any continuous control ("⤳ bass 40%").
- **Complexity budget meter** in the help area, like the 6+ snapshot warning, estimates render cost from active modules.

---

## 7. Implementation notes

- **Refactor first, with no visual change.** Split today's CRT, Ink Bloom and Cut-Paper into modules along these axes behind the contract, and prove byte-identical output with the golden-frame harness used for the audit work. This alone lets Cut-Paper's layout move CRT text and puts CRT scanlines on paper.
- **Keep automation stable.** Every module's parameters are appended with stable IDs, as creative effects are today. Old projects map to "Centre stack + Solid + Phosphor + Screen glass + CRT tube" (the current CRT) with neutral new modules.
- **Cost control.** The glyph-field cache is shared, and only modules with amount > 0 run. Preview quality affects sampling density, never position or timing, which is the existing rule. Heavy modules (particles, refraction, volumetrics) get a quality-scaled sample count so the preview stays responsive. At full preview quality or export they run at full density.
- **Determinism.** Seeds come from cue index, word index and frame time, never from how many frames were drawn, which is the existing rule.

### Suggested order

1. Contract and refactor of the existing three systems into modules (no visual change).
2. Layout interpolation and the generic entrance/exit system (unlocks cross-style motion).
3. Glyph Form: Outline/trace and Particles (the two that multiply the most combinations).
4. Materials: Neon, Chrome and Glass (use the new height/emission buffers).
5. Surfaces: Topographic and Projector room. Lens: VHS and Film.
6. Morph, Ink wash and Assemble transitions.
7. Spatial verse (needs depth and neighbouring cues; the largest single piece).
