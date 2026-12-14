# Orbit Studio

Start with one display and a USB data cable. Standalone sketches work without Wi-Fi. Pair up to six displays to control them from your computer.

[Check the exact model](boards/README.md) before flashing. Both installers include firmware for the Waveshare ESP32-S3-Touch-AMOLED-1.43 and an experimental profile for the 1.75. The 1.43C and 1.75C are excluded.

## Using Orbit Studio

**[Mac](https://github.com/tarz-one/orbit/releases/download/v0.13.1/Orbit-Studio-0.13.1-Apple-Silicon.dmg)** · Apple silicon, macOS 14 or later. Quit any open copy of Orbit Studio. Open the DMG, drag Orbit Studio onto Applications, then eject the disk. Open the app from Applications. The app and disk image are signed and notarized.

**[Windows preview](https://github.com/tarz-one/orbit/releases/download/v0.13.1/Orbit-Studio-0.13.1-Windows-x64-Setup.exe)** · Windows 11 x64. Close Orbit, run **Setup.exe** and launch Orbit Studio from Start. The installer works for the current user. You can delete the installer after setup. This build is unsigned and Windows may warn about the publisher. See the [Windows notes](windows/README.md) for WebView2 help.

Orbit opens in **Modes**. Use the sun or moon to change appearance. Preview and media import work offline. Both installers include firmware 12, USB tools and the local runtime. No separate firmware download is needed.

**Upgrading an existing display** · Even if Studio 0.13.0 showed firmware 12, flash the build bundled with 0.13.1 once for USB sketch installs. The new app never flashes automatically. Back up anything you need first. Pair again if you switch computers and want Wi-Fi controls.

## Create with Orbit

- **Modes** · Drag, tap or tilt the preview, tune the mode, then send it to the board. Liquid has controls for layers, lobes and twist. Gravity adds tap force, vortex and trails alongside ball size, weight and bounce.
- **Sketches** · Open the [gallery](../gallery/README.md) or import a JavaScript file. Review the code and choose **Run sketch**. Use **Install via USB** for one board, **Install over Wi-Fi** for paired displays or **Stream sketch** for browser effects and data from a computer. See [supported commands and limits](SKETCHES.md#offline-drawing).
- **Media** · [Trim loops and stream video](#play-media).
- **Canvas** · [Pair two displays](#add-displays) for a shared scene.

## Build from source

For Windows, see the [build instructions](windows/README.md#build-from-source) and [GitHub Actions workflow](../.github/workflows/windows.yml).

### macOS

The developer build targets macOS 14 or later on Apple silicon. Install Xcode Command Line Tools, Python 3.9+, uv, Arduino CLI and the Espressif ESP32 core 3.3.0. Arduino IDE 2 with the core installed also works as the CLI provider.

For a new Mac with [Homebrew](https://brew.sh) and the command line tools installed, run these once. If the ESP32 core is already configured for another project, check its version before changing it.

```sh
brew install python uv arduino-cli
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.0 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
```

From the repository root, run

```sh
bash hardware/build.sh
open "hardware/build/Orbit Studio.app"
```

The first build downloads [QuickJS-NG 0.14.0](https://github.com/quickjs-ng/quickjs/tree/v0.14.0) with a pinned checksum for the embedded JavaScript runtime. It also fetches the [Waveshare examples](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.43/Resources-And-Documents) and verifies the V3 archive by SHA-256. Set `ORBIT_WAVESHARE_ZIP` to the path of a local V3 ZIP to skip this download. The build uses uv to set up Python 3.13 and [pinned dependencies](requirements-build.txt) in an isolated environment. It compiles firmware 12, checks each flash offset, packages the Swift app with its helpers and signs it locally. Building never flashes a board.

If a synced folder adds Finder metadata to the app, extract `hardware/build/Orbit Studio.zip` in a local folder outside cloud storage. The build checks the extracted app’s signature before exporting the archive.

To make a local drag-to-install disk image after building, run the following from the repository root. Choose a new output filename each time. The script verifies the mounted app, the Applications shortcut and every icon size. A local build uses ad hoc signing. Developer ID distribution also requires signing and notarizing the app and the disk image.

```sh
bash hardware/mac/package-dmg.sh "hardware/build/Orbit Studio.app" "hardware/build/Orbit Studio.dmg"
```

## Connect one display

1. Open **Displays**. Choose **Check USB** and select the port for your board. Orbit can recognize an Espressif USB interface, but it cannot identify the exact screen model. Check the board label.
2. Back up anything you need. **Flash display** replaces the firmware. Confirm the model and choose **Install firmware**. Keep USB connected through restart. If the port is missing, check the data cable and close Serial Monitor.
3. After restart, click **Check USB** and **Test connection**. Go to **Sketches → Gallery → Focus timer** and [install via USB](SKETCHES.md#install-on-a-display). You can stop here for standalone use.

### Optional Wi-Fi controls

1. In **Displays**, select the port and click **Open Wi-Fi setup**. On your phone, join the setup network on the glass. Open `http://192.168.4.1`. You can also hold the glass for six seconds from a regular mode to open setup or three seconds to leave.
2. Enter your 2.4 GHz Wi-Fi details, the computer’s network address shown in Orbit and a new six-digit code. The code works once and expires in five minutes. Use a trusted private network.
3. Open **Modes**, choose **Liquid**, then **Send to display**. Tap the glass to ripple the contours.

Keep the computer awake for editing and streaming. Device traffic uses plain HTTP with a pairing key. Keep your library and pairing folder private. Orbit uses `~/Library/Application Support/Orbit Studio` on Mac and `%LOCALAPPDATA%\Orbit Studio` on Windows.

## Play media

Import GIFs up to 12 MB or compatible MP4 and MOV files up to 64 MB in **Media**. Sources can be up to two minutes long, with video playback muted.

| Control | What happens |
| --- | --- |
| **Send** | Applies the scene once. A media loop uses up to six seconds at 192 × 192 and 12 fps. The display caches it when space permits. |
| **Live** | Sends changes to the selected displays as you make them. Turn it off to edit privately. |
| **Stream video** | Plays the entire source video once from the computer, using Fit or Fill. Requires firmware 10 or later and direct Wi-Fi. Targets 10 fps. Actual speed depends on the network. |

To make a loop, choose Fit or Fill, set the start and duration, then apply the trim. Drag in the preview to position it. Scale, offsets, speed and trim apply to the loop. A stream returns to the previous scene when it finishes.

## Add displays

Pair each board with its own code. **Destination** selects an individual display or **All displays** for groups of two through six. The preview follows your selection. Choosing the group uses your last selected display as the starting point. A group send delivers the same settings to each board. Playback timing may differ between boards.

**Canvas** is optional. Assign two screens over USB as left and right for Murmuration, Resonance, Totality or Comet relay. Use **Align displays** to tune the gap and orientation. Turn pairing off to return to independent scenes.

## What has been tested

- **November 2026** · Orbit 0.9.4 and firmware 9 ran on physical displays. Hardware checks covered flashing, separate Wi-Fi connections, GIF transfers, positioning, cached playback and reconnection.
- **December 2026** · The Mac and Windows builds run tests for a clean install, GIF and video import, streaming, target selection, firmware assembly and simulated groups of up to six displays. The Windows installer checks cover the Start menu shortcut, installed editor, Fireflies sketch, reinstall, uninstall and preservation of test data. The renderer stress test covers 3,600 frames. Simulated panels exercise sketch streaming, touch, tilt and returning to the prior mode. Windows USB and Wi-Fi, sustained video performance and six simultaneous physical displays still need testing on hardware.

### Standalone checks

On a Waveshare 1.43″ CO5300 display, the local USB firmware build installed Focus timer after an on-screen confirmation. A tap started the countdown. After a hardware reset with both desktop bridges closed, the display reloaded the same sketch and presented new frames. The board remained USB-powered throughout. Wi-Fi sketch installation and charger-only cold boot remain unverified.

The hardware test used the [USB tool](SKETCHES.md#usb-command-line) before the final first-boot change. The packaged Mac app also read the connected display’s firmware and panel over USB. The final build starts unpaired boards ready for USB. This fresh-board path still needs physical verification. The 1.75 profile has only been compiled and tested in software.

The runtime tests render every offline entry in the [gallery](../gallery/README.md) with the same interpreter and drawing code used on the board. The storage tests use real files and simulated device services. They cover confirmation, timeouts, restart, a failed replacement, corrupt data, a watchdog reset, local exit and returning to a mode. Transfer tests cover one to six simulated targets and rejection of older firmware.

For a first physical check, install Focus timer, wait for confirmation, close the app and disconnect the board from the computer. Power it from a USB charger. Confirm that the timer appears, taps start and pause it, and holding for three seconds exits. Reconnect, install Night flight and verify tilt with Wi-Fi unavailable. Record the exact board revision if you [report a problem](https://github.com/tarz-one/orbit/issues).

## Contribute

[Request a board](https://github.com/tarz-one/orbit/issues/new?template=board-request.yml), [report a test](https://github.com/tarz-one/orbit/issues/new?template=board-test.yml) or [contribute a profile](boards/README.md#contribute-a-profile). New modes and fixes are welcome. [Open an issue](https://github.com/tarz-one/orbit/issues) or send a pull request. Include the board model, firmware version, operating system version and steps to reproduce. Omit pairing codes, device IDs, Wi-Fi details and personal media.

The [Mac shell](mac/Orbit.swift) and [Windows shell](windows/Orbit.cs) open the [local editor](bridge/). The [C++ renderer](Orbit_Display/visual_engine.cpp) runs on the board and in both desktop previews. [Device requests](bridge/server.py) carry scene settings, loop data and stream frames.

After building on macOS, run the checks from the repository root. Tests need FFmpeg to generate sample files and Node.js 18+ for the browser simulator. The packaged tests start a temporary loopback server with an empty library and no developer tools on its search path.

```sh
python3 -B -m unittest discover -s hardware/tests -v
python3 smoke.py
bash hardware/tests/standalone.sh
```

Original Orbit code is [MIT licensed](../LICENSE). [QuickJS-NG](mac/notices/QuickJS-NG.txt) uses the MIT license. [Space Grotesk](bridge/OFL-SpaceGrotesk.txt) is included under the SIL Open Font License. Waveshare’s example sources, LVGL, the Espressif display driver and embedded font data are obtained at build time and retain their upstream terms. The build keeps vendor files and compiled images outside the tracked source. The USB installer runs [esptool](https://github.com/espressif/esptool) as a separate program. Its matching source and GPL license are included in the app’s Licenses folder. See the [component notices](mac/notices/Third-party.txt).
