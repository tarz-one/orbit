#!/bin/bash
# Use a signed, stapled app as input for a Developer ID release.
set -euo pipefail
app="$(cd "$1" && pwd)"
dest="$2"
here="$(cd "$(dirname "$0")" && pwd)"
[[ "$(basename "$app")" == 'Orbit Studio.app' && "$dest" == *.dmg && ! -e "$dest" ]] || exit 1
codesign --verify --deep --strict "$app"
art="$(mktemp -d "$here/../build/installer.XXXXXX")"
xcrun swift -module-cache-path "$here/../build/swift-cache" "$here/DiskArtwork.swift" "$art"
uv run --no-project --with dmgbuild==2.0.0 --python 3.13 dmgbuild \
  -s "$here/dmg-settings.py" -D app="$app" -D background="$art/Install.png" "Orbit Studio" "$dest"
hdiutil verify "$dest"
if [[ -n "${ORBIT_SIGN_IDENTITY:-}" ]]; then
  codesign --timestamp --sign "$ORBIT_SIGN_IDENTITY" --identifier com.threefishstudios.orbit.studio.dmg "$dest"
  codesign --verify --strict "$dest"
fi

volume="$art/volume"
mkdir "$volume"
hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$volume" "$dest"
trap 'hdiutil detach "$volume"' EXIT
[[ "$(readlink "$volume/Applications")" == /Applications && -s "$volume/.DS_Store" && -s "$volume/.background.tiff" ]]
mounted="$volume/Orbit Studio.app"
codesign --verify --deep --strict "$mounted"
icon="$(plutil -extract CFBundleIconFile raw "$mounted/Contents/Info.plist")"
iconutil -c iconset "$mounted/Contents/Resources/$icon" -o "$art/Orbit.iconset"
xcrun swift -module-cache-path "$here/../build/swift-cache" "$here/CheckIcons.swift" "$art/Orbit.iconset"
