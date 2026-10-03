# Beyond CRT: proposed Lyric Video Maker visual directions

Ink Bloom and Cut-Paper Stage are implemented; the remaining directions are
concepts only. Material blends default off. A shared Background / foreground
page now supplies the palette for CRT and both paper materials.

## Shared foreground and background

In Design, choose **Background / foreground**. Each colour has Hue, Saturation
and Value, with a live swatch and hex readout. With Saturation at zero, Value
0% is black and 100% is white. Set foreground Value to 0% and background Value
to 100% for black-on-white; reverse them for white-on-black. Typography Brightness
and Opacity still control effect strength, not the base colour.

Material percentages never select a different palette. White text on black
becomes white ink or white cutouts on black. Coloured palettes work the same way.
CRT light passes now describe foreground coverage: glow, bloom, shadows, noise,
scanlines and echoes keep visible contrast on either a light or dark background.
Vignette fades toward the chosen background, and letterbox bars use that colour.
Final Colour grade can still alter the finished palette intentionally. Existing
foreground Hue/Saturation automation IDs are retained and moved into this page.

## 1. Ink bloom

Letters soak into paper, feather at the edges, and separate into two pigment
colours. A word can arrive as a wet blot that resolves into readable type, then
leave a faint stain as the next cue takes over. An intimate, organic direction
for acoustic, soul, jazz, and ambient tracks.

Controls: absorb time, edge bleed, pigment separation, paper tooth, stain hold,
arrival direction. Bass can spread the ink; treble can roughen the wet edge.

Implemented in the **Ink Bloom** Design page, with an **Ink Bloom** factory look.
Start with that preset, or raise **Ink blend** on the new page. The factory look
explicitly selects navy on warm paper; the effect itself has no hard-coded
paper or ink colour. Ink hue and Bloom hue tint a coloured foreground; neutral
black, grey and white ink stay neutral. Ink hue 218 degrees preserves the base
hue (the original parameter ID/range is retained). Separation lets the accent
travel into the wet edges. At 100% blend, paper and ink replace the CRT surface (including its
glow, shadows and background). Camera framing, Colour grade, Vignette and
Letterbox still apply. At lower blends the existing look remains underneath.

Record cue timing to animate each arrival. Absorb time is capped at 65% of the
next-cue interval so one-word cues can still resolve. Untimed text and preset
thumbnails show settled ink; stopped playback holds the current cue's phase.
Stain hold fades only the immediately previous active lyric, not a history of
all words. Set it to zero for clean transitions. Audio bloom routes bass to
spread and treble to edge roughness, using the existing band sensitivities and
Intensity; zero disables audio modulation.

Edge bleed now creates a broad translucent watercolor wash that grows outward
as the cue soaks in, with soft capillary edges, uneven pigment density and faint
tide-line pooling. It stays faded rather than expanding an opaque text outline.
Absorb time sets the arrival and subsequent soaking speed; untimed text shows
the fully spread wash. The same appearance works as pale ink on dark paper.

Implementation: cached, cropped glyph distance fields, seeded flow-noise displacement,
stationary paper texture, and cue-relative reveal masks. This is a deterministic
diffusion-like material, not a fluid simulation. Preview and export share the
same cue context and material; preview quality changes sampling, not position,
spread or timing. New automation parameters follow all previously shipped IDs
and indices, and use the existing host gesture and preset/state paths.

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

Implemented in **Design > Cut-Paper Stage**, with a matching factory preset.
Raise Paper blend to replace the underlying look with individually posed word
cutouts. Cut roughness, Paper layers and Print offset add hand-cut edges, layered
relief/contact shadows and a misregistered second impression. Layout scatter
offsets and angles each word; long phrases wrap and scale to fit the stage.

Record cue timing for directional slide-and-tumble arrivals. Arrival time is
capped for short cues. Pose hold gives the movement a stop-motion cadence;
untimed words are settled. Audio nudge applies quantized bass movement and
treble flutter, respecting band sensitivities and Intensity. Zero disables it.
Paper grain is stationary. These cutouts and shadows follow the shared palette,
including black text on white or white cutouts on black. If both materials are
enabled, Cut-Paper Stage blends over Ink Bloom; at 100% it replaces it.

Implementation: cached glyph distance fields, seeded contour displacement,
independent word transforms, layered masks and deterministic cue-time poses.
Very large cues group adjacent words into at most 32 fragments to bound render
cost without dropping words. This is a procedural cutout stage, not a physics
simulation or a retained history of previous words.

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
Ink Bloom and Cut-Paper Stage are now shipped; this is not approval to implement the others yet.

The shared preview/export render context now supplies a cue index, timeline
time, elapsed cue time, next-cue interval, and previous active word. Extend that
context for any additional neighbours needed by future styles. Use it for
entrances, exits, persistence and stagger. Randomness must remain seeded;
export and preview must not rely on different frame histories.

New settings should have neutral/off defaults for existing projects, append
stable automation IDs, use existing host gesture attachments, and serialize into
presets and project state. Keep preview-quality changes limited to sampling cost,
not effect position/duration/intensity. Let each material use separate entrance,
hold and exit controls, plus explicit bass/mid/treble routing, amount and smoothing.
No new physics/resonance controls are needed for these initial implementations.
