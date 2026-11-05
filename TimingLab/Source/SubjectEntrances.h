#pragma once

#include <juce_graphics/juce_graphics.h>
#include "TimingSnapshot.h"

// Ten transitions for a subject (a cut-out: a masked subject, transparent
// around it) entering the video, each for one kind of scene. Each works on
// the subject's silhouette (its alpha): from nothing at its start to the
// picture given, exactly, at its end.
//
// - Chalk outline: a crime-scene chalk line traces the silhouette around
//   from its top, then the subject fills in from the line inward, chalk dust
//   at the moving edge, the line fading as it finishes. Noir, true crime.
// - Thermal cool-down: it shows first on a heat camera (an iron palette of
//   its brightness, warmest at its core, shimmering, a heat halo around it)
//   and cools from its edges inward into its colours. A hunter's view.
// - Silkscreen pull: a pop-art screen print. A paper card of its shape, then
//   yellow, magenta and cyan halftone inks pulled across it one at a time
//   (the squeegee's way), each sliding into register, then the photograph.
// - Rotoscope sketch: a pencil sketch of its edges that boils (redrawn on
//   twos, wobbling), coloured in with hatching in flat posterised colour, then
//   the real picture. The 80s rotoscoped music video.
// - Shard reassembly: it is in glass shards (Voronoi pieces) that fly in from
//   the way it comes, tumbling, and lock into place; each seam flashes as its
//   shard lands, and the seams heal last. A mirror; a villain re-forming.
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
//
// `amount` (0..1, 1 by default) and `direction` (degrees: 0 it comes from the
// left, 90 from the top) shape each, as its strength names say. Everything
// depends only on the picture, how far along it is and `time` (timeline
// seconds: the sketch's boil, the smoke's curl), so seeking and the export agree.
namespace SubjectEntrances
{
bool handles(TransitionKind kind);
juce::Image render(TransitionKind kind, const juce::Image& subject, float progress, float amount, float direction, double time,
                   int threads);
}
