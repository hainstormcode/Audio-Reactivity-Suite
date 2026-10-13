# Builds the Windows installers from the build in dist\windows
# (build-windows.ps1 first): one setup .exe per product, each offering the
# app and the VST3 plug-in (both ticked; either can be left out).
#
#   powershell -ExecutionPolicy Bypass -File installer\windows\build-installers.ps1
#       unsigned: fine for trying it, but Windows warns everyone who downloads it
#   ... -Sign
#       signs the app, the plug-in, each ffmpeg.exe, the installer and its
#       uninstaller with the command in WINDOWS_SIGN_COMMAND (see SIGNING.md)
#   ... -Products "Lyric Video Maker"
#       only this product (default: Lyric Video Maker and Audio Playground)
#
# Needs NSIS 3.09 or later (free, zlib licence: commercial use included):
# https://nsis.sourceforge.io/Download (or `winget install NSIS.NSIS`).
#
# WINDOWS_SIGN_COMMAND is the signing command for one file, with $f where the
# file goes and $q for any quote inside it, e.g.
#   signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a $f
# signtool comes with the Windows SDK; this script finds it there.
#
# Results: dist\installers\LyricVideoMaker-<version>-windows-setup.exe and
# AudioPlayground-<version>-windows-setup.exe
# If installer\EULA.txt exists, the installer shows it and asks the user to agree;
# installer\windows\<product>.ico, if present, becomes the installer's icon.

param([switch]$Sign, [string[]]$Products = @("Lyric Video Maker", "Audio Playground"))
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root

$dist = "$root\dist\windows"
$out = "$root\dist\installers"
$stageRoot = "$root\build-windows\installer"

# Three numbers: the installer's version resource is "<version>.0".
$versionLine = Select-String -Path "$root\CMakeLists.txt" -Pattern '^project\(LyricVST VERSION ([0-9]+\.[0-9]+\.[0-9]+)[ )]' | Select-Object -First 1
if (-not $versionLine) { throw "No version (three numbers, as in 1.0.0) found in CMakeLists.txt" }
$version = $versionLine.Matches[0].Groups[1].Value

# NSIS's compiler: on the PATH, or where its installer puts it.
$makensis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
if (-not $makensis) {
    $makensis = @("${env:ProgramFiles(x86)}\NSIS\makensis.exe", "$env:ProgramFiles\NSIS\makensis.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $makensis) { throw "NSIS not found: install it from https://nsis.sourceforge.io/Download (or: winget install NSIS.NSIS)" }

if ($Sign) {
    $signCommand = $env:WINDOWS_SIGN_COMMAND
    if (-not $signCommand) { throw "Set WINDOWS_SIGN_COMMAND to your signing command, with `$f for the file (see SIGNING.md)" }
    # signtool from the newest Windows SDK, unless it is on the PATH already.
    if (-not (Get-Command signtool.exe -ErrorAction SilentlyContinue)) {
        $signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
        if ($signtool) { $env:PATH = "$($signtool.DirectoryName);$env:PATH" }
    }
}

# Signs one file with WINDOWS_SIGN_COMMAND (NSIS does the same for the installer
# and its uninstaller, through the include file made below).
function Sign-File($file) {
    $command = $signCommand.Replace('$q', '"').Replace('$f', "`"$file`"")
    cmd /c $command
    if ($LASTEXITCODE -ne 0) { throw "Signing failed: $file" }
}

New-Item -ItemType Directory -Force $out | Out-Null
foreach ($product in $Products) {
    if ($product -notin @("Lyric Video Maker", "Audio Playground")) { throw "Unknown product: $product" }
    foreach ($path in "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe", "$dist\VST3\$product.vst3") {
        if (-not (Test-Path $path)) { throw "Missing $path`: run build-windows.ps1 first" }
    }

    # A copy laid out like dist\windows, so signing never touches the build itself.
    $stage = "$stageRoot\$product"
    Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force "$stage\$product", "$stage\VST3" | Out-Null
    Copy-Item "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe" "$stage\$product"
    Copy-Item "$dist\VST3\$product.vst3" "$stage\VST3" -Recurse

    $nsisArgs = @("/V2", "/WX", "/DPRODUCT=$product", "/DVERSION=$version", "/DDIST=$stage", "/DOUTDIR=$out")
    if ($Sign) {
        Write-Host "Signing the $product app and plug-in"
        $binaries = @(Get-ChildItem "$stage" -Recurse -File | Where-Object { $_.Extension -in ".exe", ".vst3" })
        foreach ($binary in $binaries) { Sign-File $binary.FullName }
        # NSIS signs the setup .exe and its uninstaller after building each ("%1" is the file).
        $signLine = $signCommand.Replace('$q', '"').Replace('$f', '"%1"')
        if ($signLine.Contains('`')) { throw "WINDOWS_SIGN_COMMAND may not contain a backtick" }
        $signFile = "$stage\sign.nsh"
        # "= 0": a signing command that fails stops the build. NSIS ignores its
        # result otherwise, and only the setup .exe is verified below: an
        # unsigned uninstaller inside it would go unnoticed. (UTF8, with its
        # byte order mark: a certificate's path may not be ASCII.)
        Set-Content -Path $signFile -Encoding UTF8 -Value @("!finalize ``$signLine`` = 0", "!uninstfinalize ``$signLine`` = 0")
        $nsisArgs += "/DSIGN_INCLUDE=$signFile"
    }
    $nsisArgs += "$PSScriptRoot\installer.nsi"
    & $makensis @nsisArgs
    if ($LASTEXITCODE -ne 0) { throw "NSIS failed for $product" }

    $installer = "$out\$($product -replace ' ', '')-$version-windows-setup.exe"
    if ($Sign) {
        signtool verify /pa $installer | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The installer's signature does not verify: $installer" }
        Write-Host "Built (signed): $installer"
    }
    else {
        Write-Host "Built (UNSIGNED: Windows SmartScreen warns whoever downloads it; see SIGNING.md): $installer"
    }
}
