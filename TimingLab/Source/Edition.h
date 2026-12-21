#pragma once

// Timing Lab: the suite's video app (TIMING_LAB.md). Its code began as a copy
// of Lyric Video Maker's and is built on its own (TimingLab/CMakeLists.txt):
// an app only, no plug-in. The code keeps the first names of the classes it
// was copied from (LyricVSTAudioProcessor, ...); nothing the user sees does.
//
// The helpers below take `audioLabEdition` as Lyric Video Maker's do, so the
// copied code reads the same: `false` is Timing Lab itself, `true` is Audio
// Playground (only preset banks name it: they carry the suite's looks).
#ifndef LYRICVST_AUDIOLAB
 #define LYRICVST_AUDIOLAB 0
#endif
static_assert(LYRICVST_AUDIOLAB == 0, "Timing Lab is not built as Audio Playground");

namespace Edition
{
inline constexpr bool audioLab = false;
inline constexpr bool lyrics = true;
inline constexpr bool timingLab = true;
// The product's name, which is also its library folder under Hainstorm/
// (looks in Presets/).
constexpr const char* productNameOf(bool audioLabEdition) { return audioLabEdition ? "Audio Playground" : "Timing Lab"; }
constexpr const char* libraryFolderOf(bool audioLabEdition) { return productNameOf(audioLabEdition); }
// The short title: the editor's wordmark, the app window's title and the
// start of an export's file name.
constexpr const char* titleOf(bool audioLabEdition) { return audioLabEdition ? "AP" : "TL"; }
// Timing Lab grew out of Lyric Video Maker: its looks are Timing Lab's too.
// A preset bank's Lyric Video Maker looks come in, the first launch copies
// Lyric Video Maker's library of looks (that one is left as it is), and a
// Lyric Video Maker project opens (TimingProject converts it).
constexpr const char* formerProductNameOf(bool audioLabEdition) { return audioLabEdition ? "audioLAB" : "Lyric Video Maker"; }
constexpr const char* formerLibraryFolderOf(bool audioLabEdition) { return audioLabEdition ? "audioLAB" : "Lyric Video Maker"; }
constexpr const char* projectExtensionOf(bool audioLabEdition) { return audioLabEdition ? ".audioplayground" : ".timinglab"; }
constexpr const char* formerProjectExtensionOf(bool audioLabEdition) { return audioLabEdition ? ".audiolab" : ".lyricvideo"; }

inline constexpr const char* productName = productNameOf(audioLab);
inline constexpr const char* title = titleOf(audioLab);
inline constexpr const char* libraryFolder = libraryFolderOf(audioLab);
}
