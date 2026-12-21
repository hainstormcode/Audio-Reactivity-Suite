#!/bin/bash
# Builds Timing Lab's Mac installer from the build in dist/mac (./build-mac.sh
# first): a .pkg that installs the app (Timing Lab is an app only: no
# plug-in). Lyric Video Maker's and Audio Playground's installers are
# build-installers.sh's.
#
#   installer/mac/build-timinglab-installer.sh              unsigned: for trying
#                                                           the installer on your own Mac only
#   installer/mac/build-timinglab-installer.sh --sign       signed with your Developer ID
#   installer/mac/build-timinglab-installer.sh --notarize   signed, notarized by Apple and
#                                                           stapled: what you give to customers
#
# Signing reads these (SIGNING.md explains how to get each one):
#   MAC_APP_IDENTITY        "Developer ID Application: Your Name (TEAMID)"
#   MAC_INSTALLER_IDENTITY  "Developer ID Installer: Your Name (TEAMID)"
#   MAC_NOTARY_PROFILE      the name given to `xcrun notarytool store-credentials`
#
# Result: dist/installers/TimingLab-<version>-mac.pkg, installing
#   /Applications/Timing Lab.app
# If installer/EULA.txt exists, the installer shows it and asks the user to agree.
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT="$PWD"
DIST="$ROOT/dist/mac"
OUT="$ROOT/dist/installers"
WORK="$ROOT/build-mac/installer/TimingLab"
MIN_MACOS=11.0
PRODUCT="Timing Lab"
SLUG="TimingLab"
ID="timinglab"

SIGN=0
NOTARIZE=0
for argument in "$@"; do
    case "$argument" in
        --sign) SIGN=1 ;;
        --notarize) SIGN=1; NOTARIZE=1 ;;
        *) echo "Unknown option: $argument (see the top of this script)" >&2; exit 1 ;;
    esac
done

for tool in pkgbuild productbuild ditto xattr /usr/libexec/PlistBuddy; do
    command -v "$tool" > /dev/null || { echo "$tool not found: this script runs on a Mac" >&2; exit 1; }
done
if [ "$SIGN" = 1 ]; then
    [ -n "${MAC_APP_IDENTITY:-}" ] || { echo "Set MAC_APP_IDENTITY to your \"Developer ID Application: ...\" identity (SIGNING.md)" >&2; exit 1; }
    [ -n "${MAC_INSTALLER_IDENTITY:-}" ] || { echo "Set MAC_INSTALLER_IDENTITY to your \"Developer ID Installer: ...\" identity (SIGNING.md)" >&2; exit 1; }
fi
if [ "$NOTARIZE" = 1 ]; then
    [ -n "${MAC_NOTARY_PROFILE:-}" ] || { echo "Set MAC_NOTARY_PROFILE to your notarytool keychain profile (SIGNING.md)" >&2; exit 1; }
fi

VERSION=$(sed -n 's/^project(LyricVST VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$VERSION" ] || { echo "No version found in CMakeLists.txt" >&2; exit 1; }

APP="$DIST/$PRODUCT.app"
[ -d "$APP" ] || { echo "Missing $APP: run ./build-mac.sh first" >&2; exit 1; }

rm -rf "$WORK"
mkdir -p "$WORK/components" "$WORK/resources" "$WORK/root-app/Applications"
ditto "$APP" "$WORK/root-app/Applications/$PRODUCT.app"
# Finder metadata makes codesign fail ("resource fork ... not allowed").
xattr -cr "$WORK"

if [ "$SIGN" = 1 ]; then
    echo "Signing the $PRODUCT app"
    bundle="$WORK/root-app/Applications/$PRODUCT.app"
    # Inside out: the bundled ffmpeg and the masking model's runtime
    # (Contents/Frameworks/libonnxruntime.dylib: with the app's own signature,
    # or the hardened runtime will not load it) first, then the app (never
    # --deep), with the hardened runtime and a secure timestamp, which
    # notarization requires.
    for helper in "$bundle/Contents/Helpers/"* "$bundle/Contents/Frameworks/"*.dylib; do
        if [ -f "$helper" ]; then
            codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "$helper"
        fi
    done
    codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "$bundle"
    codesign --verify --strict --deep --verbose=1 "$bundle"
fi

# The app's component package: always installed where the installer says,
# and always what it carries (see build-installers.sh for why both matter).
plist="$WORK/components/$SLUG-app.plist"
pkgbuild --analyze --root "$WORK/root-app" "$plist" > /dev/null
index=0
while /usr/libexec/PlistBuddy -c "Print :$index" "$plist" > /dev/null 2>&1; do
    for key in BundleIsRelocatable BundleIsVersionChecked; do
        /usr/libexec/PlistBuddy -c "Delete :$index:$key" "$plist" > /dev/null 2>&1 || true
        /usr/libexec/PlistBuddy -c "Add :$index:$key bool false" "$plist"
    done
    index=$((index + 1))
done
pkgbuild --root "$WORK/root-app" --component-plist "$plist" --identifier "com.hainstorm.$ID.app" --version "$VERSION" \
         --install-location / "$WORK/components/$SLUG-app.pkg" > /dev/null

cat > "$WORK/resources/welcome.html" << HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>$PRODUCT $VERSION</h2>
<p>Music videos from your clips and lyrics, timed to your song: layers of video and words, effects for each clip,
transitions between them, and subjects cut out of their footage.</p>
<p>Smart masking requires macOS 13.4 or later. Earlier supported versions use basic color and motion tracking.</p>
<p>This installs <b>the $PRODUCT app</b> in Applications. Your looks and projects are kept.</p>
</body></html>
HTML
cat > "$WORK/resources/conclusion.html" << HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>$PRODUCT is installed</h2>
<p>Open <b>$PRODUCT</b> from Applications.</p>
</body></html>
HTML
license_line=""
if [ -f "$ROOT/installer/EULA.txt" ]; then
    cp "$ROOT/installer/EULA.txt" "$WORK/resources/EULA.txt"
    license_line='<license file="EULA.txt"/>'
fi
cat > "$WORK/distribution.xml" << XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$PRODUCT $VERSION</title>
    <organization>com.hainstorm</organization>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <volume-check>
        <allowed-os-versions>
            <os-version min="$MIN_MACOS"/>
        </allowed-os-versions>
    </volume-check>
    <welcome file="welcome.html" mime-type="text/html"/>
    $license_line
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <choices-outline>
        <line choice="app"/>
    </choices-outline>
    <choice id="app" title="$PRODUCT app" description="The $PRODUCT application, in /Applications.">
        <pkg-ref id="com.hainstorm.$ID.app"/>
    </choice>
    <pkg-ref id="com.hainstorm.$ID.app" version="$VERSION" onConclusion="none">$SLUG-app.pkg</pkg-ref>
</installer-gui-script>
XML

mkdir -p "$OUT"
pkg="$OUT/$SLUG-$VERSION-mac.pkg"
rm -f "$pkg"
sign_args=()
if [ "$SIGN" = 1 ]; then sign_args=(--sign "$MAC_INSTALLER_IDENTITY" --timestamp); fi
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK/components" \
             --resources "$WORK/resources" ${sign_args[@]+"${sign_args[@]}"} "$pkg" > /dev/null

if [ "$NOTARIZE" = 1 ]; then
    echo "Notarizing $(basename "$pkg") (usually a few minutes)"
    result=$(xcrun notarytool submit "$pkg" --keychain-profile "$MAC_NOTARY_PROFILE" --wait --output-format json)
    status=$(printf '%s' "$result" | sed -n 's/.*"status" *: *"\([^"]*\)".*/\1/p')
    if [ "$status" != "Accepted" ]; then
        submission=$(printf '%s' "$result" | sed -n 's/.*"id" *: *"\([^"]*\)".*/\1/p')
        echo "Notarization failed ($status). Apple's log:" >&2
        [ -n "$submission" ] && xcrun notarytool log "$submission" --keychain-profile "$MAC_NOTARY_PROFILE" >&2
        exit 1
    fi
    xcrun stapler staple "$pkg" > /dev/null
    spctl --assess --type install --verbose "$pkg"
    echo "Built (signed, notarized): $pkg"
elif [ "$SIGN" = 1 ]; then
    echo "Built (signed, not notarized: Macs that download it will refuse it): $pkg"
else
    echo "Built (UNSIGNED: for testing on this Mac only; see SIGNING.md): $pkg"
fi
