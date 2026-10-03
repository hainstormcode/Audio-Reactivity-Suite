# Lyric Video Maker creative suite: 20 blendable visual ideas

These are ideas for making Lyric Video Maker a creative suite, where any style of lyric video can be built from flexible, blendable controls rather than fixed looks. They go beyond filters: the most distinctive ones react to **what the lyrics say and how the song is structured**, not only to audio levels.

Every idea is designed to be implemented within the current architecture, and each section says how.

---

## Part 1 — What makes these possible

These techniques already exist in the code, or are small extensions of it. The 20 ideas are built from them.

| Technique | What it is | Status |
|---|---|---|
| **Analytic time** | Every motion is a pure function of cue time, seed and audio. Any moment, *including past moments*, can be re-evaluated, which enables trails, memory and ghosting with no frame history. | In use (shared layout, ink, paper) |
| **Shared layout** | Word positions, angles and entrance/exit phases are computed once and drawn by any style. | Shipped (`StyleLayout`) |
| **Glyph distance fields** | Per-word signed distance to the letter edge. Gives outlines, growth, frost, bevels and reveals for free. | Shipped (`MaterialGlyphField`) |
| **Snapshot bank as a material** | Any snapshot's look can be rendered on demand, as transitions already do. A second look can therefore be *used inside* the first. | Shipped (transitions) |
| **Look layer** | Blend and snapshots change what renders without touching host parameters. New per-snapshot "moods" cost the DAW nothing. | Shipped (this session) |
| **Progressive discrete** | *New.* Discrete choices (font, character, pattern) become blendable by giving each letter a seeded threshold: as the amount rises from 0 to 1, letters switch one by one. A snapshot blend then becomes a gradual, letter-by-letter transformation. | Proposed, reusable everywhere |
| **Song map** | *New.* A small immutable summary of the whole script, rebuilt only when the script changes: each cue's text, time, duration, repetition count, word importance and colour/scene words. It rides in the render context alongside the previous-cue fields. | Proposed (infrastructure B) |
| **Tempo clock** | *New.* The host's BPM and beat position (PPQ), passed into the render context per block. Export already receives it per audio block. | Proposed (infrastructure C) |
| **Waveform window** | *New.* A short window of real samples at the frame time. It is deterministic in export, because the offline audio chunks are already queued with their frames. | Proposed (infrastructure D) |
| **Per-letter layout** | *New.* Extends the shared layout from words to letters, using JUCE glyph arrangements, so letters can be placed, rotated, stretched and drawn one at a time. | Proposed (infrastructure A) |

Rules every idea follows:
- continuous controls with neutral defaults;
- discrete choices turned into weights or seeded thresholds;
- deterministic output, identical between preview and export;
- preview quality changes the sampling cost only, never positions or timing.

Sizes are rough: **S** is about a day, **M** a few days, **L** a week or more.

---

## Part 2 — The 20 ideas

### 1. Synesthesia (words that recolour the world) — M
**What you see:** when a colour word is sung ("red", "gold", "blue", "midnight", "rose"), the palette flows toward that colour and slowly fades back. Scene words trigger matching atmosphere: "rain" brings rain streaks, "fire" warm embers and a hotter grade, "night" dims the background, "ocean" a slow wave distortion, "snow" drifting flakes.
**Why it's special:** the video visibly *listens to the words*, which no filter can do. It suits storytelling pop, folk and hip-hop imagery.
**Controls:**
- **Colour words** (0–100%), **Scene words** (0–100%);
- **Response** (how fast it arrives), **Memory** (how long it lingers), **Palette target** (foreground / background / accents weights);
- **Custom words**: user dictionary entries of the form "word → hue" in the Script panel.
**Blending:** amounts and memory interpolate. Two snapshots with different amounts give a partial reaction.
**Implementation:**
- **Song map:** a word list with hue, saturation and value, plus scene tags, detected per cue and per word.
- **Timing:** when each word starts comes from its time within the cue (or word-level cues after Split words).
- **Output:** a decaying palette offset in OKLab, plus scene-module amounts, both computed analytically from cue times. The same words always react the same way, so export matches preview.

### 2. Memory (the song remembers its past lines) — M
**What you see:** previous lines don't vanish. They settle into one of several memories, each a blendable weight:
- **Sediment:** old lines sink and compress into layered strata at the bottom of the frame, like geology. A verse becomes a visible stack of rock.
- **Scrapbook:** old words are cut out and pinned around the frame edges. The collage grows through the song.
- **Afterimages:** past lines recede into depth, dimmer and blurrier, as the camera moves on.
**Why it's special:** the lyric video gains a sense of *accumulated story*. By the last chorus the frame holds the whole song. It suits spoken word, rap, ballads, anything narrative.
**Controls:**
- **Memory amount** and **Lines remembered** (1–40);
- **Sediment / Scrapbook / Afterimage** weights;
- **Decay** and **Compression**;
- **Reset at section** (clears on long gaps, i.e. instrumental breaks).
**Blending:** mode weights crossfade per word position (analytic), so words migrate between memory styles.
**Implementation:** the song map supplies earlier cues. Each remembered word's destination is a seeded function of its cue index, and its motion from "active" to "remembered" runs from cue time. It reuses the shared layout and Cut-Paper materials (scrapbook) and depth fog (afterimage). Rendering cost is capped by *Lines remembered*.

### 3. Repetition awareness (the chorus evolves) — S
**What you see:** each time the same line comes back, it's treated differently. For example, the third "hold on" is bigger, brighter and more saturated than the first. Or the reverse, **generation loss**: each repeat looks like a photocopy of a photocopy, with more grain, skew and faded toner.
**Why it's special:** it honours song structure automatically. Choruses build without anyone animating them.
**Controls:**
- **Repeat response** (−100% degrade ↔ +100% intensify);
- per-repeat increments for **Size**, **Glow**, **Saturation**, **Echo** and **Grain**;
- **Count from** (whole song / per section).
**Blending:** fully continuous.
**Implementation:** the song map counts occurrences using normalised text (lowercase, no punctuation). The k-th occurrence is a modulation value that offsets existing controls through the look layer, so rendering code barely changes.

### 4. Melisma (held notes stretch the word) — M
**What you see:** when a singer holds a note, the word physically holds it too. The held vowel stretches horizontally ("sooooo") for as long as the cue lasts beyond its natural reading time, and wobbles with vibrato taken from the audio. It can also trail off into a ribbon of ink or light.
**Why it's special:** it turns vocal performance into typography. It suits R&B, gospel, soul, ballads, and any song with runs.
**Controls:**
- **Stretch amount**;
- **Stretch target** (last vowel / whole word / last letter);
- **Vibrato** (depth from treble/RMS), **Ribbon trail**, **Release snap** (spring back at cue end).
**Blending:** continuous stretch factors.
**Implementation:**
- **Letter layout:** per-letter layout (infrastructure A) scales one glyph's width with a curve based on elapsed time versus letter count.
- **Vibrato:** a seeded sinusoid, with amplitude driven by audio.
- **Ribbon:** a swept glyph-field band, drawn in any material.

### 5. Temperature (frost ↔ melt) — M
**What you see:** one bipolar control with a whole look on each side.
- **Cold side:** frost crystals grow inward from the letter edges while the line holds, and the frame's edges ice over.
- **Hot side:** letters soften, sag and drip, with heat haze rising above them. A long line on the hot side slowly melts; the next line arrives crisp.
**Why it's special:** a single blend axis between two strong moods, perfect for snapshots (a cold verse melting into a hot chorus).
**Controls:** **Temperature** (−100…+100), **Growth speed**, **Drip length**, **Haze**, **Crystal scale**, **Edge frost**.
**Blending:** it's literally one number.
**Implementation:**
- **Frost:** distance-field bands plus seeded fern-like noise, growing with elapsed time.
- **Melt:** a vertical displacement field per letter column (seeded drip columns), growing with elapsed/duration, then resampling the text layer.
- **Haze:** a time-seeded refraction of the region above the letters.

### 6. Portal type (letters are windows into another snapshot) — M
**What you see:** the inside of each letter shows a *different look*: another snapshot, rendered live. Your verse snapshot's words could be windows into your chorus look. As Blend approaches the chorus, the windows grow until they swallow the frame.
**Why it's special:** it uses the snapshot system as a material, which is unique to Lyric Video Maker. Transitions become "falling into the word".
**Controls:**
- **Portal amount**;
- **Portal look** (position in the snapshot bank, continuous, so it scrubs through the snapshots);
- **Window growth** (dilates the letters toward full frame);
- **Rim** (glow or paper edge around the window);
- **Parallax** (the inner look moves opposite the camera).
**Blending:** all continuous; the portal look position interpolates like Blend.
**Implementation:** render the second look with `renderLookImage` (as transitions do), then mask it with the text coverage or glyph field, dilated by *Window growth*. It costs a second render only while the amount is above 0.

### 7. Chronophotography (multiple exposures of motion) — S
**What you see:** moving words leave a trail of earlier poses, like a Marey photograph or stop-motion onion-skinning. Slides become fans of ghost words, tumbles become spirals, exits leave streaks.
**Why it's special:** it only needs *analytic time*. We evaluate the layout at earlier moments; nothing is stored. It pairs beautifully with Posed layout and the Cut-Paper exits.
**Controls:** **Exposures** (0–12), **Spacing** (seconds), **Decay**, **Colour drift** (hue per exposure), **Exposure material** (light / ink / paper weights).
**Blending:** the number of exposures is progressive discrete: the last exposure fades in as the value passes each integer.
**Implementation:** call `PosedLayout::stage` at `t − k·spacing` and draw each ghost with decaying alpha through the existing posed text path. Glyph fields are cached, so each exposure only costs drawing time.

### 8. Beat choreography (letters dance to the tempo) — M
**What you see:** letters hop, dip, lean or light up on beat subdivisions, like a step sequencer written in type. Patterns stay locked to the DAW's tempo and swing, so the text dances *on the grid*, not just to loudness.
**Why it's special:** the audio-level reactions today follow volume, not rhythm. This is musical motion. It suits hip-hop, house, K-pop, punk.
**Controls:**
- **Groove amount**;
- **Pattern** (morphable bank: bounce, wave, stomp, shuffle);
- **Subdivision** (1/4–1/16), **Swing**;
- **Letter phase** (the wave travels across the word), **Accent on downbeat**;
- **Target** weights (height / scale / rotation / glow).
**Blending:** patterns are stored as 16-step value curves, so morphing between two patterns is interpolating the curves.
**Implementation:**
- **Tempo clock:** BPM and PPQ in the render context, taken from the playhead in the editor and in `processBlock` per export chunk.
- **Motion:** per-letter layout offsets from the pattern curve evaluated at beat phase plus letter phase.

### 9. Director (automatic camera grammar) — S
**What you see:** each new line gets a *shot*:
- **Wide:** the whole line, drifting slowly.
- **Push-in:** the camera closes in on the most important word.
- **Dutch angle:** tilted for tension.
- **Whip pan:** a fast pan between lines.
- **Handheld:** a small, organic wobble.

Choices are seeded per cue from weights you set, and cuts can land on bar lines using the tempo clock.
**Why it's special:** instant music-video editing language without keyframing. It suits almost everything.
**Controls:** **Direction amount**, shot weights (**Wide / Push-in / Dutch / Whip / Handheld**), **Cut on bar**, **Intensity**, **Focus word** (follows word importance, idea 13).
**Blending:** weights and intensity interpolate; the shot for a given cue stays stable (seeded), and only how strongly it's applied blends.
**Implementation:** drives the existing camera zoom, rotation and pan as functions of cue index and elapsed time. It's mostly math on parameters that already exist, so it's among the easiest here.

### 10. Decode (mechanical and digital resolving) — M
**What you see:** before settling, each letter cycles through other characters:
- **Split-flap:** departure-board tiles flip with a mechanical cadence.
- **Terminal decode:** random glyphs resolve left to right, in a hacker-film style.
- **Slot reels:** letters spin vertically like a fruit machine and land.

Letters settle in a stagger, so the word "solves" itself on the beat.
**Why it's special:** tension and payoff on every line. It suits electronic, synthwave, industrial, and lyric reveals.
**Controls:** **Decode amount**, **Split-flap / Decode / Reel** weights, **Settle time**, **Stagger**, **Flip rate**, **Character set** (letters / digits / symbols weights), **Tile** (tile background for split-flap).
**Blending:** mechanism weights mix the rendering; *Decode amount* sets each letter's settle threshold (progressive discrete).
**Implementation:** per-letter layout, with a character substituted by `hash(cue, letter, floor(t·rate))` until the letter's settle time. Split-flap adds a folded tile, drawn as two half-rects with a cosine scale.

### 11. Ransom and Chaos type — M
**What you see:** each letter becomes a different cutout, with its own font, size, baseline, tilt and backing paper scrap, like a ransom note or zine collage. At low amounts, only a few letters rebel.
**Why it's special:** the progressive-discrete technique makes it animate beautifully. Blending between snapshots makes letters defect to chaos one at a time. It suits punk, riot grrrl, hyperpop, collage indie.
**Controls:** **Chaos**, **Font pool** (weights over the built-in and custom fonts), **Scale jitter**, **Baseline jitter**, **Tilt**, **Scrap backing** (paper tiles behind letters, palette accents), **Reshuffle** (per cue / per beat / frozen).
**Blending:** *Chaos* is each letter's switch threshold; jitters are continuous.
**Implementation:** per-letter layout; each glyph is drawn with a seeded font. Scraps are drawn as roughened rectangles with the existing Cut-Paper material, so they get its relief and grain for free.

### 12. Redacted (declassified lyrics) — M
**What you see:** the line appears as redaction bars. As each word is sung, its bar peels off, is scratched away, or is ripped like tape, revealing the word underneath. Unsung words stay censored. Styles blend: marker bars, masking tape, mosaic pixelation, and a "bleep" glitch block.
**Why it's special:** it turns timing into suspense. It suits political, confessional and explicit tracks, true-crime aesthetics and rap.
**Controls:** **Redaction amount**, **Marker / Tape / Mosaic / Bleep** weights, **Reveal** (per word timing / whole line / never), **Peel style** (slide / tear / fade), **Residue** (leftover marker texture).
**Blending:** all continuous.
**Implementation:** bars follow word bounds from the shared layout. Reveal progress comes from word timing within the cue (or word-level cues after Split words). Mosaic is a block-quantised resample of the text-layer region.

### 13. Emphasis intelligence (the video knows which words matter) — S
**What you see:** nothing by itself. It's a brain that other modules use. Every word gets an **importance** value from rules you weight:
- last word of the line;
- long words;
- repeated across the song;
- punctuation (!, ?);
- ALL CAPS;
- words you mark with *asterisks* in the script.

Important words can grow, glow, change colour, get annotated (idea 14), become the Director's focus (idea 9), or get the strongest beat accents (idea 8).
**Why it's special:** it gives every style automatic *hierarchy*, which makes lyric videos look designed rather than typed.
**Controls:** rule weights, **Emphasis amount**, and targets (**Scale / Glow / Colour / Weight**).
**Blending:** continuous.
**Implementation:** importance is computed in the song map, with no per-frame cost, and exposed as a per-word value to layout and materials.

### 14. Annotations (hand-drawn marks) — M
**What you see:** a hand draws marks onto the lyrics as they're sung:
- underlines under important words;
- circles around names;
- a strike-through on a word the singer contradicts;
- arrows linking two lines;
- highlighter swipes.

The marks wobble like real marker strokes and draw themselves on.
**Why it's special:** it adds a personal, diaristic voice. It suits indie, bedroom pop, acoustic and comedy.
**Controls:** **Marks amount**, **Underline / Circle / Strike / Highlight / Arrow** weights, **Draw speed**, **Wobble**, **Marker colour** (palette accent), **Target** (importance threshold / *marked* words only).
**Blending:** continuous.
**Implementation:** seeded wobbly paths generated around word bounds (with importance from idea 13), revealed by arc length with the draw-on progress, and drawn into the text layer so the CRT, ink or paper treatment applies.

### 15. Condensation (writing on a fogged window) — L
**What you see:** the whole frame is a misty pane of glass over a softly blurred scene. Each lyric is *wiped into the fog by a finger*, with streaks following the stroke and drips running down from the letters. After the line, the fog slowly breathes back over it.
**Why it's special:** it's intimate and cinematic, a clear visual story per line. It suits acoustic, sad pop, lo-fi and rainy-night R&B.
**Controls:** **Fog amount**, **Scene blur behind glass**, **Wipe speed**, **Stroke width**, **Drip**, **Re-fog time**, **Droplets** (bead size and density), **Breath** (fog pulses with RMS).
**Blending:** continuous.
**Implementation:**
- **Scene:** render the look (`renderLookImage`), then build a blurred copy with the multi-scale blur.
- **Fog:** a noise field plus droplet sprites (seeded).
- **Wipe:** a mask from the glyph field with a stroke-order reveal (projection along the writing direction, like Ink's front).
- **Drips:** vertical displacement below the letters.
- **Composite:** the wiped area shows the sharp scene.

### 16. Shadow theatre (a moving light casts the words) — M
**What you see:** a light source orbits the lyrics and throws long, soft shadows of the letters across a floor or wall in perspective, like a stage play or noir film. On bass hits the light swings; on a long note it slowly sets like a sun.
**Why it's special:** it adds depth and drama with a single light, no 3D engine needed. It suits cinematic, noir, ballads and trailers.
**Controls:** **Shadow theatre amount**, **Light angle**, **Light height**, **Orbit speed** (or beat-locked), **Shadow length**, **Softness**, **Floor / Wall** weights, **Light colour** (palette accent).
**Blending:** continuous.
**Implementation:** a low-resolution text coverage (like the stain field) is marched along the light direction (16–32 taps, fewer in preview) to get shadow density. Floor mode maps the region below the baseline through a simple perspective transform before marching.

### 17. Living letters (vines, roots and bloom) — L
**What you see:** while a line is held, tendrils grow out of the letter edges, curl into neighbouring words and bloom on bass hits. When the line leaves, the growth wilts and scatters as petals or seeds.
**Why it's special:** organic motion that grows over the duration of the line. It suits folk, cottagecore, spiritual music, spring songs.
**Controls:** **Growth amount**, **Growth rate**, **Branching**, **Curl**, **Bloom** (flower density on bass), **Wilt on exit**, and **Material** weights (vine / root / coral / frost-fern, shared with idea 5).
**Blending:** continuous. Branch count is progressive discrete.
**Implementation:** seeds are sampled from the glyph field's contour. Each tendril is a seeded curl-noise polyline, trimmed to its current length by elapsed time. Paths are cached per word and growth step, then drawn into the text layer with the active material.

### 18. Vibrating strings (the waveform is the baseline) — M
**What you see:** each line sits on a string drawn from the live audio waveform. The baseline bends, ripples and snaps with the actual sound, letters ride the string like beads, and the string itself can glow.
**Why it's special:** the typography physically *sounds*. It's very different from the band-level reactions. It suits math-rock, experimental, jazz, strings, any song with a distinctive timbre.
**Controls:** **String amount**, **Tension** (smoothing), **Amplitude**, **Draw string** (line visibility and glow), **Letter ride** (0 = letters stay put, 100 = fully on the string), **Frequency focus** (full / low / high band).
**Blending:** continuous.
**Implementation:** a waveform window (infrastructure D) is resampled to N points and smoothed by tension. Per-letter baseline offsets are sampled from it. Export reads the samples of the frame's own audio chunk, so it's deterministic.

### 19. Lyric highway (the words are painted on the road) — L
**What you see:** a road in perspective runs to a glowing horizon. Upcoming lines are painted ahead on the asphalt (or rail, runway or river), approach, and pass under the camera as they're sung, with road curves and hills that sway to the music.
**Why it's special:** a fully spatial music-video concept from the timeline alone: the whole song is the journey. It suits synthwave, driving songs, country, travel themes.
**Controls:**
- **Highway amount**;
- **Speed**, **Curvature** and **Hills** (audio-modulated);
- **Horizon glow**;
- **Surface** weights (road / rail / runway / water);
- **Lookahead lines**, **Camera height**.
**Blending:** continuous.
**Implementation:**
- **Painting:** upcoming cues from the song map are painted in order into a tall "road strip" text layer (CRT, ink or paper treatment applies).
- **Projection:** pixels below the horizon are inverse-projected into road coordinates to sample the strip, with fog toward the horizon.
- **Motion:** camera distance comes from cue time, so it's exact on seek.

### 20. Riso print studio (two-drum risograph) — M
**What you see:** the whole frame is printed like a zine on a risograph: two or three spot inks (fluorescent pink, blue, yellow), halftone or grain, overprint mixing where the inks overlap, and slight misregistration that shifts each cue as if the paper went through again.
**Why it's special:** it's the defining look of indie posters and album art, and it works on top of *every* other style. It suits indie, alt, lo-fi, art-school videos.
**Controls:**
- **Riso amount**;
- **Drum 1/2/3 colours** (palette accents), **Separation** (lyrics vs scene per drum);
- **Screen** (grain / halftone / line weights), **Dot size**;
- **Misregistration** and **Reshuffle per cue**;
- **Ink density**, **Paper tooth**.
**Blending:** continuous.
**Implementation:** a Lens & Signal stage after the look is rendered:
- **Separation:** luminance and text coverage are split into drum channels.
- **Screen:** each channel is thresholded against its screen pattern, which is stationary so it doesn't shimmer.
- **Registration:** drums are offset by seeded misregistration.
- **Overprint:** the inks are multiplied on paper.

---

## Part 3 — Style recipes (how presets would use this)

These are starting points, each built from the ideas above plus existing systems. Every one is just a set of numbers, so any two can be blended with snapshots.

| Style | Recipe |
|---|---|
| **Storyteller** (folk / spoken word) | Memory: Scrapbook 70% + Ink + Emphasis → Annotations |
| **Chorus Machine** (pop) | Repetition +60% + Director (push-in) + Beat choreography (bounce) |
| **Night Drive** (synthwave) | Lyric highway + CRT over materials + Synesthesia (colour words) |
| **Case File** (rap / true crime) | Redacted (tape) + Decode (terminal) + Director (dutch, whip) |
| **Rainy Window** (lo-fi / acoustic) | Condensation + Synesthesia (scene words: rain) + Temperature −20% |
| **Zine** (punk / indie) | Ransom 60% + Riso + Cut-Paper Posed layout |
| **Runs** (R&B / gospel) | Melisma + Glow + Chronophotography on exits |
| **Melt the Chorus** (snapshot blend) | Verse: Temperature −70% (frost) → Chorus: Temperature +80% (melt) |
| **Into the Word** (snapshot transition) | Portal type from the verse look into the chorus look, Window growth driven by Blend |
| **Garden** (cottagecore) | Living letters + Ink + Memory: Sediment |
| **Noir** (cinematic) | Shadow theatre + Film grain + Director (wide, slow push) |
| **String Theory** (experimental) | Vibrating strings + Chronophotography + CRT |

---

## Part 4 — Suggested implementation order

1. **Shared infrastructure A–C:** per-letter layout, song map, tempo clock. Almost every idea depends on at least one.
2. **Fast, high-impact ideas:** Director (9), Emphasis (13), Repetition (3), Chronophotography (7), Synesthesia colour words (1).
3. **Letter-level motion:** Decode (10), Ransom (11), Melisma (4), Beat choreography (8).
4. **Timing-driven ideas:** Redacted (12), Annotations (14), Memory (2).
5. **Scene passes:** Riso (20), Shadow theatre (16), Temperature (5), Portal type (6).
6. **Largest pieces:** Condensation (15), Living letters (17), Vibrating strings (18, needs infrastructure D), Lyric highway (19).

Every step keeps the verification method used so far:
- output byte-identical with new controls at their defaults (golden frames);
- tests for each control's visible effect, snapshot blending continuity, and determinism across seeks and export.
