# Builds Lyric Video Maker and Audio Playground for 64-bit Windows: the VST3 plug-ins and the
# apps (the plug-in running on its own: play a song, time it, export, no DAW).
# Then Timing Lab, the suite's video app (an app only), on its own step: a
# problem there never stops the other two from being built.
#
# Needs, once:
#   - Visual Studio 2022 or 2026, or the free Build Tools of either, with the
#     "Desktop development with C++" workload (MSVC, the Windows SDK and CMake
#     come with it). With several installed, the newest builds everything.
#   - Git for Windows.
#
# Run from a normal PowerShell in this folder:
#   powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
# Add -Install to also copy the plug-in into C:\Program Files\Common Files\VST3
# (run PowerShell as administrator for that).
# Audio Playground is the audio visualizer edition, built from the same code.
#
# The first run fetches vcpkg and builds the ffmpeg.exe program with the NVIDIA
# (NVENC) and AMD (AMF) GPU encoders (static, about 20-40 minutes); later runs
# reuse it. The GPU encoders load the graphics driver at run time, so the same
# build runs on any PC: without a supported card, exports use Windows' own
# H.264 encoder (Media Foundation) on the CPU.
#
# FFmpeg is built under the LGPL (no "gpl" feature, no x264) and is never
# linked into the products: they run ffmpeg.exe and send it the frames. H.264
# and AAC are encoded by Windows (Media Foundation) or the GPU, transparent
# videos as QuickTime Animation. See THIRD_PARTY_NOTICES.md.
#
# Everything ends up in dist\windows, laid out the way an installer ships it:
#   dist\windows\VST3\Lyric Video Maker.vst3, dist\windows\VST3\Audio Playground.vst3
#   dist\windows\Lyric Video Maker\Lyric Video Maker.exe, dist\windows\Audio Playground\Audio Playground.exe
#   dist\windows\Timing Lab\Timing Lab.exe
# each with ffmpeg.exe beside the binary (it encodes the video and attaches
# the audio on export).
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
$newestWithCpp = @("-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64")
$vs = & $vswhere @newestWithCpp -property installationPath
if (-not $vs) { throw "Visual Studio is installed without the C++ tools: add 'Desktop development with C++'." }
# The same Visual Studio for the developer shell and for CMake: its generator
# is named after the version, and another version's would build with whichever
# other Visual Studio is installed (or fail when there is none).
$vsVersion = [int]((& $vswhere @newestWithCpp -property installationVersion) -split "\.")[0]
$generator = @{ 17 = "Visual Studio 17 2022"; 18 = "Visual Studio 18 2026" }[$vsVersion]
if (-not $generator) { throw "Visual Studio $vsVersion is not one this script knows (2022 and 2026): add its CMake generator here." }
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64" | Out-Null
Require git "install Git for Windows"
Require cmake "add 'C++ CMake tools for Windows' in the Visual Studio Installer"

# vcpkg, for a static ffmpeg.exe (LGPL: never the "gpl" or "x264" features).
$triplet = "x64-windows-static"
# Always our own clone: Visual Studio's developer shell points VCPKG_ROOT at
# its bundled vcpkg, which only works with a vcpkg.json manifest.
$vcpkg = "$PSScriptRoot\build-windows\vcpkg"
$env:VCPKG_ROOT = $vcpkg
# At one commit, never whatever is newest that day: FFmpeg's version, its
# patches and the checksum of its source all follow from it, and so does the
# vcpkg program, so the ffmpeg.exe that ships is the one that was tested, the
# same from every machine. To move on, put a newer commit of
# github.com/microsoft/vcpkg here, build, and check the exports (FFmpeg is
# built again when this changes).
$vcpkgCommit = "0699a19d0c6386247ce50d4dedbb8217d484d536" # 8 October 2026
if (-not (Test-Path "$vcpkg\.git")) {
    git init --quiet $vcpkg
    if ($LASTEXITCODE -ne 0) { throw "Could not make $vcpkg" }
    git -C $vcpkg remote add origin https://github.com/microsoft/vcpkg.git
}
if ((git -C $vcpkg rev-parse --verify --quiet HEAD) -ne $vcpkgCommit) {
    git -C $vcpkg fetch --quiet --depth 1 origin $vcpkgCommit
    if ($LASTEXITCODE -ne 0) { throw "Could not fetch vcpkg at $vcpkgCommit" }
    git -C $vcpkg checkout --quiet --detach FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { throw "Could not check out vcpkg at $vcpkgCommit (remove build-windows\vcpkg and run again)" }
    # What another vcpkg built is made again: its program and its FFmpeg.
    Remove-Item "$vcpkg\vcpkg.exe", "$vcpkg\installed" -Recurse -Force -ErrorAction SilentlyContinue
}
if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
    & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$vcpkg\vcpkg.exe")) { throw "vcpkg could not be set up" }
}
# GPU encoders when this vcpkg can build them; each fallback drops one.
$ffmpegFeatures = "core,avcodec,avformat,avfilter,swscale,swresample,ffmpeg"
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
# What every export needs: Windows' H.264 and AAC encoders (Media Foundation)
# and, for Transparent background, QuickTime Animation with alpha.
$encoders = (& $ffmpegExe -hide_banner -encoders 2>$null) -join "`n"
foreach ($needed in "h264_mf", "aac_mf", "qtrle") {
    if ($encoders -notmatch "\s$needed\s") { throw "This FFmpeg has no $needed encoder: exports would fail" }
}
# It ships inside a closed-source product: it must be an LGPL build.
$buildConfiguration = (& $ffmpegExe -hide_banner -buildconf 2>$null) -join " "
if ($buildConfiguration -match "--enable-(gpl|nonfree|libx264)") {
    throw "This ffmpeg.exe is a GPL build (remove build-windows\vcpkg\installed and run again): it cannot ship in a closed-source product"
}

# Configure and build (static MSVC runtime: nothing else to install). The
# products link nothing from vcpkg: they only carry its ffmpeg.exe.
$build = "$PSScriptRoot\build-windows\plugin"
# A build folder made for another Visual Studio starts again: CMake does not
# move one to another generator.
$vsInstance = $vs.Replace("\", "/")
if (Test-Path "$build\CMakeCache.txt") {
    $made = @{}
    Select-String -Path "$build\CMakeCache.txt" -Pattern '^(CMAKE_GENERATOR|CMAKE_GENERATOR_INSTANCE):[A-Z]+=(.*)$' |
        ForEach-Object { $made[$_.Matches[0].Groups[1].Value] = $_.Matches[0].Groups[2].Value.Replace("\", "/") }
    if ($made["CMAKE_GENERATOR"] -ne $generator -or $made["CMAKE_GENERATOR_INSTANCE"] -ne $vsInstance) {
        Write-Host "The build folder was made for another Visual Studio: building everything again."
        Remove-Item $build -Recurse -Force
    }
}
cmake -S . -B $build -G $generator -A x64 "-DCMAKE_GENERATOR_INSTANCE=$vsInstance" `
    "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`$<`$<CONFIG:Debug>:Debug>" `
    -DLYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF `
    -DLYRICVST_BUILD_TIMINGLAB=ON `
    "-DLYRICVST_FFMPEG_EXE=$ffmpegExe"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
cmake --build $build --config Release --target LyricVST_VST3 AudioLab_VST3 LyricVST_Standalone AudioLab_Standalone --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

# The NVIDIA and AMD headers built into ffmpeg.exe are MIT: their licences
# (vcpkg keeps each port's) go beside every app, and the installers take them.
function Copy-GpuHeaderLicences($folder) {
    foreach ($port in @(@("ffnvcodec", "NVIDIA_nv-codec-headers_LICENSE.txt"), @("amd-amf", "AMD_AMF_LICENSE.txt"))) {
        $licence = "$vcpkg\installed\$triplet\share\$($port[0])\copyright"
        if (Test-Path $licence) { Copy-Item $licence "$folder\$($port[1])" }
    }
}

# Collect the plug-ins and the apps.
$dist = "$PSScriptRoot\dist\windows"
New-Item -ItemType Directory -Force "$dist\VST3" | Out-Null
foreach ($product in "LyricVST", "AudioLab") {
    $bundle = Get-ChildItem "$build\$($product)_artefacts\Release\VST3" -Filter "*.vst3" -Directory | Select-Object -First 1
    if (-not $bundle) { throw "The $product VST3 bundle was not produced" }
    Remove-Item "$dist\VST3\$($bundle.Name)" -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item $bundle.FullName "$dist\VST3" -Recurse
    Write-Host "Built: $dist\VST3\$($bundle.Name)"

    # The app, not the ffmpeg.exe the build copies beside it (which sorts before "Lyric Video Maker.exe").
    $app = Get-ChildItem "$build\$($product)_artefacts\Release\Standalone" -Filter "*.exe" -File |
        Where-Object { $_.Name -ne "ffmpeg.exe" } | Select-Object -First 1
    if (-not $app) { throw "The $product app was not produced" }
    $appFolder = "$dist\$($app.BaseName)"
    Remove-Item $appFolder -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $appFolder | Out-Null
    Copy-Item $app.FullName $appFolder
    Copy-Item $ffmpegExe "$appFolder\ffmpeg.exe"
    Copy-GpuHeaderLicences $appFolder
    Write-Host "Built: $appFolder\$($app.Name)"

    if ($Install) {
        $target = "$env:CommonProgramFiles\VST3"
        New-Item -ItemType Directory -Force $target | Out-Null
        Remove-Item "$target\$($bundle.Name)" -Recurse -Force -ErrorAction SilentlyContinue
        Copy-Item $bundle.FullName $target -Recurse
        Write-Host "Installed: $target\$($bundle.Name)"
    }
}

# Timing Lab (TimingLab/: nothing in it is the other two's), on its own step.
cmake --build $build --config Release --target TimingLab_Standalone --parallel
if ($LASTEXITCODE -ne 0) {
    Write-Warning "Timing Lab did not build (the errors are above); Lyric Video Maker and Audio Playground did."
    exit 1
}
$app = Get-ChildItem "$build\TimingLab\TimingLab_artefacts\Release\Standalone" -Filter "*.exe" -File |
    Where-Object { $_.Name -ne "ffmpeg.exe" } | Select-Object -First 1
if (-not $app) { throw "The Timing Lab app was not produced" }
$appFolder = "$dist\$($app.BaseName)"
Remove-Item $appFolder -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $appFolder | Out-Null
Copy-Item $app.FullName $appFolder
Copy-Item $ffmpegExe "$appFolder\ffmpeg.exe"
Copy-GpuHeaderLicences $appFolder
# Its masking model (TimingLab\Models) and the runtime that runs it, beside it.
$builtFolder = $app.DirectoryName
if ((Test-Path "$builtFolder\onnxruntime.dll") -and (Test-Path "$builtFolder\SubjectModel")) {
    Copy-Item "$builtFolder\onnxruntime.dll" $appFolder
    Copy-Item "$builtFolder\SubjectModel" $appFolder -Recurse
} else {
    Write-Warning "Timing Lab was built without its masking model (ONNX Runtime was not fetched): its masking uses colours and motion only."
}
# Whisper's model, for automatic subtitles (whisper.cpp itself is built in).
if (Test-Path "$builtFolder\Whisper") {
    Copy-Item "$builtFolder\Whisper" $appFolder -Recurse
} else {
    Write-Warning "Timing Lab was built without Whisper's model: Generate Subtitles will say it is missing."
}
Write-Host "Built: $appFolder\$($app.Name)"
