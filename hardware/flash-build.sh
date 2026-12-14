#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
cli="$(command -v arduino-cli || echo '/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli')"
if [[ ! -x "$cli" ]]; then echo 'Install Arduino IDE 2 or arduino-cli first.' >&2; exit 1; fi
fqbn='esp32:esp32:esp32s3:FlashMode=qio120,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,EventsCore=0,CDCOnBoot=default'
output="$(python3 -B prepare_board.py "$@")"
if [[ "$output" != "$PWD/build" ]]; then
  echo "Experimental compile only. Unverified hardware. Staging in $output" >&2
fi
mkdir -p "$output/firmware"
# Keep compiler-generated __FILE__ strings useful without embedding a local checkout.
maps="\"-ffile-prefix-map=$output=orbit\" \"-ffile-prefix-map={runtime.platform.path}=arduino-esp32\""
"$cli" compile --fqbn "$fqbn" --build-path "$output/esp32" \
  --build-property "compiler.c.extra_flags=$maps" \
  --build-property "compiler.cpp.extra_flags=$maps" \
  --build-property build.warn_data_percentage=75 --jobs 4 \
  --library "$output/libraries/lvgl" "$output/source/Orbit_Display"
for artifact in Orbit_Display.ino{,.bootloader,.partitions}.bin; do
  cp "$output/esp32/$artifact" "$output/firmware/"
done
