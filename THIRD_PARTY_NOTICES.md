# Third-party notices

> **DRAFT FOR LEGAL REVIEW.** Items marked **[VERIFY]** were written from the
> source tree and from memory and must be checked against each project's
> current license text before release. Items marked **[DECISION]** depend on a
> choice that has not been made yet (see "Open decisions" at the end).
> This file is embedded in the apps (Help > Third-Party Notices) and installed
> next to them, so remove this banner and the open-decisions section before
> shipping.

Lyric Video Maker and Audio Playground are products of Hainstorm. They include
or use the software below. Each component stays under its own license; nothing
here changes those licenses.

---

## JUCE

- **What:** the application framework (user interface, audio, plug-in formats,
  graphics, file handling) the whole product is built on. Version 8.0.15.
- **Copyright:** (c) Raw Material Software Limited.
- **License:** the commercial JUCE 8 license (not the AGPLv3 alternative).
  https://juce.com/legal/juce-8-license/ **[DECISION: the tier. Starter is free
  while annual revenue or funding stays under US$20,000, then Indie or Pro; every
  developer working on the source needs a seat.]**
- **Attribution:** JUCE 8 asks for no splash screen. **[VERIFY tier terms]**

### Components bundled inside JUCE

JUCE carries its own copies of these libraries. Under the commercial JUCE
license they are still under their own terms, listed here. Their license texts,
copied from the JUCE 8.0.15 source, follow these notices ("The licenses of the
libraries inside JUCE", and `JUCE_components.txt` beside the Windows apps).

This software is based in part on the work of the Independent JPEG Group.

| Component | Used for | License |
|---|---|---|
| HarfBuzz | text shaping | "Old MIT" (HarfBuzz COPYING) |
| SheenBidi | bidirectional text | Apache-2.0 |
| libpng | PNG images | libpng license |
| libjpeg (IJG) | JPEG images | IJG license (BSD-style, requires the credit "based in part on the work of the Independent JPEG Group") |
| zlib | compression | zlib license |
| FLAC | reading FLAC songs | BSD-3-Clause (Xiph.Org) |
| Ogg Vorbis | reading Ogg songs | BSD-3-Clause (Xiph.Org) |
| MP3 decoder (JUCE's own) | reading MP3 songs | part of JUCE; the MP3 patents have expired **[VERIFY]**. JUCE's source disclaims responsibility for patent claims on this code |
| Steinberg VST3 SDK 3.8 | the VST3 plug-in format | MIT license (c) Steinberg Media Technologies GmbH |
| Apple Audio Unit SDK | the Audio Unit format (macOS) | Apache-2.0 |
| pslextensions (PreSonus) | plug-in extension headers | public domain |

The list is the one in JUCE 8.0.15's `LICENSE.md`, less what these products do
not compile: Oboe (Android), GLEW/Mesa/Khronos (`juce_opengl` is not linked),
CHOC and QuickJS (`juce_javascript`), Box2D, the LV2 SDK and the AAX SDK.
JUCE also carries Steinberg's ASIO SDK (GPLv3)
from 8.0.11: it is not compiled into these products (`JUCE_ASIO` is off) and
must stay off. The Windows build uses Windows Media Foundation and the Mac
build Core Audio, VideoToolbox and AudioToolbox, which are operating-system
components, not bundled.

---

## FFmpeg

- **What:** the `ffmpeg` program installed inside each app and plug-in. The
  products run it as a separate program to write the video file and to join the
  audio to it; no FFmpeg code is linked into the products themselves. Version
  7.1.2 on the Mac (a minimal build made by `build-mac.sh`); on Windows the
  version vcpkg provides (`build-windows.ps1`) **[VERIFY the Windows version at
  release]**.
- **Copyright:** (c) the FFmpeg developers.
- **License:** GNU Lesser General Public License, version 2.1 or later. It is
  built without `--enable-gpl` and `--enable-nonfree` and without x264. The
  license's full text follows these notices.
- **Source:** the unmodified FFmpeg source for the exact version shipped is
  available from https://ffmpeg.org/releases/ (ffmpeg-7.1.2.tar.xz), and from
  Hainstorm on request **[DECISION: the source-offer wording and the contact
  address]**. The configure options used are printed by `ffmpeg -buildconf`.
  You may replace the `ffmpeg` program with your own build of FFmpeg.
- **Encoders:** the H.264, AAC and ProRes encoders are not FFmpeg's. On the Mac
  they are Apple's (VideoToolbox: H.264 and ProRes 4444; AudioToolbox: AAC), on
  Windows Microsoft's (Media Foundation: H.264 and AAC) or the graphics card's
  (NVIDIA NVENC, AMD AMF); FFmpeg only passes the frames to them. Videos with a
  transparent background are Apple ProRes 4444 on the Mac and QuickTime
  Animation (FFmpeg's own `qtrle`) on Windows.

### Hardware-encoder headers (Windows) **[VERIFY]**

The Windows FFmpeg build may include the NVIDIA `nv-codec-headers` (MIT) and the
AMD Advanced Media Framework headers (MIT) to use NVENC and AMF. Their licenses
are installed beside the Windows apps (`NVIDIA_nv-codec-headers_LICENSE.txt`,
`AMD_AMF_LICENSE.txt`) when the `ffmpeg.exe` includes them. The NVIDIA and AMD
drivers that run them are not shipped.

---

## Trademarks

- VST is a registered trademark of Steinberg Media Technologies GmbH.
- "Audio Units", "macOS", "QuickTime" and "ProRes" are trademarks of Apple Inc.
  "Windows" is a trademark of Microsoft Corporation. "NVIDIA" and "NVENC" are
  trademarks of NVIDIA Corporation; "AMD" is a trademark of Advanced Micro
  Devices, Inc.
- "JUCE" is a trademark of Raw Material Software Limited.
- All other names are the property of their owners. Use of these names does
  not imply endorsement.

---

## Video codec patents **[COUNSEL]**

H.264/AVC and AAC are covered by patent pools. The products contain no H.264 or
AAC encoder of their own: those are encoded by the operating system (Apple
VideoToolbox and AudioToolbox, Windows Media Foundation) or by the graphics
card's encoder, under the platform maker's licenses. Counsel is to confirm
that this is enough for the countries the products are sold in. On Windows the
`ffmpeg.exe` built by vcpkg still contains FFmpeg's other built-in codecs,
which the products never call **[DECISION: replace it with a minimal build like
the Mac one]**.

## ProRes

On the Mac, transparent-background videos are written as Apple ProRes 4444 by
Apple's own encoder (VideoToolbox), part of macOS. FFmpeg's independent ProRes
encoder is not used or shipped. On Windows there is no ProRes: transparent
videos are QuickTime Animation.

---

## Fonts

### System fonts (not included)

The typefaces offered by name (Courier, American Typewriter, Monaco, Impact,
Georgia and the system default) are the ones already installed on the user's
computer, and are the property of their makers. Custom fonts loaded by the user
remain under the user's own license.

### Bundled fonts

- **What:** the 41 font files below, compiled into every product unmodified
  (`Resources/Fonts/`), offered in the Typeface menu and used by Font spam.
  Taken from the Google Fonts repository (https://github.com/google/fonts,
  `ofl/` and `apache/` folders, commit `86aced9`, November 2026). Each family's
  own license file is kept beside them in `Resources/Fonts/licenses/`.
- **Licenses:** the SIL Open Font License 1.1 (OFL-1.1) or the Apache License
  2.0, as listed. Both allow commercial use and redistribution, bundled with
  software that is sold; neither asks for a fee. The OFL forbids selling the
  fonts on their own (they are not: they are part of the product) and keeps the
  Reserved Font Names for the original, unmodified fonts, which these are. The
  full text of both licenses follows these notices.
- **Copyright:** each font's copyright notice, as its license file states it:

| Font | File | Designer | Copyright | License |
|---|---|---|---|---|
| Abril Fatface | `AbrilFatface-Regular.ttf` | TypeTogether | Copyright (c) 2011, TypeTogether (www.type-together.com), with Reserved Font Names "Abril" and "Abril Fatface" | OFL-1.1 |
| Alfa Slab One | `AlfaSlabOne-Regular.ttf` | JM Solé | Copyright 2016 The Alfa Slab One Project Authors (http://www.jmsole.cl \| info@jmsole.cl), with Reserved Font Name "Alfa Slab". | OFL-1.1 |
| Anton | `Anton-Regular.ttf` | Vernon Adams | Copyright 2020 The Anton Project Authors (https://github.com/googlefonts/AntonFont.git) | OFL-1.1 |
| Archivo Black | `ArchivoBlack-Regular.ttf` | Omnibus-Type | Copyright 2017 The Archivo Black Project Authors (https://github.com/Omnibus-Type/ArchivoBlack) | OFL-1.1 |
| Audiowide | `Audiowide-Regular.ttf` | Astigmatic | Copyright (c) 2012, Brian J. Bonislawsky DBA Astigmatic (AOETI) (astigma@astigmatic.com), with Reserved Font Names "Audiowide" | OFL-1.1 |
| Bangers | `Bangers-Regular.ttf` | Vernon Adams | Copyright 2010 The Bangers Project Authors (https://github.com/googlefonts/bangers) | OFL-1.1 |
| Bebas Neue | `BebasNeue-Regular.ttf` | Ryoichi Tsunekawa | Copyright © 2010 by Dharma Type. | OFL-1.1 |
| Black Ops One | `BlackOpsOne-Regular.ttf` | James Grieshaber, Eben Sorkin | Copyright 2022 The Black-Ops Project Authors (https://github.com/googlefonts/googlefonts-project-template) | OFL-1.1 |
| Bungee | `Bungee-Regular.ttf` | David Jonathan Ross | Copyright 2023 The Bungee Project Authors (https://github.com/djrrb/Bungee) | OFL-1.1 |
| Bungee Shade | `BungeeShade-Regular.ttf` | David Jonathan Ross | Copyright 2023 The Bungee Project Authors (https://github.com/djrrb/Bungee) | OFL-1.1 |
| Calligraffitti | `Calligraffitti-Regular.ttf` | Open Window | Copyright (c) 2010 by Open Window. All rights reserved. | Apache-2.0 |
| Cinzel Decorative | `CinzelDecorative-Regular.ttf` | Natanael Gama | Copyright (c) 2012 Natanael Gama (info@ndiscovered.com), with Reserved Font Name 'Cinzel' | OFL-1.1 |
| Courier Prime | `CourierPrime-Regular.ttf` | Alan Dague-Greene | Copyright 2015 The Courier Prime Project Authors (https://github.com/quoteunquoteapps/CourierPrime). | OFL-1.1 |
| Creepster | `Creepster-Regular.ttf` | Sideshow | Copyright (c) 2011, Font Diner, Inc (diner@fontdiner.com), with Reserved Font Names "Creepster" | OFL-1.1 |
| DM Serif Display | `DMSerifDisplay-Regular.ttf` | Colophon Foundry | Copyright 2014-2018 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'. All Rights Reserved. Source is a trademark of Adobe in the United States and/or other countries. Copyright 2019 Google LLC. | OFL-1.1 |
| Faster One | `FasterOne-Regular.ttf` | Eduardo Tunni | Copyright 2012 The Faster Project Authors (https://github.com/etunni/faster), with Reserved Font Name 'Faster' | OFL-1.1 |
| Gloria Hallelujah | `GloriaHallelujah.ttf` | Kimberly Geswein | Copyright (c) 2010, Kimberly Geswein (kimberlygeswein.com) | OFL-1.1 |
| Homemade Apple | `HomemadeApple-Regular.ttf` | Font Diner | Copyright (c) 2010 by Font Diner, Inc. All rights reserved. | Apache-2.0 |
| Lilita One | `LilitaOne-Regular.ttf` | Juan Montoreano | Copyright (c) 2011 Juan Montoreano (juan@remolacha.biz), with Reserved Font Name Lilita | OFL-1.1 |
| Lobster | `Lobster-Regular.ttf` | Impallari Type | Copyright 2010 The Lobster Project Authors (https://github.com/impallari/The-Lobster-Font), with Reserved Font Name "Lobster". | OFL-1.1 |
| Luckiest Guy | `LuckiestGuy-Regular.ttf` | Astigmatic | Copyright (c) 2010 by Brian J. Bonislawsky DBA Astigmatic (AOETI). All rights reserved. | Apache-2.0 |
| Monoton | `Monoton-Regular.ttf` | Vernon Adams | Copyright (c) 2011 by vernon adams (vern@newtypography.co.uk), with Reserved Font Names "Monoton" | OFL-1.1 |
| Nosifer | `Nosifer-Regular.ttf` | Typomondo | Copyright (c) 2011, Typomondo, with Reserved Font Name "Nosifer". | OFL-1.1 |
| Pacifico | `Pacifico-Regular.ttf` | Vernon Adams, Jacques Le Bailly, Botjo Nikoltchev, Ani Petrova | Copyright 2018 The Pacifico Project Authors (https://github.com/googlefonts/Pacifico) | OFL-1.1 |
| Permanent Marker | `PermanentMarker-Regular.ttf` | Font Diner | Copyright (c) 2010 by Font Diner, Inc. All rights reserved. | Apache-2.0 |
| Press Start 2P | `PressStart2P-Regular.ttf` | CodeMan38 | Copyright 2012 The Press Start 2P Project Authors (cody@zone38.net), with Reserved Font Name "Press Start 2P". | OFL-1.1 |
| Righteous | `Righteous-Regular.ttf` | Astigmatic | Copyright (c) 2011 by Brian J. Bonislawsky DBA Astigmatic (AOETI) (astigma@astigmatic.com), with Reserved Font Names "Righteous" | OFL-1.1 |
| Rock Salt | `RockSalt-Regular.ttf` | Sideshow | Copyright (c) 2010 by Font Diner, Inc DBA Sideshow. All rights reserved. | Apache-2.0 |
| Rubik Mono One | `RubikMonoOne-Regular.ttf` | Hubert and Fischer | Copyright 2015 The Rubik Project Authors (mail@hubertfischer.com) | OFL-1.1 |
| Rye | `Rye-Regular.ttf` | Nicole Fally | Copyright (c) 2011 by Sorkin Type Co (www.sorkintype.com), with Reserved Font Name "Rye". | OFL-1.1 |
| Satisfy | `Satisfy-Regular.ttf` | Sideshow | Copyright (c) 2011 by Font Diner, Inc. All rights reserved. | Apache-2.0 |
| Shrikhand | `Shrikhand-Regular.ttf` | Jonny Pinhorn | Copyright (c) 2015 Jonny Pinhorn (jonpinhorn.typedesign@gmail.com) | OFL-1.1 |
| Sigmar One | `SigmarOne-Regular.ttf` | Vernon Adams | Copyright 2011 The Sigmar One Project Authors (contact@sansoxygen.com) | OFL-1.1 |
| Silkscreen | `Silkscreen-Regular.ttf` | Jason Kottke | Copyright 2001 The Silkscreen Project Authors (https://github.com/googlefonts/silkscreen) | OFL-1.1 |
| Space Mono | `SpaceMono-Regular.ttf` | Colophon Foundry | Copyright 2016 The Space Mono Project Authors (https://github.com/googlefonts/spacemono) | OFL-1.1 |
| Special Elite | `SpecialElite-Regular.ttf` | Astigmatic | Copyright (c) 2010 by Brian J. Bonislawsky DBA Astigmatic (AOETI). All rights reserved. | Apache-2.0 |
| Staatliches | `Staatliches-Regular.ttf` | Brian LaRossa, Erica Carras | Copyright 2018 The Staatliches Authors (https://github.com/googlefonts/staatliches) | OFL-1.1 |
| Ultra | `Ultra-Regular.ttf` | Astigmatic | Copyright (c) 2010 by Brian J. Bonislawsky DBA Astigmatic (AOETI). All rights reserved. | Apache-2.0 |
| UnifrakturMaguntia | `UnifrakturMaguntia-Book.ttf` | j. \'mach\' wust | Copyright (c) 2010, j. 'mach' wust, with Reserved Font Name UnifrakturMaguntia. Copyright (c) 2009, Peter Wiegel. | OFL-1.1 |
| VT323 | `VT323-Regular.ttf` | Peter Hull | Copyright 2011, The VT323 Project Authors (peter.hull@oikoi.com) | OFL-1.1 |
| Yellowtail | `Yellowtail-Regular.ttf` | Astigmatic | Copyright (c) 2011 by Brian J. Bonislawsky DBA Astigmatic (AOETI). All rights reserved. | Apache-2.0 |

## Build tools (not distributed)

NASM (BSD-2-Clause), CMake (BSD-3-Clause) and vcpkg (MIT) are used to build the
product and are not included in it. The Windows setup program is made with NSIS
(zlib license, which asks for no notice); its small installer stub is part of
that setup program, not of the installed product.

---

## Open decisions (delete before shipping)

1. **JUCE:** which tier, and a seat for every developer.
2. **FFmpeg source offer:** the wording and the contact address.
3. **Windows `ffmpeg.exe`:** a minimal build without FFmpeg's unused codecs.
4. **Counsel:** the patent position above, and the license agreement.
