# Commercial clearance

What has to be cleared before the products can be sold closed-source, and a
free route for each item. An engineering survey of the tree at commit `8cd8c0b`
(October 2026), not legal advice: the licence choices and the EULA still need
counsel (see `THIRD_PARTY_NOTICES.md` and `installer/EULA.txt`).

## Status on the `commercial` branch

| # | Item | Status |
|---|---|---|
| 1 | JUCE | **Yours to do:** register for the JUCE Starter licence (free under $20,000 a year), one seat per developer. The code now uses JUCE 8.0.15. |
| 2 | x264 | **Done.** Removed from both build scripts; nothing links or ships it. |
| 3 | FFmpeg | **Done on the Mac and on Windows.** Built under the LGPL and never linked in: the products run the `ffmpeg` program and pipe frames to it (`Source/EncoderProcess.h`). The build scripts refuse to ship a GPL ffmpeg. The LGPL's text is in the About box. |
| 4 | VST3 SDK | **Done.** JUCE 8.0.15 bundles SDK 3.8 (MIT). `JUCE_ASIO` stays off. |
| 5 | "lyricVST" | **Done.** Renamed Lyric Video Maker (shown as LVM). |
| 6 | H.264 patents | **Done** by item 2: Apple VideoToolbox, Windows Media Foundation, or the GPU. |
| 7 | AAC patents | **Done.** Apple AudioToolbox (`aac_at`), Windows Media Foundation (`aac_mf`); FFmpeg's own encoder is not in the Mac build. |
| 8 | ProRes | **Done.** The Mac uses Apple's own encoder; Windows writes QuickTime Animation instead. FFmpeg's `prores_ks` and the `apl0` tag are gone. |
| 9 | MP3 decoder | Unchanged (low risk: the patents have expired). |
| 10 | Libraries inside JUCE | **Done.** `juce_opengl` is no longer linked. Their licence texts, copied from JUCE 8.0.15, are in `licenses/JUCE_components.txt`: in every About box and beside the Windows apps, with the IJG credit line. |
| 11, 12 | GPU headers, OS components | **Done.** The Windows build copies the NVIDIA and AMD header licences (from vcpkg) beside each app, and the installers take them. |
| 12a, 12b | Timing Lab: SAM 2, ONNX Runtime, whisper.cpp, Whisper | **Done.** Notices and licence texts in Timing Lab's About box and beside the Windows app. |
| 13 | "audioLAB" | **Done.** Renamed Audio Playground (shown as AP). |
| 14 | Icons | **Done.** Audio Playground has a new icon ("AP"); Lyric Video Maker keeps its own. |
| 15 to 18 | Marks, fonts, NSIS, Visual Studio | Nothing needed. |
| 16a | Bundled fonts | **Done.** 41 font files under the SIL Open Font License 1.1 or Apache-2.0, from Google Fonts, unmodified (`Resources/Fonts/`). Each is listed with its copyright in `THIRD_PARTY_NOTICES.md`, and both licence texts are in the About box (`licenses/OFL-1.1.txt`, `licenses/Apache-2.0.txt`) and beside the Windows apps. |

Still open after this branch:

- **Windows:** all three products have since been built and run on Windows
  (the owner's report, November 2026). Changes made on the Mac after that are
  compiled on Windows only when the next Windows build is made.
- **The Windows `ffmpeg.exe`** is vcpkg's full FFmpeg (LGPL, but it contains
  FFmpeg's own H.264 / AAC / ProRes code, which the products never call). A
  minimal build like the Mac one would remove that.
- **Trademark searches** for "Lyric Video Maker" and "Audio Playground".
- **FFmpeg source offer:** the notices need a real contact address for the
  LGPL source offer (open decision 2 in `THIRD_PARTY_NOTICES.md`).
- **Before release:** remove the DRAFT banner and the open-decisions section
  from both notices files, and settle each **[VERIFY]** in them.
- **Counsel:** the EULA, the notices and the patent position are drafts.

## List 1: what needs clearance

### Blockers (copyleft or missing permission)

| # | Item | Where it was | Problem |
|---|---|---|---|
| 1 | JUCE 8.0.6 | `CMakeLists.txt` (FetchContent), every source file | AGPLv3 unless you hold a JUCE licence |
| 2 | x264 build 165 | linked into every plug-in, app and the `ffmpeg` helper | GPL v2+ |
| 3 | FFmpeg 7.1.2 | `build-mac.sh`, `build-windows.ps1` | built with `--enable-gpl`, and statically linked into the product's binaries |
| 4 | Steinberg VST3 SDK 3.7.12 | bundled inside JUCE 8.0.6 | GPLv3, or a proprietary licence that needs an agreement signed by Steinberg |
| 5 | "VST" in the name lyricVST | product name, plug-in name, EULA | Steinberg's trademark rules do not allow VST merged into a product brand |

### Patents and proprietary formats

| # | Item | Where it was | Problem |
|---|---|---|---|
| 6 | H.264/AVC patent pool (Via LA) | any H.264 encoder shipped in the product (x264) | royalty-bearing above a volume threshold |
| 7 | AAC patent pool (Via LA) | FFmpeg's own `aac` encoder, used when the audio is attached | no free tier |
| 8 | Apple ProRes | FFmpeg `prores_ks`, tagged with Apple's vendor code `apl0` | not an Apple-authorised encoder; "ProRes" is Apple's trademark |
| 9 | JUCE's MP3 decoder | `JUCE_USE_MP3AUDIOFORMAT=1` | JUCE disclaims all patent and copyright responsibility for it |

### Permissive: notices only, no permission needed

| # | Item | Licence |
|---|---|---|
| 10 | Libraries compiled in via JUCE: HarfBuzz, SheenBidi, libpng, IJG libjpeg, zlib, FLAC, Ogg Vorbis, Apple AudioUnitSDK, GLEW/Mesa/Khronos headers | MIT, Apache-2.0, zlib, BSD, IJG (IJG needs a credit line) |
| 11 | NVIDIA nv-codec-headers, AMD AMF headers (Windows) | MIT |
| 12 | OS components: VideoToolbox, AudioToolbox, Core Audio, Media Foundation, MSVC static runtime | covered by the Apple and Microsoft SDK terms |
| 12a | Timing Lab only: its masking model, SAM 2.1 base plus (Meta's weights, converted to ONNX; `TimingLab/Models`), and ONNX Runtime 1.23.2, which runs it (Microsoft's library, unmodified, with its own bundled libraries: MIT, BSD, Apache-2.0, and Eigen under MPL-2.0, unmodified) | Apache-2.0 (code and checkpoints), MIT: notices and licence texts only (`TimingLab/THIRD_PARTY_NOTICES.md`, shown in Timing Lab's About box). No fee for selling |
| 12b | Timing Lab only: automatic subtitles, whisper.cpp 1.9.5 and the ggml library under it (compiled into the app, static and unmodified; Metal on the Mac), with OpenAI's Whisper "base" model in whisper.cpp's format (`ggml-base.bin`, 148 MB, shipped in `Whisper/` beside the app; fetched by `TimingLab/CMakeLists.txt`). Runs on the computer; nothing is sent anywhere. ggml carries small pieces from others: YaRN (MIT, Quesnelle and Peng) and Arm's optimized-routines (MIT) | MIT (whisper.cpp and ggml, the ggml authors; the model's weights, OpenAI; the pieces above): notices and licence text only (`TimingLab/THIRD_PARTY_NOTICES.md`, shown in Timing Lab's About box). No fee for selling |

### Brand and assets

| # | Item | Problem |
|---|---|---|
| 13 | The name "audioLAB" | a registered trademark of someone else |
| 14 | The two app icons | no third-party logos or "VST" text in them; confirm the artwork is yours |
| 15 | Other companies' marks named in the UI and notices (ProRes, NVENC, AMF, Audio Units) | descriptive use only, with trademark notices; no logos without their logo licences |
| 16 | System fonts offered by name (Courier, American Typewriter, Monaco, Impact, Georgia) | none are bundled, so nothing to clear for the software |
| 16a | Bundled fonts (`Resources/Fonts/`, 41 files, see List 2 item 16a) | OFL-1.1 or Apache-2.0: notices and licence texts only, no fee |

### Tooling

| # | Item | Problem |
|---|---|---|
| 17 | NSIS installer stub (ships inside the Windows setup) | zlib licence, commercial use allowed |
| 18 | Visual Studio / MSVC (CMake, NASM, vcpkg and pkg-config are not shipped) | Community edition has size and revenue limits |

### Checked and clean

`Source/` and `Tests/` include only the standard library, JUCE and (in the
tests) FFmpeg headers, with no copied third-party code. The demo lyrics are six
original lines and the factory look names are generic. No LUTs, audio or images
are embedded apart from the icons; the only fonts embedded are the open fonts of
item 16a.

## List 2: a free closed-source route for each item

1. **JUCE:** stay on JUCE under the free Starter tier.
   - **Constraint:** annual revenue or funding up to $20,000. For a company this
     counts all revenue of the entity and its affiliates; for an individual,
     revenue from using JUCE.
   - **Above the limit:** Indie is $40/month or $800 once, up to $300,000; Pro is
     $175/month or $3,500, with no limit. Licences are per developer seat.
     JUCE 8 has no splash screen requirement.
   - **No-cap alternative:** iPlug2 (zlib-style), DPF (ISC), or CLAP with
     `clap-wrapper` (MIT) plus a permissive UI library. A rewrite of the UI, text
     layout, file handling and plug-in shell: not recommended.

2. **x264:** remove it and use encoders the platform already provides.
   - **Mac:** `h264_videotoolbox` (Apple's encoder).
   - **Windows:** `h264_mf` (Media Foundation) on the CPU, after NVENC and AMF.
     Windows N editions lack it without the Media Feature Pack.
   - **Constraint:** none.

3. **FFmpeg:** build it as LGPL (no `--enable-gpl`) and do not link it into the
   product.
   - **Route taken:** pipe raw frames to the bundled `ffmpeg` program, which
     stays a separate LGPL program.
   - **Obligations:** the LGPL text, an About-box notice, and the source for the
     exact build. FFmpeg's checklist also says not to prohibit reverse
     engineering of it in the EULA.
   - **Windows:** vcpkg's FFmpeg enables every codec; a minimal configure like
     the Mac one would shrink what ships.
   - **No-FFmpeg alternative:** AVAssetWriter on Mac and the Media Foundation
     Sink Writer on Windows: two back-ends to write, and no transparent export
     on Windows.

4. **VST3 SDK:** JUCE 8.0.11 and later bundle VST3 SDK 3.8.0 under the MIT
   licence.
   - **Constraint:** none; add the MIT notice.
   - **Caveat:** from 8.0.11 JUCE also vendors the ASIO SDK under GPLv3, so
     `JUCE_ASIO` must stay off.

5. **"lyricVST" name:** rename. Steinberg's rules still require "VST is a
   registered trademark of Steinberg Media Technologies GmbH" wherever the
   format is mentioned. Keep the plug-in and manufacturer codes so saved DAW
   projects still load.

6. **H.264 patents:** covered by item 2, because the encoder is then Apple's,
   Microsoft's or the GPU vendor's.
   - **If you ship your own encoder:** Via LA's schedule is $0 for the first
     100,000 units a year, then $0.20 per unit (confirm enrolment terms with
     Via LA).
   - **OpenH264:** Cisco covers the patents only if each user's machine
     downloads Cisco's binary separately; it cannot be bundled in an installer.

7. **AAC patents:** use the OS encoders, `aac_at` on Mac and `aac_mf` on
   Windows, and leave FFmpeg's own `aac` encoder out of the build.
   - **Constraint:** none.
   - **If you keep FFmpeg's encoder:** Via LA charges $0.98 per unit plus a
     one-time $15,000 fee, or $1,000 for companies with 15 or fewer staff and
     under $1M revenue.
   - **Royalty-free formats instead:** ALAC or PCM audio in MOV.

8. **ProRes:**
   - **Mac:** `prores_videotoolbox`, Apple's own encoder (4444 with alpha).
   - **Windows:** there is no system ProRes encoder. Use QuickTime Animation
     (`qtrle`) or GoPro CineForm RGBA (`cfhd`), both native FFmpeg encoders with
     alpha, or a PNG sequence. Test with the editors your buyers use.
   - **Licence route:** Apple's ProRes programme (ProRes@apple.com); terms are
     not public.

9. **MP3 decoder:** set `JUCE_USE_MP3AUDIOFORMAT=0` and let Core Audio and
   Windows Media read MP3s (verify on Windows), or swap in minimp3 (CC0). The MP3
   patents have expired, so this is low risk either way.

10. **Libraries inside JUCE:** keep them all. Ship their licence texts in a
    `licenses/` folder, plus the IJG credit. Dropping the unused
    `juce::juce_opengl` link removes the GLEW/Mesa/Khronos notices.

11. **NVIDIA and AMD headers:** keep; add the two MIT notices.

12. **OS components:** nothing to do.

13. **"audioLAB" name:** rename.

14. **Icons:** if you made them yourself, nothing to do. If a contractor did, get
    a written assignment.

15. **Third-party marks:** keep the notices section.

16. **Fonts:** nothing required for the system fonts, which are not bundled.

16a. **Bundled fonts:** done. Every bundled font is under the SIL Open Font
    License 1.1 or the Apache License 2.0, both free for commercial use and
    redistribution inside a product that is sold. Their files are unmodified,
    so the OFL's Reserved Font Names may be shown as they are (the Typeface
    menu names each font). What the licences ask, and where it is done: each
    font's copyright notice (`THIRD_PARTY_NOTICES.md`, Fonts) and the licence
    texts (`licenses/OFL-1.1.txt`, `licenses/Apache-2.0.txt`) travel with the
    product, in the About box and beside the Windows apps; the fonts are never
    sold on their own. Each family's original licence file is kept in
    `Resources/Fonts/licenses/`. To add a font: OFL or Apache-2.0 only, add it
    there and at the end of `Source/FontLibrary.h` (and Timing Lab's copy), and
    list it in the notices.

    | Licence | Fonts |
    |---|---|
    | OFL-1.1 (32) | Abril Fatface, Alfa Slab One, Anton, Archivo Black, Audiowide, Bangers, Bebas Neue, Black Ops One, Bungee, Bungee Shade, Cinzel Decorative, Courier Prime, Creepster, DM Serif Display, Faster One, Gloria Hallelujah, Lilita One, Lobster, Monoton, Nosifer, Pacifico, Press Start 2P, Righteous, Rubik Mono One, Rye, Shrikhand, Sigmar One, Silkscreen, Space Mono, Staatliches, UnifrakturMaguntia, VT323 |
    | Apache-2.0 (9) | Calligraffitti, Homemade Apple, Luckiest Guy, Permanent Marker, Rock Salt, Satisfy, Special Elite, Ultra, Yellowtail |

17. **NSIS:** keep. Inno Setup asks commercial users to pay.

18. **Visual Studio:** Community is free for an individual, and for
    organisations of up to 5 users with under 250 PCs and under $1M revenue.
    Above that, buy Professional.

## Sources

- JUCE licence tiers: https://juce.com/get-juce/
- JUCE 8 End User Licence Agreement: https://juce.com/legal/juce-8-licence/
- JUCE change list (VST3 SDK 3.8.0 in 8.0.11): https://github.com/juce-framework/JUCE/blob/master/CHANGE_LIST.md
- Steinberg VST usage guidelines: https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/Usage+guidelines.html
- FFmpeg licence and legal considerations: https://ffmpeg.org/legal.html
- x264 commercial licensing: https://mailman.videolan.org/pipermail/x264-devel/2010-July/007554.html
- Via LA AVC/H.264 and AAC: https://www.via-la.com/licensing-2/
- OpenH264 binary licence: https://www.openh264.org/BINARY_LICENSE.txt
- Apple ProRes authorised products: https://support.apple.com/118584
- Visual Studio Community: https://visualstudio.microsoft.com/vs/community/
- whisper.cpp (MIT): https://github.com/ggml-org/whisper.cpp
- OpenAI Whisper code and weights (MIT): https://github.com/openai/whisper
- SIL Open Font License 1.1 and FAQ: https://openfontlicense.org/
- Google Fonts licences (OFL, Apache-2.0, UFL): https://github.com/google/fonts
