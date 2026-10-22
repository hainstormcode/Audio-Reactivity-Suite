#!/bin/bash
# Builds the Mac installers from the build in dist/mac (./build-mac.sh first):
# one .pkg per product, each offering the app, the VST3 and the Audio Unit
# (all three ticked; Customize unticks any of them).
#
#   installer/mac/build-installers.sh              unsigned: for trying the installer
#                                                  on your own Mac only
#   installer/mac/build-installers.sh --sign       signed with your Developer ID
#   installer/mac/build-installers.sh --notarize   signed, notarized by Apple and
#                                                  stapled: what you give to customers
#   ... [LVM] [AP]                                 only this product (default: both)
#
# Signing reads these (SIGNING.md explains how to get each one):
#   MAC_APP_IDENTITY        "Developer ID Application: Your Name (TEAMID)"
#   MAC_INSTALLER_IDENTITY  "Developer ID Installer: Your Name (TEAMID)"
#   MAC_NOTARY_PROFILE      the name given to `xcrun notarytool store-credentials`
#
# Results: dist/installers/LyricVideoMaker-<version>-mac.pkg and
# AudioPlayground-<version>-mac.pkg, each installing
#   /Applications/<product>.app
#   /Library/Audio/Plug-Ins/VST3/<product>.vst3
#   /Library/Audio/Plug-Ins/Components/<product>.component
# If installer/EULA.txt exists, the installer shows it and asks the user to agree.
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT="$PWD"
DIST="$ROOT/dist/mac"
OUT="$ROOT/dist/installers"
WORK="$ROOT/build-mac/installer"
MIN_MACOS=11.0

SIGN=0
NOTARIZE=0
PRODUCTS=()
for argument in "$@"; do
    case "$argument" in
        --sign) SIGN=1 ;;
        --notarize) SIGN=1; NOTARIZE=1 ;;
        LVM|lvm) PRODUCTS+=("Lyric Video Maker") ;;
        AP|ap) PRODUCTS+=("Audio Playground") ;;
        *) echo "Unknown option: $argument (see the top of this script)" >&2; exit 1 ;;
    esac
done
if [ ${#PRODUCTS[@]} -eq 0 ]; then PRODUCTS=("Lyric Video Maker" "Audio Playground"); fi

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

# Signs a bundle inside out: the bundled ffmpeg first, then the bundle itself
# (never --deep), with the hardened runtime and a secure timestamp, which
# notarization requires.
sign_bundle() # bundle
{
    local bundle=$1
    if [ -d "$bundle/Contents/Helpers" ]; then
        for helper in "$bundle/Contents/Helpers/"*; do
            if [ -f "$helper" ]; then
                codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "$helper"
            fi
        done
    fi
    codesign --force --timestamp --options runtime --sign "$MAC_APP_IDENTITY" "$bundle"
    codesign --verify --strict --deep --verbose=1 "$bundle"
}

# One component package: everything under `root` installs to the same path under /.
make_component() # root identifier output.pkg [scripts folder]
{
    local root=$1 identifier=$2 output=$3
    local extra=()
    if [ $# -ge 4 ]; then extra=(--scripts "$4"); fi
    local plist="${output%.pkg}.plist"
    pkgbuild --analyze --root "$root" "$plist" > /dev/null
    # Always install where the installer says. By default the Installer "updates"
    # a bundle with the same ID wherever it finds one (a build in ~/Applications,
    # an old copy on another disk) instead of installing it in /Applications.
    # And always install what it carries: by default the Installer skips a
    # bundle when the one already there has a higher version ("Skipping
    # component ... because the version 2.0.0 is already installed" in
    # /var/log/install.log), so going back to an earlier version, or numbering
    # down (2.0.0 to 1.0.0), installed nothing while saying it had succeeded.
    local index=0
    while /usr/libexec/PlistBuddy -c "Print :$index" "$plist" > /dev/null 2>&1; do
        for key in BundleIsRelocatable BundleIsVersionChecked; do
            /usr/libexec/PlistBuddy -c "Delete :$index:$key" "$plist" > /dev/null 2>&1 || true
            /usr/libexec/PlistBuddy -c "Add :$index:$key bool false" "$plist"
        done
        index=$((index + 1))
    done
    pkgbuild --root "$root" --component-plist "$plist" --identifier "$identifier" --version "$VERSION" \
             --install-location / ${extra[@]+"${extra[@]}"} "$output" > /dev/null
}

notarize() # file
{
    echo "Notarizing $(basename "$1") (usually a few minutes)"
    local result status id
    result=$(xcrun notarytool submit "$1" --keychain-profile "$MAC_NOTARY_PROFILE" --wait --output-format json)
    status=$(printf '%s' "$result" | sed -n 's/.*"status" *: *"\([^"]*\)".*/\1/p')
    if [ "$status" != "Accepted" ]; then
        id=$(printf '%s' "$result" | sed -n 's/.*"id" *: *"\([^"]*\)".*/\1/p')
        echo "Notarization failed ($status). Apple's log:" >&2
        [ -n "$id" ] && xcrun notarytool log "$id" --keychain-profile "$MAC_NOTARY_PROFILE" >&2
        exit 1
    fi
    xcrun stapler staple "$1" > /dev/null
}

mkdir -p "$OUT"
for product in "${PRODUCTS[@]}"; do
    # File names and package identifiers take the name without its spaces.
    slug=$(printf '%s' "$product" | tr -d ' ')
    id=$(printf '%s' "$slug" | tr '[:upper:]' '[:lower:]')
    app="$DIST/$product.app"
    vst3="$DIST/VST3/$product.vst3"
    au="$DIST/Components/$product.component"
    for bundle in "$app" "$vst3" "$au"; do
        [ -d "$bundle" ] || { echo "Missing $bundle: run ./build-mac.sh first" >&2; exit 1; }
    done

    work="$WORK/$slug"
    rm -rf "$work"
    mkdir -p "$work/components" "$work/resources" "$work/au-scripts" \
             "$work/root-app/Applications" "$work/root-vst3/Library/Audio/Plug-Ins/VST3" \
             "$work/root-au/Library/Audio/Plug-Ins/Components"
    ditto "$app" "$work/root-app/Applications/$product.app"
    ditto "$vst3" "$work/root-vst3/Library/Audio/Plug-Ins/VST3/$product.vst3"
    ditto "$au" "$work/root-au/Library/Audio/Plug-Ins/Components/$product.component"
    # Finder metadata makes codesign fail ("resource fork ... not allowed").
    xattr -cr "$work"

    if [ "$SIGN" = 1 ]; then
        echo "Signing the $product app and plug-ins"
        sign_bundle "$work/root-app/Applications/$product.app"
        sign_bundle "$work/root-vst3/Library/Audio/Plug-Ins/VST3/$product.vst3"
        sign_bundle "$work/root-au/Library/Audio/Plug-Ins/Components/$product.component"
    fi

    # Hosts see a new or updated Audio Unit without restarting the Mac.
    cat > "$work/au-scripts/postinstall" << 'SCRIPT'
#!/bin/sh
killall AudioComponentRegistrar > /dev/null 2>&1
exit 0
SCRIPT
    chmod +x "$work/au-scripts/postinstall"

    # This product's plug-ins under its earlier names ("lyricVST", "audioLAB",
    # version 2.0.0 before the products were renamed and numbered 1.0.0) have
    # the same plug-in IDs: left installed, hosts load them instead, since
    # macOS takes the higher version of an Audio Unit. They are removed before
    # installing, from /Library and the user's own Library, but only bundles
    # whose identifier says they are this product.
    if [ "$product" = "Lyric Video Maker" ]; then
        legacy_names="lyricVST LyricVSTv2"; legacy_ids="com.hainstorm.LyricVSTv2 com.hainstorm.lyricVST com.hainstorm.LyricVST"
    else
        legacy_names="audioLAB"; legacy_ids="com.hainstorm.audioLAB"
    fi
    mkdir -p "$work/plugin-scripts"
    cat > "$work/plugin-scripts/preinstall" << SCRIPT
#!/bin/sh
# (Paths are quoted throughout: a home folder can have spaces in its name.)
clean() # folder
{
    for name in $legacy_names; do
        for extension in component vst3; do
            bundle="\$1/\$name.\$extension"
            [ -d "\$bundle" ] || continue
            identifier=\$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "\$bundle/Contents/Info.plist" 2>/dev/null)
            for ours in $legacy_ids; do
                if [ "\$identifier" = "\$ours" ]; then rm -rf "\$bundle"; fi
            done
        done
    done
}
clean "/Library/Audio/Plug-Ins/Components"
clean "/Library/Audio/Plug-Ins/VST3"
user=\$(stat -f %Su /dev/console 2>/dev/null)
home=\$(dscl . -read "/Users/\$user" NFSHomeDirectory 2>/dev/null | sed 's/^NFSHomeDirectory: //')
if [ -n "\$user" ] && [ -n "\$home" ] && [ -d "\$home/Library/Audio/Plug-Ins" ]; then
    clean "\$home/Library/Audio/Plug-Ins/Components"
    clean "\$home/Library/Audio/Plug-Ins/VST3"
fi
exit 0
SCRIPT
    chmod +x "$work/plugin-scripts/preinstall"
    cp "$work/plugin-scripts/preinstall" "$work/au-scripts/preinstall"

    make_component "$work/root-app" "com.hainstorm.$id.app" "$work/components/$slug-app.pkg"
    make_component "$work/root-vst3" "com.hainstorm.$id.vst3" "$work/components/$slug-vst3.pkg" "$work/plugin-scripts"
    make_component "$work/root-au" "com.hainstorm.$id.au" "$work/components/$slug-au.pkg" "$work/au-scripts"

    if [ "$product" = "Lyric Video Maker" ]; then
        blurb="Lyric videos, rendered from your song: in your DAW as a plug-in, or on their own in the app."
    else
        blurb="Audio visualizer videos, rendered from your song: in your DAW as a plug-in, or on their own in the app."
    fi
    cat > "$work/resources/welcome.html" << HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>$product $VERSION</h2>
<p>$blurb</p>
<p>This installs:</p>
<ul>
<li><b>The $product app</b> in Applications</li>
<li><b>The VST3 plug-in</b> in /Library/Audio/Plug-Ins/VST3</li>
<li><b>The Audio Unit plug-in</b> (Logic Pro, GarageBand...) in /Library/Audio/Plug-Ins/Components</li>
</ul>
<p>Choose Customize to leave any of them out. Your presets, templates and projects are kept.</p>
</body></html>
HTML
    cat > "$work/resources/conclusion.html" << HTML
<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>$product is installed</h2>
<p>Open <b>$product</b> from Applications, or add it to a track in your DAW
(if it is not in the plug-in list yet, rescan plug-ins or restart the DAW).</p>
</body></html>
HTML
    license_line=""
    if [ -f "$ROOT/installer/EULA.txt" ]; then
        cp "$ROOT/installer/EULA.txt" "$work/resources/EULA.txt"
        license_line='<license file="EULA.txt"/>'
    fi

    cat > "$work/distribution.xml" << XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$product $VERSION</title>
    <organization>com.hainstorm</organization>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>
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
        <line choice="vst3"/>
        <line choice="au"/>
    </choices-outline>
    <choice id="app" title="$product app" description="The $product application, in /Applications.">
        <pkg-ref id="com.hainstorm.$id.app"/>
    </choice>
    <choice id="vst3" title="VST3 plug-in" description="For Ableton Live, Cubase, Studio One, Reaper, FL Studio, Bitwig... Installed in /Library/Audio/Plug-Ins/VST3.">
        <pkg-ref id="com.hainstorm.$id.vst3"/>
    </choice>
    <choice id="au" title="Audio Unit plug-in" description="For Logic Pro, GarageBand and other Audio Unit hosts. Installed in /Library/Audio/Plug-Ins/Components.">
        <pkg-ref id="com.hainstorm.$id.au"/>
    </choice>
    <pkg-ref id="com.hainstorm.$id.app" version="$VERSION" onConclusion="none">$slug-app.pkg</pkg-ref>
    <pkg-ref id="com.hainstorm.$id.vst3" version="$VERSION" onConclusion="none">$slug-vst3.pkg</pkg-ref>
    <pkg-ref id="com.hainstorm.$id.au" version="$VERSION" onConclusion="none">$slug-au.pkg</pkg-ref>
</installer-gui-script>
XML

    pkg="$OUT/$slug-$VERSION-mac.pkg"
    rm -f "$pkg"
    sign_args=()
    if [ "$SIGN" = 1 ]; then sign_args=(--sign "$MAC_INSTALLER_IDENTITY" --timestamp); fi
    productbuild --distribution "$work/distribution.xml" --package-path "$work/components" \
                 --resources "$work/resources" ${sign_args[@]+"${sign_args[@]}"} "$pkg" > /dev/null

    if [ "$NOTARIZE" = 1 ]; then
        notarize "$pkg"
        spctl --assess --type install --verbose "$pkg"
        echo "Built (signed, notarized): $pkg"
    elif [ "$SIGN" = 1 ]; then
        echo "Built (signed, not notarized: Macs that download it will refuse it): $pkg"
    else
        echo "Built (UNSIGNED: for testing on this Mac only; see SIGNING.md): $pkg"
    fi
done
