#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
cli="$(command -v arduino-cli || echo '/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli')"
if [[ ! -x "$cli" ]]; then echo 'Install Arduino IDE 2 or arduino-cli first.' >&2; exit 1; fi
fqbn='esp32:esp32:esp32s3:FlashMode=qio120,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,EventsCore=0,CDCOnBoot=default'
python3 -B prepare_board.py
mkdir -p build/firmware
"$cli" compile --fqbn "$fqbn" --build-path "$PWD/build/esp32" --build-property build.warn_data_percentage=75 --jobs 4 --library "$PWD/build/libraries/lvgl" "$PWD/build/source/Orbit_Display"
for artifact in Orbit_Display.ino{,.bootloader,.partitions}.bin; do
  cp "build/esp32/$artifact" build/firmware/
done
