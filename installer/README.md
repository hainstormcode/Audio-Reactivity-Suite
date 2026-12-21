# Installers

One installer per product and platform, built from what `build-mac.sh` and
`build-windows.ps1` put in `dist/`:

| | Mac (.pkg) | Windows (setup .exe) |
|---|---|---|
| **Lyric Video Maker** | app, VST3, Audio Unit | app, VST3 |
| **Audio Playground** | app, VST3, Audio Unit | app, VST3 |
| **Timing Lab** | app | app |

Everything is ticked by default; the buyer can leave any part out (Mac:
Customize; Windows: the components page). The installers land in
`dist/installers/`. Signing them is covered in [SIGNING.md](../SIGNING.md).

## Mac

```sh
./build-mac.sh                              # dist/mac: the apps and plug-ins
installer/mac/build-installers.sh           # unsigned (testing on this Mac)
installer/mac/build-installers.sh --notarize  # signed + notarized (to ship)
```

Gives `dist/installers/LyricVideoMaker-<version>-mac.pkg` and
`AudioPlayground-<version>-mac.pkg`. Each installs, for every user of the Mac:

- `/Applications/<product>.app`
- `/Library/Audio/Plug-Ins/VST3/<product>.vst3`
- `/Library/Audio/Plug-Ins/Components/<product>.component` (Audio Unit; the
  installer restarts the Audio Unit registry so DAWs see it at once)

Needs macOS 11 or later, on Apple Silicon or Intel (the builds are universal).
The installer always installs into those folders, even if a copy of the app
exists elsewhere (it is built with `BundleIsRelocatable` off).

When testing an installer on your development Mac, remove the copies
`./build-mac.sh --install` put in `~/Library/Audio/Plug-Ins` and
`~/Applications` first, or your DAW sees two of each.

**Uninstalling on the Mac** (the .pkg format has no uninstaller): delete the
three items above. Your presets, templates and projects stay in
`~/Library/Hainstorm` and `~/Library/Application Support/Hainstorm`.

## Windows

Needs [NSIS 3.09 or later](https://nsis.sourceforge.io/Download)
(`winget install NSIS.NSIS`): free, zlib license, commercial use included.
(`installer.nsi` refuses an earlier one: its uninstallers have CVE-2023-37378.)

```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
powershell -ExecutionPolicy Bypass -File .\installer\windows\build-installers.ps1          # unsigned
powershell -ExecutionPolicy Bypass -File .\installer\windows\build-installers.ps1 -Sign    # signed (to ship)
```

Gives `dist\installers\LyricVideoMaker-<version>-windows-setup.exe` and
`AudioPlayground-<version>-windows-setup.exe` (64-bit Windows 10 or later). Each
installs:

- the app: `C:\Program Files\Hainstorm\<product>\<product>.exe` with its
  `ffmpeg.exe`, a Start menu entry (a desktop shortcut if ticked), and
  double-click opening for `.lyricvideo` / `.audioplayground` projects;
- the VST3: `C:\Program Files\Common Files\VST3\<product>.vst3`, where every
  DAW looks.

It is uninstalled from Settings > Apps like any program; uninstalling leaves
presets, templates, projects and settings in `%APPDATA%\Hainstorm`.
Installing a newer version over an older one updates it in place (same
components, same folder). The uninstall key in `installer.nsi`
(`Hainstorm <product>`) must never change: it is how an update finds the
installed version.

## Optional extras

- **License agreement:** `installer/EULA.txt` (currently a DRAFT for legal review,
  with a banner at the top that must be removed); both installers show it and
  ask the buyer to accept it. It is also compiled into the apps and plug-ins
  (About > License Agreement).
- **Installer icon (Windows):** `installer/windows/Lyric Video Maker.ico` /
  `Audio Playground.ico`.
- **Third-party notices:** `THIRD_PARTY_NOTICES.md` (a DRAFT for legal review)
  is compiled into every product (About > Third-Party Notices, `Source/AboutNotices.h`)
  and the Windows installer copies it next to the app. The Mac .pkg does not
  install it separately: the apps and plug-ins carry it. The notices end with
  the full text of FFmpeg's license, the LGPL (`licenses/FFmpeg_LGPL.txt`,
  which the Windows installer also copies next to `ffmpeg.exe`), then the
  bundled fonts' licenses (`licenses/OFL-1.1.txt`, `licenses/Apache-2.0.txt`,
  also copied next to the app on Windows). The license
  texts of the libraries inside JUCE are still to be added; see HANDOFF.md,
  "Before the apps ship".

## Timing Lab

Timing Lab is an app only, with installer scripts of its own (the two above
are unchanged; see [TIMING_LAB.md](../TIMING_LAB.md)). `build-mac.sh` and
`build-windows.ps1` build it after the other two.

```sh
installer/mac/build-timinglab-installer.sh              # unsigned (testing on this Mac)
installer/mac/build-timinglab-installer.sh --notarize   # signed + notarized (to ship)
```

```powershell
powershell -ExecutionPolicy Bypass -File .\installer\windows\build-timinglab-installer.ps1        # unsigned
powershell -ExecutionPolicy Bypass -File .\installer\windows\build-timinglab-installer.ps1 -Sign  # signed (to ship)
```

They give `dist/installers/TimingLab-<version>-mac.pkg` (installs
`/Applications/Timing Lab.app`) and `TimingLab-<version>-windows-setup.exe`
(installs `C:\Program Files\Hainstorm\Timing Lab\Timing Lab.exe` with its
`ffmpeg.exe`, a Start menu entry, double-click for `.timinglab` projects, and
an uninstaller under Installed apps). The signing settings are the same as
the other installers'.
