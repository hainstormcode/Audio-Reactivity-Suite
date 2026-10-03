# Third-party notices

> **DRAFT FOR LEGAL REVIEW.** Items marked **[VERIFY]** were written from the
> source tree and from memory and must be checked against each project's
> current licence text before release. Items marked **[DECISION]** depend on a
> licensing choice that has not been made yet (see "Open decisions" at the end).
> This file is embedded in the apps (Help > Third-Party Notices) and installed
> next to them, so remove this banner and the open-decisions section before
> shipping.

Lyric Video Maker and Audio Playground are products of Hainstorm. They include or link the
software below. Each component stays under its own licence; nothing here
changes those licences. Full licence texts are to be shipped in a `licenses/` folder next to
the application **[DECISION: not created yet, see the end]** and are available
from the project addresses given.

---

## JUCE

- **What:** the application framework (user interface, audio, plug-in formats,
  graphics, file handling) the whole product is built on. Version 8.0.6.
- **Copyright:** (c) Raw Material Software Limited.
- **Licence:** commercial JUCE 8 licence **[DECISION]** (the other option is
  AGPLv3, which would require releasing the product's source under the AGPL).
  https://juce.com/legal/juce-8-licence/
- **Attribution:** under the JUCE Starter/Indie tiers the "Made with JUCE"
  splash is shown unless the licence tier removes it. **[VERIFY tier terms]**

### Components bundled inside JUCE

JUCE carries its own copies of these libraries. Under the commercial JUCE
licence they are still under their own terms, listed here:

| Component | Used for | Licence |
|---|---|---|
| HarfBuzz | text shaping | "Old MIT" (HarfBuzz COPYING) |
| SheenBidi | bidirectional text | Apache-2.0 |
| libpng | PNG images | libpng licence |
| libjpeg (IJG) | JPEG images | IJG licence (BSD-style, requires the credit "based in part on the work of the Independent JPEG Group") |
| zlib | compression | zlib licence |
| FLAC | reading FLAC songs | BSD-3-Clause (Xiph.Org) |
| Ogg Vorbis | reading Ogg songs | BSD-3-Clause (Xiph.Org) |
| MP3 decoder (JUCE's own) | reading MP3 songs | part of JUCE; the MP3 patents have expired **[VERIFY]**. JUCE's source disclaims responsibility for patent claims on this code |
| Steinberg VST3 SDK | the VST3 plug-in format | Steinberg VST3 licence **or** GPLv3, at the user's choice. **[DECISION]** which one applies to the shipped product, and see the trademark note below |
| Apple Audio Unit SDK | the Audio Unit format (macOS) | Apache-2.0 |

**[VERIFY]** The exact list and versions for the JUCE release in use (8.0.6)
from the `LICENSE`/`COPYING` files in the JUCE modules directory; the
Windows build also pulls in Windows Media Foundation and the Mac build Core
Audio and VideoToolbox, which are operating-system components, not bundled.

---

## FFmpeg

- **What:** writes the video file (the encoder and container code) and joins
  the audio to it. Version 7.1.2. Built by `build-mac.sh` / `build-windows.ps1`
  into a minimal static build, plus a separate `ffmpeg` command-line program
  installed next to each application.
- **Copyright:** (c) the FFmpeg developers.
- **Licence:** **[DECISION]**
  - an *LGPL v2.1-or-later* build (no x264), or
  - a *GPL v2-or-later* build (with x264) if x264 is licensed commercially or
    the product is distributed under the GPL.
  Replace this paragraph with the licence that applies to the shipped build.
- **Source:** the unmodified FFmpeg source for the exact version shipped is
  available from https://ffmpeg.org/releases/ (ffmpeg-7.1.2.tar.xz), and from
  Hainstorm on request **[DECISION: confirm the source-offer wording and the
  contact address]**. The configure options used are printed by
  `ffmpeg -buildconf` and recorded in `HANDOFF.md`.
- **Encoders in this build:** H.264 (x264 and/or the platform's hardware
  encoder), AAC, and Apple ProRes 4444 (FFmpeg's `prores_ks`, used for
  videos with a transparent background). **[DECISION]** See "ProRes" below.

### x264 **[DECISION: only if the GPL build ships]**

- **What:** H.264 video encoder. Build 165.
- **Copyright:** (c) x264 project / VideoLAN and the x264 authors.
- **Licence:** GPL v2-or-later, or a commercial licence from x264 LLC.
  https://www.videolan.org/developers/x264.html

### Hardware-encoder headers (Windows) **[VERIFY]**

The Windows FFmpeg build may include the NVIDIA `nv-codec-headers` (MIT) and the
AMD Advanced Media Framework headers (MIT) to use NVENC and AMF. The NVIDIA and
AMD drivers that run them are not shipped.

---

## Trademarks

- "VST" is a trademark of Steinberg Media Technologies GmbH. VST is not
  included in the product name; it is used descriptively. **[VERIFY against
  Steinberg's VST usage guidelines, including whether the "Lyric Video Maker" name is
  allowed.]**
- "Audio Units" and "macOS" are trademarks of Apple Inc. "Windows" is a
  trademark of Microsoft Corporation. "ProRes" is a trademark of Apple Inc.
  "NVIDIA" and "NVENC" are trademarks of NVIDIA Corporation; "AMD" is a
  trademark of Advanced Micro Devices, Inc.
- "JUCE" is a trademark of Raw Material Software Limited.
- All other names are the property of their owners. Use of these names does
  not imply endorsement.

---

## Video codec patents **[DECISION]**

H.264/AVC, AAC and (formerly) MP3 are covered by patent pools. Hainstorm's
position on licensing for the encoders shipped, and what the licence of any
platform hardware encoder covers, is to be settled with counsel before release.

## ProRes **[DECISION]**

Transparent-background videos are written as Apple ProRes 4444 using FFmpeg's
independent implementation. Whether this needs a licence from Apple, or
should be removed or replaced, is to be settled before release.

---

## Fonts

No font files are included. The typefaces offered (Courier, American Typewriter,
Monaco, Impact, Georgia and the system default) are the ones already installed
on the user's computer, and are the property of their makers. Custom fonts
loaded by the user remain under the user's own licence.

## Build tools (not distributed)

NASM (BSD-2-Clause), CMake (BSD-3-Clause), vcpkg (MIT) and NSIS (zlib licence)
are used to build and package the product. None is included in it.

---

## Open decisions (delete before shipping)

1. **JUCE:** buy the commercial licence, or release under the AGPL.
2. **FFmpeg/x264:** LGPL build (and keep it relinkable or separate), a commercial
   x264 licence, or GPL release.
3. **VST3 SDK:** Steinberg licence or GPLv3. Keep the licence text and any
   attribution Steinberg requires.
4. **ProRes:** licence, replace, or remove.
5. **Patent pools:** H.264 / AAC position.
6. **Source-offer** contact details for the LGPL/GPL components.
7. Put every licence text in `licenses/` and make the installers copy that
   folder.
