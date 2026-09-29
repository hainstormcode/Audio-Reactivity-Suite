# Builds the Windows installers from the build in dist\windows
# (build-windows.ps1 first): one setup .exe per product, each offering the
# app and the VST3 plug-in (both ticked; either can be left out).
#
#   powershell -ExecutionPolicy Bypass -File installer\windows\build-installers.ps1
#       unsigned: fine for trying it, but Windows warns everyone who downloads it
#   ... -Sign
#       signs the app, the plug-in, each ffmpeg.exe, the installer and its
#       uninstaller with the command in WINDOWS_SIGN_COMMAND (see SIGNING.md)
#   ... -Products lyricVST
#       only this product (default: lyricVST and audioLAB)
#
# Needs Inno Setup 6.3 or later: https://jrsoftware.org/isinfo.php
# (or `winget install JRSoftware.InnoSetup`).
#
# WINDOWS_SIGN_COMMAND is the signing command for one file, with $f where the
# file goes and $q for any quote inside it (Inno Setup's convention), e.g.
#   signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a $f
# signtool comes with the Windows SDK; this script finds it there.
#
# Results: dist\installers\<product>-<version>-windows-setup.exe
# If installer\EULA.txt exists, the installer shows it and asks the user to agree;
# installer\windows\<product>.ico, if present, becomes the installer's icon.

param([switch]$Sign, [string[]]$Products = @("lyricVST", "audioLAB"))
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root

$dist = "$root\dist\windows"
$out = "$root\dist\installers"
$stageRoot = "$root\build-windows\installer"

$version = (Select-String -Path "$root\CMakeLists.txt" -Pattern '^project\(LyricVST VERSION ([0-9.]+)').Matches[0].Groups[1].Value
if (-not $version) { throw "No version found in CMakeLists.txt" }

# Inno Setup's compiler: on the PATH, or where its installer puts it.
$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    $iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
              "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $iscc) { throw "Inno Setup 6 not found: install it from https://jrsoftware.org/isinfo.php (or: winget install JRSoftware.InnoSetup)" }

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

# Signs one file with WINDOWS_SIGN_COMMAND (as Inno Setup will for the installer).
function Sign-File($file) {
    $command = $signCommand.Replace('$q', '"').Replace('$f', "`"$file`"")
    cmd /c $command
    if ($LASTEXITCODE -ne 0) { throw "Signing failed: $file" }
}

New-Item -ItemType Directory -Force $out | Out-Null
foreach ($product in $Products) {
    if ($product -notin @("lyricVST", "audioLAB")) { throw "Unknown product: $product" }
    foreach ($path in "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe", "$dist\VST3\$product.vst3") {
        if (-not (Test-Path $path)) { throw "Missing $path`: run build-windows.ps1 first" }
    }

    # A copy laid out like dist\windows, so signing never touches the build itself.
    $stage = "$stageRoot\$product"
    Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force "$stage\$product", "$stage\VST3" | Out-Null
    Copy-Item "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe" "$stage\$product"
    Copy-Item "$dist\VST3\$product.vst3" "$stage\VST3" -Recurse

    $isccArgs = @("/Q", "/DProduct=$product", "/DAppVersion=$version", "/DDist=$stage", "/DOutputDir=$out")
    if ($Sign) {
        Write-Host "Signing the $product app and plug-in"
        $binaries = @(Get-ChildItem "$stage" -Recurse -File | Where-Object { $_.Extension -in ".exe", ".vst3" })
        foreach ($binary in $binaries) { Sign-File $binary.FullName }
        $isccArgs += "/DSign"
        $isccArgs += "/Ssigntool=$signCommand"
    }
    $isccArgs += "$PSScriptRoot\installer.iss"
    & $iscc @isccArgs
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed for $product" }

    $installer = "$out\$product-$version-windows-setup.exe"
    if ($Sign) {
        signtool verify /pa $installer | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The installer's signature does not verify: $installer" }
        Write-Host "Built (signed): $installer"
    }
    else {
        Write-Host "Built (UNSIGNED: Windows SmartScreen warns whoever downloads it; see SIGNING.md): $installer"
    }
}
