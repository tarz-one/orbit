#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
if [[ "${1:-}" != --reuse-firmware ]]; then
  ./flash-build.sh
  ./flash-build.sh --board waveshare-1.75
fi
./package-tools.sh
stage="$(mktemp -d /private/tmp/orbit-studio.XXXXXX)"
app="$stage/Orbit Studio.app"
resources="$app/Contents/Resources"
dest="$resources/bridge"
mkdir -p "$app/Contents/MacOS" "$dest/firmware" "$resources/tools"
target="$(uname -m)-apple-macos14.0"
swift=(xcrun swiftc -parse-as-library -O -target "$target" -module-cache-path "$PWD/build/swift-cache")
"${swift[@]}" -framework AppKit -framework SwiftUI -framework WebKit mac/Orbit.swift mac/OrbitMark.swift -o "$app/Contents/MacOS/Orbit"
"${swift[@]}" mac/OrbitMedia.swift -o "$resources/tools/OrbitMedia"
cp mac/OrbitPlanet.icns "$resources/"
cp mac/Info.plist "$app/Contents/"
clang++ -target "$target" -std=c++17 -O2 -dynamiclib -Wl,-install_name,@rpath/libOrbitPreview.dylib -IOrbit_Display mac/PreviewEngine.cpp Orbit_Display/visual_engine.cpp -o "$dest/libOrbitPreview.dylib"
cp bridge/{chrome.html,planet.png,device-api.js,sketches.html,sketches.js,sketch-worker.js,canvas.html,canvas.js,canvas-works.webp,draw-frame.js,firmware.js,orbit-style.css,setup.html,studio.css,studio.html,studio.js,SpaceGrotesk.ttf,OFL-SpaceGrotesk.txt} "$dest/"
python3 -B gallery_bundle.py "$dest/gallery.json"
for helper in OrbitBridge esptool; do
  ditto --norsrc --noextattr "build/tools/$helper" "$resources/tools/$helper"
done
build/pack-env/bin/python package-resources.py "$resources"
cp build/libraries/lvgl/LICENCE.txt "$dest/LVGL-LICENCE.txt"
cp ../LICENSE "$dest/"

# Local builds are ad hoc. Release builds use Developer ID and secure timestamps.
identity="${ORBIT_SIGN_IDENTITY:--}"
flags=(--force --sign "$identity")
if [[ "$identity" != "-" ]]; then flags+=(--options runtime --timestamp); fi
for helper in "$resources"/tools/{OrbitBridge,esptool}; do
  while IFS= read -r -d '' lib; do
    codesign "${flags[@]}" "$lib"
  done < <(find "$helper/_internal" -type f \( -name '*.so' -o -name '*.dylib' \) -print0)
  codesign "${flags[@]}" "$helper/$(basename "$helper")"
done
codesign "${flags[@]}" "$dest/libOrbitPreview.dylib"
codesign "${flags[@]}" "$resources/tools/OrbitMedia"
codesign "${flags[@]}" "$app"
codesign --verify --deep --strict "$app"
ditto -c -k --norsrc --noextattr --keepParent "$app" "$stage/Orbit Studio.zip"
ditto -x -k "$stage/Orbit Studio.zip" "$stage/check"
codesign --verify --deep --strict "$stage/check/Orbit Studio.app"
cp "$stage/Orbit Studio.zip" "build/Orbit Studio.zip"
# Move an older build aside so removed resources cannot survive in the new app.
if [[ -e "build/Orbit Studio.app" ]]; then
  previous="$(mktemp -d "$PWD/build/previous.XXXXXX")"
  mv "build/Orbit Studio.app" "$previous/"
fi
ditto --norsrc --noextattr "$app" "build/Orbit Studio.app"
echo "Built $PWD/build/Orbit Studio.app"
echo "Checked $stage/check/Orbit Studio.app"
