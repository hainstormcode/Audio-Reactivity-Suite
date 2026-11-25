#pragma once

// A layer's kind (TimingSnapshot.h, TIMING_LAB.md "Concepts"):
// video: video clips (and cut-outs) from the media script;
// text: lyric chunks, drawn by Lyric Video Maker's renderer;
// audio: a track of sound from video files (a clip's "Use its audio"), mixed with the song;
// visualizer: visualizer clips, each an Audio Playground look drawn from the song;
// subject: only in projects from before cut-outs, made video tracks when they load.
enum class LayerKind { video, text, subject, audio, visualizer };
