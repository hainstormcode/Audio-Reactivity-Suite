# Signing Lyric Video Maker and Audio Playground

How to sign the installers, the apps and the plug-ins on the Mac and on Windows,
and what happens to your customers if you skip each part. The installer
scripts (`installer/mac/build-installers.sh`, `installer/windows/build-installers.ps1`)
do all of it once the certificates below are set up; this page is the setup,
the reasoning, and the manual commands if you ever need them.

(Facts checked in September 2026. Apple and Microsoft change these rules every
year or two: see [Sources](#sources).)

## At a glance

| What | Platform | How necessary | If you skip it |
|---|---|---|---|
| **Installer (.pkg)**: Developer ID Installer signature, notarized, stapled | Mac | **Essential** | A downloaded .pkg does not open: *"Apple could not verify ... is free of malware"*. Since macOS 15 there is no right-click > Open: the buyer has to find System Settings > Privacy & Security > **Open Anyway** and type their password. Many buyers stop there, or think it is malware. |
| **App, VST3, AU and their bundled ffmpeg**: Developer ID Application, hardened runtime | Mac | **Essential** (in practice) | Apple will not notarize a .pkg with unsigned code inside, so without this the installer above cannot be fixed either. (Installed from a .pkg, unsigned bundles would still run: the Installer does not quarantine what it installs.) |
| **Installer (.exe)**: Authenticode | Windows | **Strongly recommended** | SmartScreen: *"Windows protected your PC"*; the buyer must click **More info** > **Run anyway**, then UAC shows **Publisher: Unknown**. Browsers may also say the file *"isn't commonly downloaded"*. It installs, but it looks like malware, costs sales and brings support mail. |
| **App .exe and ffmpeg.exe** | Windows | **Recommended** | No SmartScreen prompt (installed files carry no download mark), but **Smart App Control** (Windows 11) blocks unsigned programs it does not know, with no "run anyway"; antivirus false positives are also more likely. |
| **VST3 plug-in (.vst3 DLL)** | Windows | **Recommended** | DAWs do not check signatures, but Smart App Control also blocks unsigned DLLs a DAW loads (*"Smart App Control has blocked part of this app"*). |
| **Uninstaller** | Windows | Nice to have | Its UAC prompt says Publisher: Unknown. The installer script signs it along with the setup .exe once you sign anything. |

**Bottom line:** on the Mac, signing + notarizing is not optional for a product
people download (about $99 a year). On Windows everything still *works*
unsigned, but every buyer meets a scary warning; a certificate costs from about
$10 a month, and once you have one, signing every file is one command each.

## Mac

### Once

1. **Join the Apple Developer Program** ($99 a year) at
   <https://developer.apple.com/programs/> (as yourself, or as a company with a
   D-U-N-S number: the company name is then what users see).
2. **Create two certificates** (only the Account Holder can): in Xcode >
   Settings > Accounts > your team > Manage Certificates > **+**, add
   - **Developer ID Application**: signs the apps and plug-ins,
   - **Developer ID Installer**: signs the .pkg.

   They go into your login keychain. Check with
   `security find-identity -v` (both appear, as
   `"Developer ID Application: Your Name (TEAMID)"` and
   `"Developer ID Installer: Your Name (TEAMID)"`).
   **Back them up** with their private keys (Keychain Access > select both >
   Export > .p12, with a password); a lost private key means new certificates.
   They are valid for 5 years; timestamped signatures stay valid after that.
3. **Store your notarization credentials** in the keychain once. Make an
   app-specific password at <https://account.apple.com> (Sign-In and Security >
   App-Specific Passwords), then:

   ```sh
   xcrun notarytool store-credentials "hainstorm-notary" \
       --apple-id you@example.com --team-id TEAMID --password abcd-efgh-ijkl-mnop
   ```

   (For a build server, use an App Store Connect API key instead:
   `--key AuthKey_XXXX.p8 --key-id XXXX --issuer <uuid>`.)

### Every release

```sh
./build-mac.sh
export MAC_APP_IDENTITY="Developer ID Application: Your Name (TEAMID)"
export MAC_INSTALLER_IDENTITY="Developer ID Installer: Your Name (TEAMID)"
export MAC_NOTARY_PROFILE="hainstorm-notary"
installer/mac/build-installers.sh --notarize
```

This gives `dist/installers/LyricVideoMaker-<version>-mac.pkg` and
`AudioPlayground-<version>-mac.pkg`, signed, notarized and stapled: ready to upload.
Notarization takes a few minutes per installer (Apple's servers).

### What the script does (the manual commands)

For each product, on copies of the bundles from `dist/mac`:

1. Sign the code **inside out**, never with `--deep`: first the `ffmpeg` in
   each bundle's `Contents/Helpers`, then the bundle.

   ```sh
   codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "Lyric Video Maker.app/Contents/Helpers/ffmpeg"
   codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "Lyric Video Maker.app"
   # the same for Lyric Video Maker.vst3 and Lyric Video Maker.component
   codesign --verify --strict --deep --verbose=2 "Lyric Video Maker.app"
   ```

   Timing Lab also carries its masking model's runtime,
   `Timing Lab.app/Contents/Frameworks/libonnxruntime.dylib` (ONNX Runtime, as
   Microsoft releases it, signed ad hoc): sign it as the `ffmpeg` is, before
   the bundle (`installer/mac/build-timinglab-installer.sh` does). With the
   app's own signature the hardened runtime loads it; without, it refuses
   it, and Timing Lab's masking quietly falls back to colours and motion.

   `--options runtime` is the hardened runtime and `--timestamp` a secure
   timestamp: notarization requires both. No entitlements are needed: the apps
   only play audio (no microphone), load no plug-ins and use no JIT. (If the app
   ever records audio, add the `com.apple.security.device.audio-input`
   entitlement and an `NSMicrophoneUsageDescription`.)
2. Build the installer and sign it with the *Installer* identity:
   `productbuild ... --sign "$MAC_INSTALLER_IDENTITY" --timestamp LyricVideoMaker.pkg`.
3. Notarize and staple the installer:

   ```sh
   xcrun notarytool submit LyricVideoMaker.pkg --keychain-profile "$MAC_NOTARY_PROFILE" --wait
   xcrun stapler staple LyricVideoMaker.pkg
   ```

   Notarizing the .pkg covers everything inside it: Apple records a ticket for
   each signed bundle. Stapling attaches the ticket to the .pkg, so it opens
   even offline.

### Checking

```sh
spctl --assess --type install -vv dist/installers/LyricVideoMaker-1.0.0-mac.pkg
#   -> accepted, source=Notarized Developer ID
pkgutil --check-signature dist/installers/LyricVideoMaker-1.0.0-mac.pkg
# after installing:
spctl --assess -vv "/Applications/Lyric Video Maker.app"
codesign --verify --strict --deep -vv "/Library/Audio/Plug-Ins/VST3/Lyric Video Maker.vst3"
```

The real test: upload the .pkg somewhere, download it with Safari on another
Mac (so it gets the quarantine flag), and double-click it.

### When notarization fails

`build-installers.sh` prints Apple's log. The usual causes:
- something inside is unsigned (a new helper tool: sign it before its bundle),
- signed without `--timestamp` or without `--options runtime`,
- signed with an "Apple Development" certificate instead of "Developer ID",
- a bundle changed after signing (anything copied into it breaks the signature).

### Selling the app without the installer

If you also offer the app as a .zip or .dmg, notarize and staple the app
itself (a .pkg's ticket is not stapled to the app):

```sh
ditto -c -k --keepParent "Lyric Video Maker.app" LyricVideoMaker.zip
xcrun notarytool submit LyricVideoMaker.zip --keychain-profile "$MAC_NOTARY_PROFILE" --wait
xcrun stapler staple "Lyric Video Maker.app"   # then zip it again for download
```

Plug-in bundles handed out loose (a .vst3 in a .zip) are quarantined when
unzipped: unsigned or un-notarized, the DAW then refuses to load them with a
"cannot be opened because Apple cannot check it for malware" message. The
installer avoids this entirely.

### How inconvenient is skipping it on the Mac?

- **Unsigned or un-notarized .pkg** (signed but not notarized is treated the
  same): blocked on double-click. macOS 15 and later: *"LyricVideoMaker.pkg" Not
  Opened*, with only **Done** and **Move to Trash**. The way through is System
  Settings > Privacy & Security > scroll down > **Open Anyway** > confirm with
  the password (or `xattr -d com.apple.quarantine LyricVideoMaker.pkg` in Terminal).
  Up to macOS 14: right-click > Open > Open. Workable for you and friends, not
  for customers. **Verdict: required.**
- **Unsigned app / plug-ins inside a signed .pkg**: notarization rejects the
  package, so you are back to the case above. **Verdict: required.**
- **Not stapled**: works, but the first open needs internet to look up the
  ticket. **Verdict: always staple (the script does).**
- On Apple Silicon every binary needs at least an ad-hoc signature to run at
  all; the linker adds one automatically, which is why unsigned development
  builds still run on your own Mac.

## Windows

### Once: a code signing certificate

Any of these works with `signtool`:

1. **Azure Artifact Signing** (formerly Trusted Signing), about **$9.99 a
   month**: Microsoft verifies you and keeps the key; no USB token. Open to
   individuals in the USA and Canada, and to organizations in the USA, Canada,
   the EU and the UK. The cheapest and easiest if you qualify.
   <https://azure.microsoft.com/products/artifact-signing>
2. **An OV code signing certificate** from a certificate authority (Sectigo,
   DigiCert, SSL.com, Certum, GlobalSign...), roughly $200-500 a year. The key
   must live on a hardware token (mailed to you) or in the CA's cloud signing
   service. Since March 2026 certificates last at most 460 days, so plan on
   renewing every year.
3. **An EV certificate**: no longer worth the extra cost for this. Since 2024
   EV no longer skips SmartScreen; EV and OV both build reputation the same way.

About **SmartScreen reputation**: even a signed installer can show the
SmartScreen warning for its first days or weeks, until enough people have
downloaded it without trouble. The difference is that the reputation belongs
to your *certificate*, so it carries over to your next releases, and the
warning names you as the publisher. An unsigned file's reputation belongs to
that exact file: every new version starts from zero.

You also need **signtool.exe**, from the Windows SDK (installed with Visual
Studio's "Desktop development with C++"); the script finds it there.

### Every release

```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
$env:WINDOWS_SIGN_COMMAND = 'signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a $f'
powershell -ExecutionPolicy Bypass -File .\installer\windows\build-installers.ps1 -Sign
```

`WINDOWS_SIGN_COMMAND` signs one file: `$f` stands for the file and `$q` for a
double quote inside the command (use single quotes in PowerShell so `$f`
stays as it is). The script signs, in order:

1. `Lyric Video Maker.exe` and its `ffmpeg.exe`,
2. the plug-in DLL, `Lyric Video Maker.vst3\Contents\x86_64-win\Lyric Video Maker.vst3`, and its `ffmpeg.exe`,
3. then NSIS signs the uninstaller inside the setup and the setup .exe itself.

Examples of the sign command:

- **Certificate on a token or in your certificate store:**
  `signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a $f`
  (`/a` picks the best certificate; `/sha1 <thumbprint>` picks one exactly).
  A token may ask for its PIN for each file; most token drivers have a
  "single logon" setting.
- **Azure Artifact Signing** (after `az login`, with Microsoft's signing client
  tools installed and a `metadata.json` naming your account and certificate
  profile, as Microsoft's setup guide explains):
  `signtool sign /v /fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 /dlib $qC:\ArtifactSigning\Azure.CodeSigning.Dlib.dll$q /dmdf $qC:\ArtifactSigning\metadata.json$q $f`

Always keep the timestamp (`/tr ... /td SHA256`): without it signatures
expire with the certificate, and with 15-month certificates that is soon.

### Checking

```powershell
signtool verify /pa /v dist\installers\LyricVideoMaker-1.0.0-windows-setup.exe
```

Or right-click the file > Properties > Digital Signatures. After installing,
check `C:\Program Files\Hainstorm\Lyric Video Maker\Lyric Video Maker.exe` and
`C:\Program Files\Common Files\VST3\Lyric Video Maker.vst3\Contents\x86_64-win\Lyric Video Maker.vst3` the same way.

### How inconvenient is skipping it on Windows?

- **Unsigned installer**: the SmartScreen screen (*More info* > *Run anyway*),
  an "Unknown publisher" UAC prompt, and possibly a browser download warning.
  Tech-savvy musicians click through; others email you or ask for a refund.
  **Verdict: sign it before you sell.**
- **Unsigned app and ffmpeg.exe**: no prompt on a normal PC (files an
  installer writes are not marked as downloaded). On a PC with **Smart App
  Control** on (Windows 11; since the April 2026 update to 25H2 it can be
  switched on without reinstalling Windows), unknown unsigned programs are
  simply blocked. Antivirus tools also flag unsigned executables more often.
  **Verdict: sign them; it is free once you have the certificate.**
- **Unsigned VST3**: DAWs never check. Smart App Control can block the DLL
  when the DAW loads it. **Verdict: sign it too, same reason.**

## Sources

- Apple: [Notarizing macOS software before distribution](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution), [Developer ID](https://developer.apple.com/developer-id/)
- macOS 15 removes the right-click Gatekeeper bypass: [9to5Mac](https://9to5mac.com/2024/08/13/security-bite-apple-finally-making-it-harder-to-override-gatekeeper-is-a-telling-move/), [AppleInsider](https://appleinsider.com/inside/macos-sequoia/tips/whats-changed-in-runtime-protection-for-macos-sequoia)
- Packages and quarantine: [Apple Developer Forums](https://developer.apple.com/forums/thread/650288)
- Azure Artifact Signing: [pricing](https://azure.microsoft.com/pricing/details/trusted-signing/), [Microsoft's code signing options](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options)
- EV certificates no longer skip SmartScreen: [ToDesktop](https://www.todesktop.com/blog/posts/windows-apps-psa-ev-certs-do-not-grant-immediate-reputation-anymore), [ngrok](https://ngrok.com/blog/windows-ev-certificate)
- 460-day certificates from March 2026: [DigiCert](https://knowledge.digicert.com/alerts/code-signing-certificates-459-day-validity), [GlobalSign](https://www.globalsign.com/en/blog/code-signing-validity-changes)
- Smart App Control: [blocked part of this app](https://support.microsoft.com/en-US/Windows/Security/Threat-Malware-Protection/smart-app-control-has-blocked-part-of-this-app), [turning it on without reinstalling](https://textslashplain.com/2026/04/28/smart-app-control/)
