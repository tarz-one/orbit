# Orbit for Mac

Connect a Waveshare ESP32-S3-Touch-AMOLED-1.43 with a USB data cable. Once paired, the display can run from a USB charger. No second screen or cloud account is required.

## Build and open

Use macOS 14 or later with Xcode Command Line Tools, Python 3.9+, FFmpeg (including ffprobe), Arduino CLI and the Espressif ESP32 core 3.3.0. The build was tested on Apple silicon. Arduino IDE 2 with the core installed also works as the CLI provider.

For a new Mac with [Homebrew](https://brew.sh) and the command line tools installed, run these once. If the ESP32 core is already configured for another project, check its version before changing it.

```sh
brew install python ffmpeg arduino-cli
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.0 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
```

From the repository root, run

```sh
bash hardware/build.sh
open "hardware/build/Orbit Studio.app"
```

The first build fetches the [Waveshare examples](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.43/Resources-And-Documents) and verifies the V3 archive by SHA-256. Set `ORBIT_WAVESHARE_ZIP` to the path of a local V3 ZIP for an offline build with the dependencies installed. The script compiles firmware 10, builds the Swift app and signs it locally. Building never flashes a board.

If a synced folder adds Finder metadata to the app, extract `hardware/build/Orbit Studio.zip` in a local folder outside cloud storage. The build checks the extracted app’s signature before exporting the archive.

## Connect one display

1. Open **Display**. Choose **Check USB** and select the port for your board. Orbit can recognize an Espressif USB interface, but it cannot identify the exact screen model. Check the board label.
2. Back up anything you need. **Flash display** replaces the firmware. Confirm the model and choose **Install firmware**. Keep USB connected through restart. If the port is missing, check the data cable and close Serial Monitor.
3. On your phone, join the setup network shown on the screen. Open `http://192.168.4.1`. Hold the screen for six seconds to reopen setup on an already configured board.
4. Enter the 2.4 GHz Wi-Fi details, the Mac’s network address shown in Orbit and a new six-digit code. The code works once and expires in five minutes. Allow local network access when macOS asks.
5. Open **Modes**, choose **Liquid**, then **Send to display**. Tap the glass to ripple the contours.

Use a trusted private network. Device traffic uses plain HTTP with a pairing key. Keep the Mac awake for editing and streaming. Orbit stores settings, pairing material and imported files under `~/Library/Application Support/Orbit Studio`. Keep this folder private. Upgrading from an older Orbit build requires pairing with the new address.

## Play media

Import GIFs up to 12 MB or MP4 and MOV files up to 64 MB in **Media**. Sources can be up to two minutes long, with video playback muted.

| Control | What happens |
| --- | --- |
| **Send** | Applies the scene once. A media loop uses up to six seconds at 192 × 192 and 12 fps. The display caches it when space permits. |
| **Live** | Sends changes to the selected displays as you make them. Turn it off to edit privately. |
| **Stream video** | Plays the entire source video once from the Mac, using Fit or Fill. Requires firmware 10 and direct Wi-Fi. Targets 10 fps. Actual speed depends on the network. |

To make a loop, choose Fit or Fill, set the start and duration, then apply the trim. Drag in the preview to position it. Scale, offsets, speed and trim apply to the loop. A stream returns to the previous scene when it finishes.

## Add displays

Pair each board with its own code. **Destination** selects an individual display or **All displays** for groups of two through six. The preview follows your selection. Choosing the group uses your last selected display as the starting point. A group send delivers the same settings to each board. Playback timing may differ between boards.

**Canvas** is optional. Assign two screens over USB as left and right for Murmuration, Resonance, Totality or Comet relay. Use **Align displays** to tune the gap and orientation. Turn pairing off to return to independent scenes.

## What has been tested

- **November 2026** · Orbit 0.9.4 and firmware 9 ran on physical displays. Hardware checks covered flashing, separate Wi-Fi connections, GIF transfers, positioning, cached playback and reconnection.
- **December 2026** · This experimental release adds video import, streaming and group control. The Mac app and firmware compile. Automated tests use simulated boards, synthetic clips and a mock uploader. Firmware 10, stream performance and six simultaneous physical displays still need hardware testing.

## Contribute

New visual modes, interaction ideas, hardware reports and fixes are welcome. [Open an issue](https://github.com/tarz-one/orbit/issues) or send a pull request. Include the board model, firmware version, macOS version and steps to reproduce. Omit pairing codes, device IDs, Wi-Fi details and personal media.

The [Swift shell](mac/Orbit.swift) opens the [local editor](bridge/). The [C++ renderer](Orbit_Display/visual_engine.cpp) runs on the board and in the Mac preview. [Device requests](bridge/server.py) carry scene settings, loop data and stream frames.

After building, run the checks from the repository root. The browser tests also need Node.js 18+.

```sh
python3 -B -m unittest discover -s hardware/tests -v
python3 smoke.py
```

Original Orbit code is [MIT licensed](../LICENSE). [Space Grotesk](bridge/OFL-SpaceGrotesk.txt) is included under the SIL Open Font License. Waveshare’s example sources, LVGL, the Espressif display driver and embedded font data are obtained at build time and retain their upstream terms. The build keeps vendor files and compiled images outside the tracked source.
