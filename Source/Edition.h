#pragma once

// Two products are built from this code: lyricVST, and audioLAB, the audio
// visualizer edition (no lyrics: no script, timing, timeline or word effects;
// the visualizers, the look polish around them, snapshots and the export
// engine). CMake defines LYRICVST_AUDIOLAB=1 for the audioLAB targets.
#ifndef LYRICVST_AUDIOLAB
 #define LYRICVST_AUDIOLAB 0
#endif

namespace Edition
{
inline constexpr bool audioLab = LYRICVST_AUDIOLAB != 0;
inline constexpr bool lyrics = !audioLab;
// Shown in the editor and used for export file names.
inline constexpr const char* productName = audioLab ? "audioLAB" : "lyricVST";
// The library folder under Hainstorm/ (presets, templates, LUTs).
inline constexpr const char* libraryFolder = audioLab ? "audioLAB" : "LyricVST";
}
