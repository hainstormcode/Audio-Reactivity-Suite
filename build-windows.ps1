# Builds lyricVST and audioLAB for 64-bit Windows: the VST3 plug-ins and the
# apps (the plug-in running on its own: play a song, time it, export, no DAW).
#
# Needs, once:
#   - Visual Studio 2022 or its free Build Tools, with the "Desktop development
#     with C++" workload (MSVC, the Windows SDK and CMake come with it).
#   - Git for Windows.
#
# Run from a normal PowerShell in this folder:
#   powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
# Add -Install to also copy the plug-in into C:\Program Files\Common Files\VST3
# (run PowerShell as administrator for that).
# audioLAB is the audio visualizer edition, built from the same code.
#
# The first run fetches vcpkg and builds FFmpeg with x264 and the NVIDIA
# (NVENC) and AMD (AMF) GPU encoders (static, about 20-40 minutes); later runs
# reuse it. The GPU encoders load the graphics driver at run time, so the same
# build runs on any PC: without a supported card, exports use the CPU.
#
# Everything ends up in dist\windows, laid out the way an installer ships it:
#   dist\windows\VST3\lyricVST.vst3, dist\windows\VST3\audioLAB.vst3
#   dist\windows\lyricVST\lyricVST.exe, dist\windows\audioLAB\audioLAB.exe
# each with ffmpeg.exe beside the binary (it attaches the audio on export).
# The apps run from their folders; nothing needs installing to try them.

param([switch]$Install)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Require($command, $hint) {
    if (-not (Get-Command $command -ErrorAction SilentlyContinue)) { throw "$command not found: $hint" }
}

# Put MSVC, CMake and the SDK on the PATH (Developer PowerShell environment).
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "Visual Studio (or its Build Tools) with 'Desktop development with C++' is not installed." }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio is installed without the C++ tools: add 'Desktop development with C++'." }
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64" | Out-Null
Require git "install Git for Windows"
Require cmake "add 'C++ CMake tools for Windows' in the Visual Studio Installer"

# vcpkg, with a static FFmpeg that includes x264 and the ffmpeg.exe tool.
$triplet = "x64-windows-static"
# Always our own clone: Visual Studio's developer shell points VCPKG_ROOT at
# its bundled vcpkg, which only works with a vcpkg.json manifest.
$vcpkg = "$PSScriptRoot\build-windows\vcpkg"
$env:VCPKG_ROOT = $vcpkg
if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
    if (-not (Test-Path $vcpkg)) { git clone --depth 1 https://github.com/microsoft/vcpkg.git $vcpkg }
    & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
}
# GPU encoders when this vcpkg can build them; each fallback drops one.
$ffmpegFeatures = "core,avcodec,avformat,avfilter,swscale,swresample,x264,gpl,ffmpeg"
$gpuFeatures = $null
foreach ($extra in @(",nvcodec,amf", ",nvcodec", "")) {
    & "$vcpkg\vcpkg.exe" install "ffmpeg[$ffmpegFeatures$extra]:$triplet" --recurse
    if ($LASTEXITCODE -eq 0) { $gpuFeatures = $extra; break }
    Write-Warning "FFmpeg did not build with '$extra'; trying with fewer GPU encoders."
}
if ($null -eq $gpuFeatures) { throw "vcpkg could not build FFmpeg" }
$ffmpegExe = "$vcpkg\installed\$triplet\tools\ffmpeg\ffmpeg.exe"
if (-not (Test-Path $ffmpegExe)) { throw "ffmpeg.exe was not built ($ffmpegExe)" }
$gpuEncoders = (& $ffmpegExe -hide_banner -encoders 2>$null | Select-String -Pattern "h264_nvenc|h264_amf" | ForEach-Object { ($_.Line.Trim() -split "\s+")[1] }) -join ", "
if ($gpuEncoders) { Write-Host "GPU encoders in this build: $gpuEncoders" }
else { Write-Warning "This FFmpeg has no GPU encoders: exports will always use the CPU." }
# Transparent background exports ProRes 4444 with alpha (FFmpeg's own
# prores_ks encoder, in every vcpkg FFmpeg with avcodec).
if (-not (& $ffmpegExe -hide_banner -encoders 2>$null | Select-String -Pattern "prores_ks" -Quiet)) {
    throw "This FFmpeg has no ProRes encoder (prores_ks): transparent exports would fail"
}

# Configure and build (static MSVC runtime, matching the static FFmpeg).
$build = "$PSScriptRoot\build-windows\plugin"
cmake -S . -B $build -G "Visual Studio 17 2022" -A x64 `
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkg\scripts\buildsystems\vcpkg.cmake" `
    "-DVCPKG_TARGET_TRIPLET=$triplet" `
    "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`$<`$<CONFIG:Debug>:Debug>" `
    -DLYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF `
    "-DLYRICVST_FFMPEG_EXE=$ffmpegExe"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
cmake --build $build --config Release --target LyricVST_VST3 AudioLab_VST3 LyricVST_Standalone AudioLab_Standalone --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

# Collect the plug-ins and the apps.
$dist = "$PSScriptRoot\dist\windows"
New-Item -ItemType Directory -Force "$dist\VST3" | Out-Null
foreach ($product in "LyricVST", "AudioLab") {
    $bundle = Get-ChildItem "$build\$($product)_artefacts\Release\VST3" -Filter "*.vst3" -Directory | Select-Object -First 1
    if (-not $bundle) { throw "The $product VST3 bundle was not produced" }
    Remove-Item "$dist\VST3\$($bundle.Name)" -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item $bundle.FullName "$dist\VST3" -Recurse
    Write-Host "Built: $dist\VST3\$($bundle.Name)"

    # The app, not the ffmpeg.exe the build copies beside it (which sorts before "lyricVST.exe").
    $app = Get-ChildItem "$build\$($product)_artefacts\Release\Standalone" -Filter "*.exe" -File |
        Where-Object { $_.Name -ne "ffmpeg.exe" } | Select-Object -First 1
    if (-not $app) { throw "The $product app was not produced" }
    $appFolder = "$dist\$($app.BaseName)"
    Remove-Item $appFolder -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $appFolder | Out-Null
    Copy-Item $app.FullName $appFolder
    Copy-Item $ffmpegExe "$appFolder\ffmpeg.exe"
    Write-Host "Built: $appFolder\$($app.Name)"

    if ($Install) {
        $target = "$env:CommonProgramFiles\VST3"
        New-Item -ItemType Directory -Force $target | Out-Null
        Remove-Item "$target\$($bundle.Name)" -Recurse -Force -ErrorAction SilentlyContinue
        Copy-Item $bundle.FullName $target -Recurse
        Write-Host "Installed: $target\$($bundle.Name)"
    }
}
