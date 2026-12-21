#pragma once

#include <juce_graphics/juce_graphics.h>
#include "TimingSnapshot.h"

// Twenty-four transitions for a subject (a cut-out: a masked subject, transparent
// around it) entering the video, each for one kind of scene. Each works on
// the subject's silhouette (its alpha): from nothing at its start to the
// picture given, exactly, at its end.
//
// - Chalk outline: a crime-scene chalk line traces the silhouette around
//   from its top, then the subject fills in from the line inward, chalk dust
//   at the moving edge, the line fading as it finishes. Noir, true crime.
// - Silkscreen pull: a pop-art screen print. A paper card of its shape, then
//   yellow, magenta and cyan halftone inks pulled across it one at a time
//   (the squeegee's way), each sliding into register, then the photograph.
// - Rotoscope sketch: a pencil sketch of its edges that boils (redrawn on
//   twos, wobbling), coloured in with hatching in flat posterised colour, then
//   the real picture. The 80s rotoscoped music video.
// - Smoke conjuring: curling smoke rises around it and condenses into it from
//   its feet and its core outward, the wisps thinning away. A genie, a demon.
// - Pixel-sort drip: its columns drip down from its top, their pixels sorted
//   by brightness in runs that shorten until the picture is itself. Glitch art.
// - Neon ignition: its outline is a neon tube that buzzes on section by
//   section (stuttering), glowing around it, then lights it from within like
//   a lightbox, the tube dimming to nothing. Night, synthwave.
// - Stained glass dawn: it is leaded stained glass (panes of its own colours),
//   dark until light passes behind it pane by pane the way it comes, rays in
//   the glass; then the panes clear into the photograph and the lead goes.
// - Chronophotograph: it arrives the way it comes in sepia stroboscopic
//   exposures (Muybridge, Marey), each left behind where the strobe caught
//   it, then the exposures collapse into it as its colour returns. Dancers,
//   athletes.
// - Hologram projection: beamed up from an emitter at its feet in a cone of
//   light, scanned in from the bottom as cyan scanlines behind a bright scan
//   front, flickering, rows jumping sideways, the red out of step; then
//   solid. Sci-fi calls.
// - Rorschach blot: an ink blot pressed in half spreads from its middle line,
//   mirrored, pooling dark at its edges; then it resolves into the subject,
//   the mirrored half drawing back. Psychological thrillers.
// - Terminal type-in: typed in as green phosphor characters (a 5 by 7 font,
//   darker to lighter for its shades) row after row behind a block cursor;
//   then each character gives way to the picture. Hackers, computers.
// - Film burn: a hole burns open in the celluloid from deep inside it, its
//   edge glowing white, orange, then charred; it shows through, warm and
//   flickering, until the frame steadies. Old film, memories.
// - Polaroid develop: on an instant photo's card, it develops from murky
//   olive through a cold ghost to warm colour, the chemicals spreading
//   unevenly; then the card goes. Flashbacks.
// - Cross-stitch: on aida cloth of its shape, stitched in its colours row by
//   row up from its feet, each X's legs one after the other; then the
//   stitches settle into the picture. Cosy, handmade.
// - Ransom-note collage: scraps torn from magazines, each printed its own
//   way, slap onto it at angles, some taped down, then flatten into it. Zines,
//   punk, kidnap thrillers.
// - Blueprint drafting: on blueprint paper, construction lines, compass arcs,
//   dimension lines and a title block, its outline and section hatching; then
//   the blue drains as the lines become its edges. Heists, engineering.
// - Ferrofluid swarm: iron filings rush in along field lines round its
//   outline, spike into a crown and melt into glossy fluid that thins into
//   it. Sci-fi, horror, bass drops.
// - Shatter reassembly: mirror shards spin in from every side, glinting and
//   showing a wrong reflection, lock together, cracks glowing, then heal.
// - VHS tape eat: warped, crinkled tape, colour bleeding, a tracking bar,
//   head-switching smear, dropouts and snow, until it locks in. Found footage.
// - Paper marbling: ink drops of its colours bloom on water and are combed,
//   printed onto paper, then unwind into it. Art house, dreams.
// - Lightning strike: arcs crawl over its edge, strikes flash it white and
//   burn Lichtenberg figures into it. Power-ups, drops, superheroes.
// - Frost bloom: ice crystals branch in from its edges to a frosted pane,
//   then it thaws from inside, meltwater beads running. Winter, the cold.
// - Liquid chrome: a pool of mercury rises up it, rippling and reflecting,
//   then turns into its skin. Robots, futurism, cold glamour.
// - Thermal bloom: through a heat camera, heat spreading from its core under
//   sensor noise and a spot meter, then real. Surveillance, hunters.
//
// On a clip's end (to nothing) each plays in reverse: the subject leaves the
// way it would have come.
//
// `amount` (0..1, 1 by default) and `direction` (degrees: 0 it comes from the
// left, 90 from the top) shape each, as its strength names say. Everything
// depends only on the picture, how far along it is and `time` (timeline
// seconds: the sketch's boil, the smoke's curl), so seeking and the export agree.
namespace SubjectEntrances
{
bool handles(TransitionKind kind);
// Whether it is made to draw past the subject's mask: what it adds around
// the subject is its design (Chronophotograph's trailing exposures, the
// Polaroid's card, Smoke's wisps, Neon's glow, the Hologram's beam and
// glitches, Film burn's glowing rim, Rorschach's ink, the collage's scraps,
// the blueprint's sheet, the ferrofluid's filings and spikes, the shards,
// the lightning's arcs and bolts, the mercury's pool, the heat camera's
// halo and marks), while the subject's
// own picture stays where its mask is. The others are kept to the mask on a
// cut-out (their edges boil, block or drip out of it: the subject's edge
// spreading, not something added).
bool drawsPastMask(TransitionKind kind);
// `colours`: the transition's own (TimingNames::transitionColours: Silkscreen's
// inks and paper, the chalk, the tube...); transparent slots keep the kind's.
juce::Image render(TransitionKind kind, const juce::Image& subject, float progress, float amount, float direction, double time,
                   int threads, const TimingNames::TransitionPalette& colours = {});
}
