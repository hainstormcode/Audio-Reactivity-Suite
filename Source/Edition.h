#pragma once

// Two products are built from this code: Lyric Video Maker, and Audio
// Playground, the audio visualizer edition (no lyrics: no script, timing,
// timeline or word effects; the visualizers, the look polish around them,
// snapshots and the export engine). CMake defines LYRICVST_AUDIOLAB=1 for the
// Audio Playground targets. The code keeps the products' first names
// (LyricVST, AudioLab) for its targets, classes and file formats; nothing the
// user sees does.
#ifndef LYRICVST_AUDIOLAB
 #define LYRICVST_AUDIOLAB 0
#endif

namespace Edition
{
inline constexpr bool audioLab = LYRICVST_AUDIOLAB != 0;
// Timing Lab (the video app) is another edition, built from TimingLab/Source.
inline constexpr bool timingLab = false;
inline constexpr bool lyrics = !audioLab;
// Either product's name, which is also its library folder under Hainstorm/
// (looks in Presets/): preset banks carry both products' looks.
constexpr const char* productNameOf(bool audioLabEdition) { return audioLabEdition ? "Audio Playground" : "Lyric Video Maker"; }
constexpr const char* libraryFolderOf(bool audioLabEdition) { return productNameOf(audioLabEdition); }
// The short title: the editor's wordmark, the app window's title and the
// start of an export's file name.
constexpr const char* titleOf(bool audioLabEdition) { return audioLabEdition ? "AP" : "LVM"; }
// What the products were called before they were renamed. Projects, preset
// banks and libraries saved under these names still open.
constexpr const char* formerProductNameOf(bool audioLabEdition) { return audioLabEdition ? "audioLAB" : "lyricVST"; }
constexpr const char* formerLibraryFolderOf(bool audioLabEdition) { return audioLabEdition ? "audioLAB" : "LyricVST"; }
constexpr const char* projectExtensionOf(bool audioLabEdition) { return audioLabEdition ? ".audioplayground" : ".lyricvideo"; }
constexpr const char* formerProjectExtensionOf(bool audioLabEdition) { return audioLabEdition ? ".audiolab" : ".lyricvst"; }

inline constexpr const char* productName = productNameOf(audioLab);
inline constexpr const char* title = titleOf(audioLab);
inline constexpr const char* libraryFolder = libraryFolderOf(audioLab);
}
