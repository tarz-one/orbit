#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
if [[ "${1:-}" != --reuse-firmware ]]; then ./flash-build.sh; fi
stage="$(mktemp -d /private/tmp/orbit-studio.XXXXXX)"
app="$stage/Orbit Studio.app"
dest="$app/Contents/Resources/bridge"
mkdir -p "$app/Contents/MacOS" "$dest/firmware"
target="$(uname -m)-apple-macos14.0"
xcrun swiftc -parse-as-library -O -target "$target" -module-cache-path "$PWD/build/swift-cache" -framework AppKit -framework SwiftUI -framework WebKit mac/Orbit.swift mac/OrbitMark.swift -o "$app/Contents/MacOS/Orbit"
cp mac/OrbitPlanet.icns "$app/Contents/Resources/"
cp mac/Info.plist "$app/Contents/"
clang++ -std=c++17 -O2 -dynamiclib -IOrbit_Display mac/PreviewEngine.cpp Orbit_Display/visual_engine.cpp -o "$dest/libOrbitPreview.dylib"
cp bridge/{media.py,orbit_canvas.py,orbit_studio.py,server.py,canvas.html,canvas.js,canvas-works.webp,draw-frame.js,firmware.js,orbit-style.css,setup.html,studio.css,studio.html,studio.js,SpaceGrotesk.ttf,OFL-SpaceGrotesk.txt} "$dest/"
cp build/firmware/Orbit_Display.ino{,.bootloader,.partitions}.bin "$dest/firmware/"
cp build/libraries/lvgl/LICENCE.txt "$dest/LVGL-LICENCE.txt"
cp ../LICENSE "$dest/"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
# A synced Documents folder may attach Finder metadata to an app directory.
# Verify the portable copy outside File Provider as well as the local bundle.
ditto -c -k --norsrc --noextattr --keepParent "$app" "$stage/Orbit Studio.zip"
ditto -x -k "$stage/Orbit Studio.zip" "$stage/check"
codesign --verify --deep --strict "$stage/check/Orbit Studio.app"
cp "$stage/Orbit Studio.zip" "build/Orbit Studio.zip"
ditto --norsrc --noextattr "$app" "build/Orbit Studio.app"
codesign --verify --deep "build/Orbit Studio.app"
echo "Built $PWD/build/Orbit Studio.app"
