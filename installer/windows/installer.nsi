; The Windows installer for Lyric Video Maker or Audio Playground (one script for both), made
; with NSIS 3.09 or later (https://nsis.sourceforge.io: free, zlib licence,
; commercial use included). build-installers.ps1 compiles it once per
; product, passing:
;   "/DPRODUCT=Lyric Video Maker" or "/DPRODUCT=Audio Playground"
;   /DVERSION=1.0.0           (from CMakeLists.txt)
;   /DDIST=<folder>           laid out like dist\windows (build-windows.ps1)
;   /DOUTDIR=<folder>         where the setup .exe goes
;   /DSIGN_INCLUDE=<file>     (optional) !finalize / !uninstfinalize lines that
;                             sign the installer and its uninstaller
;
; Installs:
;   the app:  C:\Program Files\Hainstorm\<product>\<product>.exe (+ ffmpeg.exe),
;             a Start menu entry, and double-click for .lyricvideo / .audioplayground projects
;   the VST3: C:\Program Files\Common Files\VST3\<product>.vst3 (every DAW looks there)
; Uninstalling leaves the user's presets, projects, settings and licence alone.

Unicode true
ManifestDPIAware true

; An earlier NSIS does not guard the folder its uninstallers run from
; (CVE-2023-37378), and this one runs as administrator.
!if ${NSIS_PACKEDVERSION} < 0x03009000
  !error "NSIS 3.09 or later is needed (this is ${NSIS_VERSION}): the uninstallers of earlier versions have CVE-2023-37378"
!endif

!ifndef PRODUCT
  !error "Pass /DPRODUCT=Lyric Video Maker or /DPRODUCT=Audio Playground (build-installers.ps1 does)"
!endif
!ifndef VERSION
  !error "Pass /DVERSION=<version> (build-installers.ps1 does)"
!endif
!ifndef DIST
  !error "Pass /DDIST=<folder laid out like dist\windows> (build-installers.ps1 does)"
!endif
!ifndef OUTDIR
  !define OUTDIR "${__FILEDIR__}\..\..\dist\installers"
!endif

; SLUG: the name without spaces, for the setup's file name and the registry's
; file-type name.
!if "${PRODUCT}" == "Lyric Video Maker"
  !define EXTENSION ".lyricvideo"
  !define SLUG "LyricVideoMaker"
!else if "${PRODUCT}" == "Audio Playground"
  !define EXTENSION ".audioplayground"
  !define SLUG "AudioPlayground"
!else
  !error "PRODUCT must be Lyric Video Maker or Audio Playground"
!endif
!define PROGID "Hainstorm.${SLUG}.Project"
; Where Windows lists the product under Installed apps, and where an update
; finds the installed version: never change it.
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Hainstorm ${PRODUCT}"
!define UNINSTALLER "Uninstall ${PRODUCT}.exe"
!define VST3_DIR "$COMMONFILES64\VST3\${PRODUCT}.vst3"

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
; The VST3 folder is in Common Files: an administrator installs it.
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
!define MUI_WELCOMEPAGE_TEXT "This installs ${PRODUCT} on your computer: the app and the VST3 plug-in.$\r$\n$\r$\nClose ${PRODUCT} and your DAW before you continue, so their files can be updated."
!insertmacro MUI_PAGE_WELCOME
!if /FileExists "${__FILEDIR__}\..\EULA.txt"
  !insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}\..\EULA.txt"
!endif
!insertmacro MUI_PAGE_COMPONENTS
; The folder only matters for the app.
!define MUI_PAGE_CUSTOMFUNCTION_PRE SkipFolderWithoutApp
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "Setup has installed ${PRODUCT} on your computer.$\r$\n$\r$\nThe VST3 plug-in is in Common Files\VST3: if your DAW does not list it yet, rescan plug-ins or restart the DAW."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Open ${PRODUCT}"
!define MUI_FINISHPAGE_RUN_FUNCTION OpenApp
!define MUI_PAGE_CUSTOMFUNCTION_SHOW FinishPageShow
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; --- What it installs ----------------------------------------------------------------

Section "${PRODUCT} app" SecApp
    SetOutPath "$INSTDIR"
    File "${DIST}\${PRODUCT}\${PRODUCT}.exe"
    File "${DIST}\${PRODUCT}\ffmpeg.exe"
    File "${__FILEDIR__}\..\..\THIRD_PARTY_NOTICES.md"
    File "${__FILEDIR__}\..\..\licenses\FFmpeg_LGPL.txt" ; The licence of the ffmpeg.exe beside the app.
    File "${__FILEDIR__}\..\..\licenses\OFL-1.1.txt" ; The bundled fonts' licences (THIRD_PARTY_NOTICES.md).
    File "${__FILEDIR__}\..\..\licenses\Apache-2.0.txt"
    File "${__FILEDIR__}\..\..\licenses\JUCE_components.txt" ; The libraries inside JUCE (THIRD_PARTY_NOTICES.md).
    File /nonfatal "${DIST}\${PRODUCT}\NVIDIA_nv-codec-headers_LICENSE.txt" ; Headers built into ffmpeg.exe, when it has them.
    File /nonfatal "${DIST}\${PRODUCT}\AMD_AMF_LICENSE.txt"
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

Section "VST3 plug-in (for your DAW)" SecVst3
    ; An update replaces the whole bundle (no stale files from an older version).
    RMDir /r "${VST3_DIR}"
    SetOutPath "${VST3_DIR}"
    File /r "${DIST}\VST3\${PRODUCT}.vst3\*"
SectionEnd

Section /o "Desktop shortcut" SecDesktop
    ${If} ${SectionIsSelected} ${SecApp}
        CreateShortcut "$DESKTOP\${PRODUCT}.lnk" "$INSTDIR\${PRODUCT}.exe"
    ${EndIf}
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
    ${If} ${SectionIsSelected} ${SecApp}
        WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${PRODUCT}.exe,0"
    ${EndIf}
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
    ; Which parts are installed: an update offers the same ones.
    ${If} ${SectionIsSelected} ${SecApp}
        WriteRegDWORD HKLM "${UNINSTALL_KEY}" "App" 1
    ${Else}
        WriteRegDWORD HKLM "${UNINSTALL_KEY}" "App" 0
    ${EndIf}
    ${If} ${SectionIsSelected} ${SecVst3}
        WriteRegDWORD HKLM "${UNINSTALL_KEY}" "VST3" 1
    ${Else}
        WriteRegDWORD HKLM "${UNINSTALL_KEY}" "VST3" 0
    ${EndIf}
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    ${GetSize} "${VST3_DIR}" "/S=0K" $3 $1 $2
    IntOp $0 $0 + $3
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "EstimatedSize" $0
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${SecApp} "The ${PRODUCT} application, in Program Files, with a Start menu entry."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecVst3} "For Ableton Live, Cubase, Studio One, Reaper, FL Studio, Bitwig... Installed in Common Files\VST3."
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
    ; An update goes where the installed version is, with the same parts.
    ReadRegStr $0 HKLM "${UNINSTALL_KEY}" "InstallLocation"
    ${If} $0 != ""
        StrCpy $INSTDIR $0
        ReadRegDWORD $1 HKLM "${UNINSTALL_KEY}" "App"
        ${If} $1 == 0
            !insertmacro UnselectSection ${SecApp}
        ${EndIf}
        ReadRegDWORD $1 HKLM "${UNINSTALL_KEY}" "VST3"
        ${If} $1 == 0
            !insertmacro UnselectSection ${SecVst3}
        ${EndIf}
    ${EndIf}
FunctionEnd

Function SkipFolderWithoutApp
    ${IfNot} ${SectionIsSelected} ${SecApp}
        Abort
    ${EndIf}
FunctionEnd

Function FinishPageShow
    ${IfNot} ${SectionIsSelected} ${SecApp}
        ; Unticked as well as hidden: a hidden box that is still ticked would
        ; run OpenApp, and Explorer opens a folder window for a missing program.
        ${NSD_Uncheck} $mui.FinishPage.Run
        ShowWindow $mui.FinishPage.Run 0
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
    Delete "$INSTDIR\THIRD_PARTY_NOTICES.md"
    Delete "$INSTDIR\FFmpeg_LGPL.txt"
    Delete "$INSTDIR\OFL-1.1.txt"
    Delete "$INSTDIR\Apache-2.0.txt"
    Delete "$INSTDIR\JUCE_components.txt"
    Delete "$INSTDIR\NVIDIA_nv-codec-headers_LICENSE.txt"
    Delete "$INSTDIR\AMD_AMF_LICENSE.txt"
    Delete "$INSTDIR\${UNINSTALLER}"
    RMDir "$INSTDIR"
    RMDir "$PROGRAMFILES64\Hainstorm" ; Only when empty (Audio Playground may be there too).
    RMDir /r "${VST3_DIR}"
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
