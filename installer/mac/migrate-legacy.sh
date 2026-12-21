#!/bin/sh
# Disable only this product's former names and identifiers. Leave a
# recoverable bundle instead of recursively deleting anything.
set -eu
case "$1" in
    LyricVideoMaker)
        names="lyricVST LyricVSTv2"
        ids="com.hainstorm.LyricVSTv2 com.hainstorm.lyricVST com.hainstorm.LyricVST" ;;
    AudioPlayground)
        names="audioLAB"
        ids="com.hainstorm.audioLAB" ;;
    *) exit 1 ;;
esac
case "$2" in
    au) directory=Components; extension=component ;;
    vst3) directory=VST3; extension=vst3 ;;
    *) exit 1 ;;
esac
case "$3" in
    user)
        [ "$(/usr/bin/id -u)" -ne 0 ] || exit 1
        root=$HOME ;;
    /*) root=$3 ;;
    *) exit 1 ;;
esac
case "$root" in /*) ;; *) exit 1 ;; esac

folder=${root%/}
for part in Library Audio Plug-Ins "$directory"; do
    folder="$folder/$part"
    [ ! -L "$folder" ] && [ -d "$folder" ] || exit 0
done
for name in $names; do
    bundle="$folder/$name.$extension"
    [ ! -L "$bundle" ] && [ -d "$bundle" ] && [ ! -L "$bundle/Contents" ] || continue
    plist="$bundle/Contents/Info.plist"
    [ ! -L "$plist" ] && [ -f "$plist" ] || continue
    identifier=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$plist" 2>/dev/null) || continue
    for expected in $ids; do
        [ "$identifier" = "$expected" ] || continue
        backup="$bundle.disabled"
        if [ -e "$backup" ] || [ -L "$backup" ]; then
            echo "Existing backup preserved. Skipping $bundle" >&2
        else
            /bin/mv -n "$bundle" "$backup"
        fi
        break
    done
done
