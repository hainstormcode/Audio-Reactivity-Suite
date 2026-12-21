# Builds Timing Lab's Windows installer from the build in dist\windows
# (build-windows.ps1 first): a setup .exe that installs the app (Timing Lab
# is an app only: no plug-in). Lyric Video Maker's and Audio Playground's
# installers are build-installers.ps1's.
#
#   powershell -ExecutionPolicy Bypass -File installer\windows\build-timinglab-installer.ps1
#       unsigned: fine for trying it, but Windows warns everyone who downloads it
#   ... -Sign
#       signs the app, its ffmpeg.exe, the installer and its uninstaller with
#       the command in WINDOWS_SIGN_COMMAND (see SIGNING.md)
#
# Needs NSIS 3.09 or later (free, zlib licence: commercial use included):
# https://nsis.sourceforge.io/Download (or `winget install NSIS.NSIS`).
#
# Result: dist\installers\TimingLab-<version>-windows-setup.exe
# If installer\EULA.txt exists, the installer shows it and asks the user to
# agree; installer\windows\Timing Lab.ico is the installer's icon.

param([switch]$Sign)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $root

$product = "Timing Lab"
$dist = "$root\dist\windows"
$out = "$root\dist\installers"
$stage = "$root\build-windows\installer\TimingLab"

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
    if (-not (Get-Command signtool.exe -ErrorAction SilentlyContinue)) {
        $signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
        if ($signtool) { $env:PATH = "$($signtool.DirectoryName);$env:PATH" }
    }
}

function Sign-File($file) {
    $command = $signCommand.Replace('$q', '"').Replace('$f', "`"$file`"")
    cmd /c $command
    if ($LASTEXITCODE -ne 0) { throw "Signing failed: $file" }
}

foreach ($path in "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe", "$dist\$product\onnxruntime.dll",
                  "$dist\$product\SubjectModel\encoder.onnx", "$dist\$product\Whisper\ggml-base.bin") {
    if (-not (Test-Path $path)) { throw "Missing $path`: run build-windows.ps1 first" }
}

# A copy laid out like dist\windows, so signing never touches the build itself.
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$stage\$product", $out | Out-Null
Copy-Item "$dist\$product\$product.exe", "$dist\$product\ffmpeg.exe", "$dist\$product\onnxruntime.dll" "$stage\$product"
Copy-Item "$dist\$product\SubjectModel" "$stage\$product" -Recurse
Copy-Item "$dist\$product\Whisper" "$stage\$product" -Recurse

$nsisArgs = @("/V2", "/WX", "/DVERSION=$version", "/DDIST=$stage", "/DOUTDIR=$out")
if ($Sign) {
    Write-Host "Signing the $product app"
    foreach ($binary in @(Get-ChildItem "$stage" -Recurse -File -Filter "*.exe")) { Sign-File $binary.FullName }
    # NSIS signs the setup .exe and its uninstaller after building each ("%1" is the file).
    $signLine = $signCommand.Replace('$q', '"').Replace('$f', '"%1"')
    if ($signLine.Contains('`')) { throw "WINDOWS_SIGN_COMMAND may not contain a backtick" }
    $signFile = "$stage\sign.nsh"
    # "= 0": a signing command that fails stops the build (see build-installers.ps1).
    Set-Content -Path $signFile -Encoding UTF8 -Value @("!finalize ``$signLine`` = 0", "!uninstfinalize ``$signLine`` = 0")
    $nsisArgs += "/DSIGN_INCLUDE=$signFile"
}
$nsisArgs += "$PSScriptRoot\timinglab.nsi"
& $makensis @nsisArgs
if ($LASTEXITCODE -ne 0) { throw "NSIS failed for $product" }

$installer = "$out\TimingLab-$version-windows-setup.exe"
if ($Sign) {
    signtool verify /pa $installer | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "The installer's signature does not verify: $installer" }
    Write-Host "Built (signed): $installer"
}
else {
    Write-Host "Built (UNSIGNED: Windows SmartScreen warns whoever downloads it; see SIGNING.md): $installer"
}
