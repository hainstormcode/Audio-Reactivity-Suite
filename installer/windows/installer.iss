; The Windows installer for lyricVST or audioLAB (one script for both), made
; with Inno Setup 6.3 or later. build-installers.ps1 compiles it once per
; product, passing:
;   /DProduct=lyricVST or /DProduct=audioLAB
;   /DAppVersion=2.0.0        (from CMakeLists.txt)
;   /DDist=<folder>           laid out like dist\windows (build-windows.ps1)
;   /DOutputDir=<folder>      where the setup .exe goes
;   /DSign /Ssigntool=<cmd>   (optional) sign the installer and its uninstaller
;
; Installs:
;   the app:  C:\Program Files\Hainstorm\<product>\<product>.exe (+ ffmpeg.exe),
;             a Start menu entry, and double-click for .lyricvst / .audiolab projects
;   the VST3: C:\Program Files\Common Files\VST3\<product>.vst3 (every DAW looks there)
; Uninstalling leaves the user's presets, projects, settings and licence alone.

#ifndef Product
  #error Pass /DProduct=lyricVST or /DProduct=audioLAB (build-installers.ps1 does)
#endif
#ifndef AppVersion
  #error Pass /DAppVersion=<version> (build-installers.ps1 does)
#endif
#ifndef Dist
  #error Pass /DDist=<folder laid out like dist\windows> (build-installers.ps1 does)
#endif
#ifndef OutputDir
  #define OutputDir AddBackslash(SourcePath) + "..\..\dist\installers"
#endif

; Each product's AppId must never change: it is how an update finds the
; installed version (and how Windows lists it under Installed apps).
#if Product == "lyricVST"
  #define AppGuid "{{B4200347-BB63-4653-BCBE-9B959DC0E20B}"
  #define Extension ".lyricvst"
#elif Product == "audioLAB"
  #define AppGuid "{{F17F429E-18D4-470B-8366-950ACE6F4845}"
  #define Extension ".audiolab"
#else
  #error Product must be lyricVST or audioLAB
#endif
#define ProgId "Hainstorm." + Product + ".Project"
#define Eula AddBackslash(SourcePath) + "..\EULA.txt"
#define Icon AddBackslash(SourcePath) + Product + ".ico"

[Setup]
AppId={#AppGuid}
AppName={#Product}
AppVersion={#AppVersion}
AppVerName={#Product} {#AppVersion}
AppPublisher=Hainstorm
VersionInfoVersion={#AppVersion}
VersionInfoCompany=Hainstorm
VersionInfoDescription={#Product} Setup
DefaultDirName={autopf}\Hainstorm\{#Product}
DisableProgramGroupPage=yes
; The VST3 folder is in Common Files: an administrator installs it.
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
OutputDir={#OutputDir}
OutputBaseFilename={#Product}-{#AppVersion}-windows-setup
Compression=lzma2/max
SolidCompression=yes
UninstallDisplayName={#Product}
UninstallDisplayIcon={app}\{#Product}.exe
ChangesAssociations=yes
; Offers to close the app (and a DAW using the plug-in) so their files can be replaced.
CloseApplications=yes
#ifexist Eula
LicenseFile={#Eula}
#endif
#ifexist Icon
SetupIconFile={#Icon}
#endif
#ifdef Sign
SignTool=signtool
SignedUninstaller=yes
#endif

[Types]
Name: "full"; Description: "The app and the VST3 plug-in"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "app"; Description: "{#Product} app"; Types: full custom
Name: "vst3"; Description: "VST3 plug-in (for your DAW)"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Components: app; Flags: unchecked

[Files]
Source: "{#Dist}\{#Product}\{#Product}.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#Dist}\{#Product}\ffmpeg.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#Dist}\VST3\{#Product}.vst3\*"; DestDir: "{commoncf64}\VST3\{#Product}.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; An update replaces the whole plug-in bundle (no stale files from an older version).
Type: filesandordirs; Name: "{commoncf64}\VST3\{#Product}.vst3"; Components: vst3

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\{#Product}.vst3"

[Icons]
Name: "{autoprograms}\{#Product}"; Filename: "{app}\{#Product}.exe"; Components: app
Name: "{autodesktop}\{#Product}"; Filename: "{app}\{#Product}.exe"; Tasks: desktopicon

[Registry]
; Projects open in the app on double-click.
Root: HKA; Subkey: "Software\Classes\{#Extension}"; ValueType: string; ValueName: ""; ValueData: "{#ProgId}"; Flags: uninsdeletevalue uninsdeletekeyifempty; Components: app
Root: HKA; Subkey: "Software\Classes\{#Extension}\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue uninsdeletekeyifempty; Components: app
Root: HKA; Subkey: "Software\Classes\{#ProgId}"; ValueType: string; ValueName: ""; ValueData: "{#Product} project"; Flags: uninsdeletekey; Components: app
Root: HKA; Subkey: "Software\Classes\{#ProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#Product}.exe,0"; Components: app
Root: HKA; Subkey: "Software\Classes\{#ProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#Product}.exe"" ""%1"""; Components: app
Root: HKA; Subkey: "Software\Classes\Applications\{#Product}.exe\SupportedTypes"; ValueType: string; ValueName: "{#Extension}"; ValueData: ""; Flags: uninsdeletekey; Components: app

[Run]
; As the user who started the installer (not elevated), so settings and the licence land in their profile.
Filename: "{app}\{#Product}.exe"; Description: "{cm:LaunchProgram,{#Product}}"; Components: app; Flags: nowait postinstall skipifsilent runasoriginaluser

[Messages]
FinishedLabel=Setup has installed [name] on your computer.%n%nThe VST3 plug-in is in Common Files\VST3: if your DAW does not list it yet, rescan plug-ins or restart the DAW.%n%nUntil you activate it with the code from your purchase (Activate... on the export page), videos export with a watermark.
