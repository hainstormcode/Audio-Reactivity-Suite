# Beyond CRT: proposed lyricVST visual directions

Concepts only; none of these effects are implemented by this document. Existing
looks and rendering defaults should remain unchanged when a new page is added.

## 1. Ink bloom

Letters soak into paper, feather at the edges, and separate into two pigment
colours. A word can arrive as a wet blot that resolves into readable type, then
leave a faint stain as the next cue takes over. An intimate, organic direction
for acoustic, soul, jazz, and ambient tracks.

Controls: absorb time, edge bleed, pigment separation, paper tooth, stain hold,
arrival direction. Bass can spread the ink; treble can roughen the wet edge.

Implementation: glyph coverage/distance fields, seeded flow-noise displacement,
layered paper texture, and cue-relative reveal masks. Start with a deterministic
diffusion-like appearance rather than an expensive full fluid simulation.

## 2. Spatial verse

Previous words remain as an arrangement of type in depth. The camera glides
through them toward the active phrase; a chorus can pull back to reveal the
whole verse as a sculpture. This makes the lyrics the scene rather than putting
lyrics over a scene. Good for cinematic electronic music, spoken word, and rap.

Controls: retained words, depth spacing, camera path, active-word scale, focus
falloff, chorus pullback. Audio nudges the camera or depth, not text readability.

Implementation: persistent cue identities, lightweight 2.5D glyph planes,
analytic camera paths and layered compositing. Requires access to neighbouring
cues, not just the current lyric string.

## 3. Cut-paper stage

Words are irregular paper cutouts, with rough edges, offset print colours and
small stop-motion jumps. They slide, pin, tumble, or stack into an editorial
layout. A different kind of tactile energy for indie, punk, hip-hop, and playful
pop; not a distressed filter over the existing CRT image.

Controls: cut roughness, paper layers, print offset, pose hold, layout density,
entrance direction. Transients can trigger a held pose instead of constant shake.

Implementation: seeded contour masks, glyph/word transforms, shadow layers,
quantized cue-time animation and simple deterministic layout templates.

## 4. Liquid chrome

Type feels like polished metal under moving ribbon lights. Letter edges bulge
on the bass, and thin reflections race across them on the highs. Allow pearl,
dark chrome, and iridescent finishes for futuristic club, hyperpop, and R&B looks.

Controls: bevel depth, roughness, reflection width, iridescence, surface ripple,
light travel. Keep a separate readable core so a strong material effect does not
erase the word.

Implementation: bevel normals derived from glyph distance fields, procedural
environment lighting and bounded normal displacement. First version can be a
2.5D material rather than full geometry/ray tracing.

## 5. Letters made of light

Luminous strokes trace the letter contours; afterimages hang briefly in space,
then peel away like ribbons. Move from elegant single-colour outline writing to
prismatic light trails without CRT scanlines. Suits trance, synth-pop and dreamier
music videos.

Controls: trace duration, fill catch-up, trail lifetime, ribbon drift, colour
travel, outline thickness. Treble can run a highlight along the contour.

Implementation: font outline paths with arc-length reveal; sample earlier
cue-relative transforms analytically for trails. Outline tracing is not the same
as handwriting; true pen-stroke writing would require stroke data or a separate
font workflow.

## 6. Constellation type

Letters assemble from particles, briefly resolve into a readable word, then
disperse into dust, sparks or stars. The next word can attract the remains of
the last. Useful for atmospheric pop, ambient and big cinematic transitions.

Controls: assembly direction, particle shape/density, readable hold, dispersal
spread, drift, particle links. Bass can push the cloud; treble can excite sparks.

Implementation: deterministic points sampled from glyph masks and closed-form
trajectories indexed by cue/particle IDs. Do not depend on how many preview frames
were previously rendered; seeking and offline export must produce the same state.

## 7. Negative-space projector

Words become windows cut into darkness. Colour, caustics or procedural scenery
move inside the letters, while projected light spills onto the surrounding
surface. Switch between a crisp magazine-cover look and an expansive light-room
look for house, techno, alt-pop and minimal arrangements.

Controls: interior pattern, aperture edge, projection length, light angle,
surface texture, spill softness. Bass moves the light; mids distort its interior.

Implementation: inverse/positive glyph masks, procedural interior materials,
directional shadow/light convolution and independently graded surroundings.

## 8. Topographic type

Words rise out of contour lines like islands on a map. Ridges ripple across the
surface and settle into legible letters; the rest of the frame can remain a quiet
field of lines. A distinctive direction for instrumental, experimental, ambient
and bass-heavy electronic music.

Controls: ridge spacing, elevation, contour thickness, erosion, sweep direction,
relief lighting. Bass raises the relief while high frequencies disturb fine lines.

Implementation: signed-distance glyph fields plus layered iso-contours, seeded
terrain displacement and normal-based shading. No requirement for a full mesh.

## Shared foundations and suggested first batch

Start with **Ink bloom**, **Spatial verse**, and **Cut-paper stage**: they offer
three clearly different visual languages rather than variants of one treatment.
This is a proposed order, not approval to implement them yet.

Before cue-based effects, extend the shared preview/export render context with
stable cue identity, cue start/duration, elapsed cue time, and neighbouring words.
Use that common context for entrances, exits, persistence and stagger. Define
seekable behaviour for untimed preview text. Randomness must be seeded; export
and preview must not rely on different frame histories.

New settings should have neutral/off defaults for existing projects, append
stable automation IDs, use existing host gesture attachments, and serialize into
presets and project state. Keep preview-quality changes limited to sampling cost,
not effect position/duration/intensity. Let each material use separate entrance,
hold and exit controls, plus explicit bass/mid/treble routing, amount and smoothing.
No new physics/resonance controls are needed for these initial implementations.
