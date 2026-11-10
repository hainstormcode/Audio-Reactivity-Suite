; The Windows installer for Timing Lab (an app only: no plug-in), made with
; NSIS 3.09 or later (https://nsis.sourceforge.io: free, zlib licence,
; commercial use included). build-timinglab-installer.ps1 compiles it, passing:
;   /DVERSION=1.0.0           (from CMakeLists.txt)
;   /DDIST=<folder>           laid out like dist\windows (build-windows.ps1)
;   /DOUTDIR=<folder>         where the setup .exe goes
;   /DSIGN_INCLUDE=<file>     (optional) !finalize / !uninstfinalize lines that
;                             sign the installer and its uninstaller
;
; Installs C:\Program Files\Hainstorm\Timing Lab\Timing Lab.exe (+ ffmpeg.exe, onnxruntime.dll, SubjectModel\ and Whisper\),
; a Start menu entry, and double-click for .timinglab projects. Uninstalling
; leaves the user's looks, projects, settings and licence alone.
; (Lyric Video Maker and Audio Playground have installer.nsi: this script is
; Timing Lab's alone, so theirs stays as it is.)

Unicode true
ManifestDPIAware true

; An earlier NSIS does not guard the folder its uninstallers run from
; (CVE-2023-37378), and this one runs as administrator.
!if ${NSIS_PACKEDVERSION} < 0x03009000
  !error "NSIS 3.09 or later is needed (this is ${NSIS_VERSION}): the uninstallers of earlier versions have CVE-2023-37378"
!endif

!ifndef VERSION
  !error "Pass /DVERSION=<version> (build-timinglab-installer.ps1 does)"
!endif
!ifndef DIST
  !error "Pass /DDIST=<folder laid out like dist\windows> (build-timinglab-installer.ps1 does)"
!endif
!ifndef OUTDIR
  !define OUTDIR "${__FILEDIR__}\..\..\dist\installers"
!endif

!define PRODUCT "Timing Lab"
!define SLUG "TimingLab"
!define EXTENSION ".timinglab"
!define PROGID "Hainstorm.${SLUG}.Project"
; Where Windows lists the product under Installed apps, and where an update
; finds the installed version: never change it.
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Hainstorm ${PRODUCT}"
!define UNINSTALLER "Uninstall ${PRODUCT}.exe"

!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"
!include "Sections.nsh"

!ifdef SIGN_INCLUDE
  !include "${SIGN_INCLUDE}"
!endif

Name "${PRODUCT}"
OutFile "${OUTDIR}\${SLUG}-${VERSION}-windows-setup.exe"
InstallDir "$PROGRAMFILES64\Hainstorm\${PRODUCT}"
; Program Files and the file association: an administrator installs it.
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "Hainstorm"
ShowInstDetails nevershow
ShowUninstDetails nevershow

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "CompanyName" "Hainstorm"
VIAddVersionKey "FileDescription" "${PRODUCT} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Hainstorm"

; --- Pages -------------------------------------------------------------------------

!if /FileExists "${__FILEDIR__}\${PRODUCT}.ico"
  !define MUI_ICON "${__FILEDIR__}\${PRODUCT}.ico"
!endif
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_SMALLDESC

!define MUI_WELCOMEPAGE_TITLE "${PRODUCT} ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "This installs ${PRODUCT} on your computer: the app for making music videos from your clips and lyrics, timed to your song.$\r$\n$\r$\nClose ${PRODUCT} before you continue, so its files can be updated."
!insertmacro MUI_PAGE_WELCOME
!if /FileExists "${__FILEDIR__}\..\EULA.txt"
  !insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}\..\EULA.txt"
!endif
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "Setup has installed ${PRODUCT} on your computer."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Open ${PRODUCT}"
!define MUI_FINISHPAGE_RUN_FUNCTION OpenApp
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; --- What it installs ----------------------------------------------------------------

Section "${PRODUCT} app" SecApp
    SectionIn RO
    SetOutPath "$INSTDIR"
    File "${DIST}\${PRODUCT}\${PRODUCT}.exe"
    File "${DIST}\${PRODUCT}\ffmpeg.exe"
    File "${DIST}\${PRODUCT}\onnxruntime.dll" ; Runs the masking model (Microsoft, MIT).
    File "${__FILEDIR__}\..\..\THIRD_PARTY_NOTICES.md"
    File "/oname=TIMING_LAB_NOTICES.md" "${__FILEDIR__}\..\..\TimingLab\THIRD_PARTY_NOTICES.md" ; SAM 2, ONNX Runtime and whisper.cpp.
    File "${__FILEDIR__}\..\..\licenses\FFmpeg_LGPL.txt" ; The licence of the ffmpeg.exe beside the app.
    File "${__FILEDIR__}\..\..\licenses\OFL-1.1.txt" ; The bundled fonts' licences (THIRD_PARTY_NOTICES.md).
    File "${__FILEDIR__}\..\..\licenses\Apache-2.0.txt"
    File "${__FILEDIR__}\..\..\licenses\JUCE_components.txt" ; The libraries inside JUCE (THIRD_PARTY_NOTICES.md).
    File /nonfatal "${DIST}\${PRODUCT}\NVIDIA_nv-codec-headers_LICENSE.txt" ; Headers built into ffmpeg.exe, when it has them.
    File /nonfatal "${DIST}\${PRODUCT}\AMD_AMF_LICENSE.txt"
    SetOutPath "$INSTDIR\SubjectModel" ; The masking model (SAM 2.1 base plus, Apache-2.0).
    File "${DIST}\${PRODUCT}\SubjectModel\*.onnx"
    File "/oname=LICENSE.txt" "${__FILEDIR__}\..\..\TimingLab\Models\SubjectModel\LICENSE"
    SetOutPath "$INSTDIR\Whisper" ; Automatic subtitles' model (OpenAI Whisper base, MIT; whisper.cpp is built into the app).
    File "${DIST}\${PRODUCT}\Whisper\ggml-base.bin"
    SetOutPath "$INSTDIR"
    CreateShortcut "$SMPROGRAMS\${PRODUCT}.lnk" "$INSTDIR\${PRODUCT}.exe"

    ; Projects open in the app on double-click.
    WriteRegStr HKLM "Software\Classes\${EXTENSION}" "" "${PROGID}"
    WriteRegStr HKLM "Software\Classes\${EXTENSION}\OpenWithProgids" "${PROGID}" ""
    WriteRegStr HKLM "Software\Classes\${PROGID}" "" "${PRODUCT} project"
    WriteRegStr HKLM "Software\Classes\${PROGID}\DefaultIcon" "" "$INSTDIR\${PRODUCT}.exe,0"
    WriteRegStr HKLM "Software\Classes\${PROGID}\shell\open\command" "" '"$INSTDIR\${PRODUCT}.exe" "%1"'
    WriteRegStr HKLM "Software\Classes\Applications\${PRODUCT}.exe\SupportedTypes" "${EXTENSION}" ""
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)' ; SHCNE_ASSOCCHANGED
SectionEnd

Section /o "Desktop shortcut" SecDesktop
    CreateShortcut "$DESKTOP\${PRODUCT}.lnk" "$INSTDIR\${PRODUCT}.exe"
SectionEnd

Section "-Uninstaller"
    SetOutPath "$INSTDIR"
    WriteUninstaller "$INSTDIR\${UNINSTALLER}"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${PRODUCT}"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "Hainstorm"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\${UNINSTALLER}"'
    WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\${UNINSTALLER}" /S'
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${PRODUCT}.exe,0"
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "EstimatedSize" $0
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${SecApp} "The ${PRODUCT} application, in Program Files, with a Start menu entry."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "A shortcut to the app on the desktop."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

; --- Setup -----------------------------------------------------------------------------

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP "${PRODUCT} needs 64-bit Windows." /SD IDOK
        Abort
    ${EndIf}
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_ICONSTOP "${PRODUCT} needs Windows 10 or later." /SD IDOK
        Abort
    ${EndIf}
    SetRegView 64
    SetShellVarContext all
    ; An update goes where the installed version is.
    ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 != ""
        StrCpy $INSTDIR $0
    ${EndIf}
FunctionEnd

; Opened through Explorer: as the signed-in user, not as the administrator
; setup runs as, so settings and the licence land in their own profile.
Function OpenApp
    Exec '"$WINDIR\explorer.exe" "$INSTDIR\${PRODUCT}.exe"'
FunctionEnd

; --- Uninstall ------------------------------------------------------------------------

Function un.onInit
    SetRegView 64
    SetShellVarContext all
FunctionEnd

Section "Uninstall"
    Delete "$INSTDIR\${PRODUCT}.exe"
    Delete "$INSTDIR\ffmpeg.exe"
    Delete "$INSTDIR\onnxruntime.dll"
    RMDir /r "$INSTDIR\SubjectModel"
    RMDir /r "$INSTDIR\Whisper"
    Delete "$INSTDIR\THIRD_PARTY_NOTICES.md"
    Delete "$INSTDIR\TIMING_LAB_NOTICES.md"
    Delete "$INSTDIR\FFmpeg_LGPL.txt"
    Delete "$INSTDIR\OFL-1.1.txt"
    Delete "$INSTDIR\Apache-2.0.txt"
    Delete "$INSTDIR\JUCE_components.txt"
    Delete "$INSTDIR\NVIDIA_nv-codec-headers_LICENSE.txt"
    Delete "$INSTDIR\AMD_AMF_LICENSE.txt"
    Delete "$INSTDIR\${UNINSTALLER}"
    RMDir "$INSTDIR"
    RMDir "$PROGRAMFILES64\Hainstorm" ; Only when empty (the other apps may be there too).
    Delete "$SMPROGRAMS\${PRODUCT}.lnk"
    Delete "$DESKTOP\${PRODUCT}.lnk"

    ; The file association, leaving the extension alone if another program took it over.
    ReadRegStr $0 HKLM "Software\Classes\${EXTENSION}" ""
    ${If} $0 == "${PROGID}"
        DeleteRegValue HKLM "Software\Classes\${EXTENSION}" ""
    ${EndIf}
    DeleteRegValue HKLM "Software\Classes\${EXTENSION}\OpenWithProgids" "${PROGID}"
    DeleteRegKey /ifempty HKLM "Software\Classes\${EXTENSION}\OpenWithProgids"
    DeleteRegKey /ifempty HKLM "Software\Classes\${EXTENSION}"
    DeleteRegKey HKLM "Software\Classes\${PROGID}"
    DeleteRegKey HKLM "Software\Classes\Applications\${PRODUCT}.exe"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'

    DeleteRegKey HKLM "${UNINSTALL_KEY}"
SectionEnd
