#!/bin/bash
# Compile the same source as the ESP32 with a POSIX simulation of storage and queues.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
temp="$(mktemp -d "$PWD/build/sketch-test.XXXXXX")"
python3 -B - "$temp" <<'PY'
from pathlib import Path
import sys
from prepare_js import prepare_js
prepare_js(Path("build"), Path(sys.argv[1])/"src/qjs")
PY
mkdir "$temp/mbedtls"
for name in Arduino.h Preferences.h FFat.h esp_heap_caps.h esp_system.h mbedtls/sha256.h; do
    echo '#include "platform.h"' > "$temp/$name"
done
(
    cd "$temp/src/qjs"
    for unit in quickjs dtoa libregexp libunicode; do
        cc -std=gnu11 -O2 -D_GNU_SOURCE -c "$unit.c" -o "$unit.o" &
    done
    wait
    ar rcs "$temp/libjs.a" *.o
)
libs=(-lm)
if [[ "$(uname)" != Darwin ]]; then libs+=(-lcrypto); fi
cxx=(c++ -std=c++17 -O2 -I"$temp" -Itests/sim -IOrbit_Display -pthread)
"${cxx[@]}" -c Orbit_Display/sketch_runtime.cpp -o "$temp/runtime.o"
"${cxx[@]}" tests/sketch.cpp "$temp/runtime.o" "$temp/libjs.a" -o "$temp/raster"
"${cxx[@]}" tests/sim/board.cpp Orbit_Display/standalone.cpp "$temp/runtime.o" "$temp/libjs.a" "${libs[@]}" -o "$temp/board"
"${cxx[@]}" tests/panel_fit.cpp -o "$temp/fit"
"$temp/fit"
"${cxx[@]}" tests/cst9217.cpp -o "$temp/touch"
"$temp/touch"
"${cxx[@]}" tests/usb_sketch.cpp -o "$temp/usb"
"$temp/usb"
cp ../gallery/focus-timer.js "$temp/"
python3 -B - "$temp/raster" <<'PY'
from pathlib import Path
import json, sys, subprocess
gallery = Path("../gallery")
items = json.loads((gallery/"gallery.json").read_text())
subprocess.run([sys.argv[1], "boards/board-check.js", *(gallery/(i["file"]+".js") for i in items if i["standalone"])], check=True)
PY
cd "$temp"
mkdir -p orbit-gif-v1
./board install
./board restore
./board badreplacement
./board restore
./board send
./board empty
./board install
./board exit
./board empty
./board install
ORBIT_TEST_PANIC=1 ./board panic
./board install
echo damaged >orbit-gif-v1/sketch-b.js
./board invalid
./board focus
mv focus-timer.js original-offline.js
./board focus-restore
