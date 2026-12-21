#!/bin/bash
# Builds Lyric Video Maker and Audio Playground for macOS, universal (Apple Silicon + Intel,
# macOS 11 and later): the VST3 and AU plug-ins and the apps, each with its own
# `ffmpeg` program, so they run on any Mac (no Homebrew needed where they are
# installed). Then Timing Lab, the suite's video app (an app only), on its own
# step: a problem there never stops the other two from being built.
#
# Needs, once: Xcode or its Command Line Tools, and CMake (for example
# `brew install cmake`: used only while building).
#
#   ./build-mac.sh              build everything into dist/mac
#   ./build-mac.sh --install    also install: plug-ins into ~/Library/Audio/Plug-Ins,
#                               apps into ~/Applications
#
# FFmpeg is built under the LGPL (no --enable-gpl, no x264) and is never linked
# into the products: they run the `ffmpeg` program and send it the frames. Every
# encoder in it is Apple's own (VideoToolbox H.264 and ProRes, AudioToolbox AAC)
# except QuickTime Animation. See THIRD_PARTY_NOTICES.md.
#
# The first run downloads and builds nasm and a minimal FFmpeg for both
# architectures (a few minutes, into build-mac/); later runs reuse them.
# Results:
#   dist/mac/Lyric Video Maker.app, dist/mac/Audio Playground.app, dist/mac/Timing Lab.app
#   dist/mac/VST3/*.vst3, dist/mac/Components/*.component
# Each bundle carries its own `ffmpeg` (Contents/Helpers), which encodes the
# video and joins the audio to it on export.
set -euo pipefail
cd "$(dirname "$0")"
ROOT="$PWD"
WORK="$ROOT/build-mac"
SRC="$WORK/src"
MIN_MACOS=11.0
ARCHS=(arm64 x86_64)
JOBS=$(sysctl -n hw.ncpu)

INSTALL=0
for argument in "$@"; do
    case "$argument" in
        --install) INSTALL=1 ;;
        *) echo "Unknown option: $argument" >&2; exit 1 ;;
    esac
done

for tool in cmake clang make curl lipo; do
    command -v "$tool" > /dev/null || { echo "$tool not found: see the top of this script" >&2; exit 1; }
done

NASM_VERSION=2.16.03
NASM_SHA=1412a1c760bbd05db026b6c0d1657affd6631cd0a63cddb6f73cc6d4aa616148
FFMPEG_VERSION=7.1.6
FFMPEG_SHA=d1406dea139dba8b99409d78222272fe25fe30cc5dad7e11c70874f45e4ed17f

fetch() # url file sha256
{
    mkdir -p "$SRC"
    if [ ! -f "$SRC/$2" ]; then
        echo "Downloading $2"
        curl -fL --retry 3 -o "$SRC/$2.part" "$1"
        mv "$SRC/$2.part" "$SRC/$2"
    fi
    echo "$3  $SRC/$2" | shasum -a 256 -c - > /dev/null || { echo "Checksum mismatch: $SRC/$2 (delete it to download again)" >&2; exit 1; }
}

fetch "https://www.nasm.us/pub/nasm/releasebuilds/$NASM_VERSION/nasm-$NASM_VERSION.tar.xz" "nasm-$NASM_VERSION.tar.xz" "$NASM_SHA"
fetch "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" "ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA"

# nasm assembles FFmpeg's Intel code (a build tool only).
NASM="$WORK/tools/bin/nasm"
if [ ! -x "$NASM" ]; then
    rm -rf "$WORK/nasm-build" && mkdir -p "$WORK/nasm-build"
    tar xJf "$SRC/nasm-$NASM_VERSION.tar.xz" -C "$WORK/nasm-build" --strip-components 1
    (cd "$WORK/nasm-build" && ./configure --prefix="$WORK/tools" > /dev/null && make -j"$JOBS" > /dev/null && make install > /dev/null)
fi

# -4: LGPL, no x264; Apple's ProRes and AAC encoders; frames arrive on a pipe.
FFMPEG_ROOT="$WORK/ffmpeg-$FFMPEG_VERSION-lgpl-4"
UNIVERSAL="$FFMPEG_ROOT/universal"
HOST_ARCH=$(uname -m)

build_ffmpeg_for() # arch
{
    local arch=$1
    local prefix="$FFMPEG_ROOT/$arch"
    [ -f "$prefix/.done" ] && return
    rm -rf "$prefix" "$WORK/ffmpeg-$arch"
    local flags="-arch $arch -mmacosx-version-min=$MIN_MACOS"

    echo "Building FFmpeg $FFMPEG_VERSION ($arch, LGPL)"
    mkdir -p "$WORK/ffmpeg-$arch"
    tar xJf "$SRC/ffmpeg-$FFMPEG_VERSION.tar.xz" -C "$WORK/ffmpeg-$arch" --strip-components 1
    # Only what the products use, and no codec of FFmpeg's own that needs a
    # patent licence: raw frames in (a pipe); H.264 and ProRes 4444 by Apple's
    # VideoToolbox, QuickTime Animation, into MP4 / MOV; the bounced WAV joined
    # as AAC by Apple's AudioToolbox; scaling. Nothing found on this Mac by
    # chance (no autodetect), so no Homebrew libraries. No --enable-gpl and no
    # --enable-nonfree: the result is LGPL v2.1 or later.
    local cross=()
    [ "$arch" != "$HOST_ARCH" ] && cross=(--enable-cross-compile)
    (cd "$WORK/ffmpeg-$arch" \
        && ./configure --prefix="$prefix" --arch="$arch" --target-os=darwin ${cross[@]+"${cross[@]}"} \
                       --cc="clang" --extra-cflags="$flags" --extra-ldflags="$flags" \
                       --x86asmexe="$NASM" \
                       --enable-static --disable-shared --enable-pic --disable-doc --disable-debug \
                       --disable-autodetect --disable-network --disable-ffplay --disable-ffprobe \
                       --enable-videotoolbox --enable-audiotoolbox \
                       --disable-everything \
                       --enable-encoder=h264_videotoolbox,prores_videotoolbox,qtrle,aac_at \
                       --enable-decoder=rawvideo,pcm_s16le \
                       --enable-muxer=mp4,mov \
                       --enable-demuxer=rawvideo,mov,wav \
                       --enable-bsf=aac_adtstoasc,h264_mp4toannexb,extract_extradata \
                       --enable-protocol=file,pipe \
                       --enable-filter=abuffer,abuffersink,buffer,buffersink,aresample,aformat,anull,null,format,scale,atrim,trim \
                       > "$WORK/ffmpeg-$arch-configure.log" \
        && make -j"$JOBS" > /dev/null 2>&1 && make install > /dev/null)
    # Every export needs these, and none of it may be GPL.
    for encoder in H264_VIDEOTOOLBOX PRORES_VIDEOTOOLBOX QTRLE AAC_AT; do
        grep -q "CONFIG_${encoder}_ENCODER 1" "$WORK/ffmpeg-$arch/config_components.h" \
            || { echo "FFmpeg ($arch) was built without the $encoder encoder" >&2; exit 1; }
    done
    grep -q "define CONFIG_GPL 0" "$WORK/ffmpeg-$arch/config.h" && grep -q "define CONFIG_NONFREE 0" "$WORK/ffmpeg-$arch/config.h" \
        || { echo "FFmpeg ($arch) was not built under the LGPL" >&2; exit 1; }
    touch "$prefix/.done"
}

for arch in "${ARCHS[@]}"; do build_ffmpeg_for "$arch"; done

# One universal ffmpeg program, and the licence it ships under.
if [ ! -f "$UNIVERSAL/.done" ]; then
    rm -rf "$UNIVERSAL" && mkdir -p "$UNIVERSAL/bin"
    lipo -create "$FFMPEG_ROOT/arm64/bin/ffmpeg" "$FFMPEG_ROOT/x86_64/bin/ffmpeg" -output "$UNIVERSAL/bin/ffmpeg"
    cp "$WORK/ffmpeg-arm64/COPYING.LGPLv2.1" "$UNIVERSAL/COPYING.LGPLv2.1"
    touch "$UNIVERSAL/.done"
fi

# The plug-ins and the apps, universal, each carrying that ffmpeg.
BUILD="$WORK/build-release"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS" \
      -DLYRICVST_FFMPEG_EXE="$UNIVERSAL/bin/ffmpeg" -DLYRICVST_COPY_PLUGIN_AFTER_BUILD=OFF \
      -DLYRICVST_BUILD_TIMINGLAB=ON > /dev/null
cmake --build "$BUILD" --config Release -j"$JOBS" \
      --target LyricVST_VST3 LyricVST_AU LyricVST_Standalone AudioLab_VST3 AudioLab_AU AudioLab_Standalone
# Timing Lab on its own step (TimingLab/: nothing in it is the other two's).
TIMINGLAB_BUILT=1
cmake --build "$BUILD" --config Release -j"$JOBS" --target TimingLab_Standalone || TIMINGLAB_BUILT=0

DIST="$ROOT/dist/mac"
rm -rf "$DIST" && mkdir -p "$DIST/VST3" "$DIST/Components"
for product in LyricVST AudioLab; do
    artefacts="$BUILD/${product}_artefacts/Release"
    cp -R "$artefacts/Standalone/"*.app "$DIST/"
    cp -R "$artefacts/VST3/"*.vst3 "$DIST/VST3/"
    cp -R "$artefacts/AU/"*.component "$DIST/Components/"
done
if [ "$TIMINGLAB_BUILT" = 1 ]; then
    cp -R "$BUILD/TimingLab/TimingLab_artefacts/Release/Standalone/Timing Lab.app" "$DIST/"
fi

# Nothing may point outside the system: every bundle must run on a clean Mac.
for binary in "$DIST"/*.app/Contents/MacOS/* "$DIST"/*.app/Contents/Helpers/ffmpeg \
              "$DIST"/VST3/*.vst3/Contents/MacOS/* "$DIST"/VST3/*.vst3/Contents/Helpers/ffmpeg \
              "$DIST"/Components/*.component/Contents/MacOS/* "$DIST"/Components/*.component/Contents/Helpers/ffmpeg; do
    [ -f "$binary" ] || { echo "Missing: $binary" >&2; exit 1; }
    # (Indented lines are the libraries; the others name the file and architecture.)
    if otool -L "$binary" | grep -E '^[[:space:]]' | grep -v -E '^[[:space:]]+(/System/Library/|/usr/lib/)' | grep -q .; then
        echo "$binary links libraries outside macOS:" >&2
        otool -L "$binary" >&2
        exit 1
    fi
    lipo -info "$binary" | grep -q "arm64" && lipo -info "$binary" | grep -q "x86_64" \
        || { echo "$binary is not universal" >&2; exit 1; }
done
# The ffmpeg that ships says how it was built: it must not be a GPL one.
for helper in "$DIST"/*.app/Contents/Helpers/ffmpeg; do
    if "$helper" -hide_banner -buildconf | grep -q -E -e "--enable-(gpl|nonfree|libx264)"; then
        echo "$helper is a GPL build of FFmpeg: it cannot ship in a closed-source product" >&2
        exit 1
    fi
done
echo "Built (LGPL FFmpeg as a separate program, universal, self-contained): $DIST"

if [ "$INSTALL" = 1 ]; then
    mkdir -p ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/Components ~/Applications
    for bundle in "$DIST"/VST3/*.vst3; do rm -rf ~/Library/Audio/Plug-Ins/VST3/"$(basename "$bundle")"; cp -R "$bundle" ~/Library/Audio/Plug-Ins/VST3/; done
    for bundle in "$DIST"/Components/*.component; do rm -rf ~/Library/Audio/Plug-Ins/Components/"$(basename "$bundle")"; cp -R "$bundle" ~/Library/Audio/Plug-Ins/Components/; done
    for app in "$DIST"/*.app; do rm -rf ~/Applications/"$(basename "$app")"; cp -R "$app" ~/Applications/; done
    killall -q AudioComponentRegistrar 2> /dev/null || true # AU hosts see the new build.
    echo "Installed the plug-ins into ~/Library/Audio/Plug-Ins and the apps into ~/Applications"
fi
if [ "$TIMINGLAB_BUILT" != 1 ]; then
    echo "Timing Lab did not build (the errors are above); Lyric Video Maker and Audio Playground did." >&2
    exit 1
fi
