#!/bin/sh
# Exercise the package worker only in disposable, unprivileged folders.
set -eu
[ "$(/usr/bin/id -u)" -ne 0 ] || { echo "Run as a regular user" >&2; exit 1; }
worker="$(dirname "$0")/../installer/mac/migrate-legacy.sh"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
export HOME="$scratch/Studio User"
base="$HOME/Library/Audio/Plug-Ins"
au="$base/Components"
vst="$base/VST3"
fixture() {
    mkdir -p "$1/Contents"
    /usr/libexec/PlistBuddy -c "Add :CFBundleIdentifier string $2" "$1/Contents/Info.plist" >/dev/null
}
fixture "$au/lyricVST.component" com.hainstorm.lyricVST
fixture "$au/LyricVSTv2.component" com.other.Product
fixture "$vst/lyricVST.vst3" com.hainstorm.lyricVST
fixture "$vst/audioLAB.vst3" com.hainstorm.audioLAB
fixture "$scratch/elsewhere" com.hainstorm.audioLAB
ln -s "$scratch/elsewhere" "$au/audioLAB.component"
/bin/sh -s -- LyricVideoMaker au user < "$worker"
test -d "$au/lyricVST.component.disabled"
test ! -e "$au/lyricVST.component"
test -d "$vst/lyricVST.vst3"
test -d "$au/LyricVSTv2.component"
/bin/sh "$worker" AudioPlayground au "$HOME"
test -L "$au/audioLAB.component"
test -d "$vst/audioLAB.vst3"
/bin/sh "$worker" AudioPlayground vst3 "$HOME"
test -d "$vst/audioLAB.vst3.disabled"
test -d "$vst/lyricVST.vst3"
fixture "$vst/audioLAB.vst3" com.hainstorm.audioLAB
/bin/sh "$worker" AudioPlayground vst3 user
test -f "$vst/audioLAB.vst3/Contents/Info.plist"
test -f "$vst/audioLAB.vst3.disabled/Contents/Info.plist"
echo "Passed Mac migration scope, user paths, identifiers, symlinks and backup collisions"
