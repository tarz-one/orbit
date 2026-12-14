# <img src="hardware/bridge/planet.png" width="42" align="absmiddle" alt=""> Orbit

Orbit is a Mac and Windows app for making interactive art on ESP32 displays. Plug in a [compatible touchscreen](hardware/boards/README.md), flash it from Orbit and install a JavaScript sketch over USB. The display runs it on its own, even after you close the app. Pair one to six displays over Wi-Fi for live controls, GIFs and video.

**[Download for Mac · DMG](https://github.com/tarz-one/orbit/releases/download/v0.13.1/Orbit-Studio-0.13.1-Apple-Silicon.dmg)** &nbsp; Apple silicon, macOS 14+ · Signed and notarized<br>
**[Windows preview · Release assets](https://github.com/tarz-one/orbit/releases/tag/v0.13.1)** · Windows 11 x64. Choose the unsigned Setup.exe when available. Launch Orbit Studio from Start. See the [Windows guide](https://github.com/tarz-one/orbit/blob/main/hardware/windows/README.md).

[Connect a display](hardware/README.md#connect-one-display) · [Sketch gallery](gallery/README.md) · [Write a sketch](hardware/SKETCHES.md) · [Build from source](hardware/README.md#build-from-source) · [Release notes](https://github.com/tarz-one/orbit/releases/tag/v0.13.1)

![Six animated Orbit modes rendered by the firmware engine. Nucleus, Liquid, Sigil, Entity, Organism and Gravity.](hardware/scenes.webp)

## Install a sketch, then close the laptop

1. Connect one display with a USB data cable. In **Displays**, choose the exact model and flash the bundled firmware once. Back up the board first. If you flashed from 0.13.0, update again for USB installs.
2. Open **Sketches → Gallery → Focus timer** or import a trusted JavaScript file and choose **Run sketch**.
3. Choose **Install via USB → Check display → Send sketch**. If the codes match, tap the center of the glass. Wait for confirmation, then tap to start the timer.

Keep the board powered. No phone or Wi-Fi pairing is needed for USB sketches. Restarting the board launches the saved sketch from the beginning.

[Browse the source and share a remix](gallery/README.md) · [Installation guide](hardware/SKETCHES.md#install-on-a-display)

[![Orbit’s starter gallery with five offline sketches and a streaming usage meter](hardware/gallery.png)](gallery/README.md)

Use **Stream sketch** for browser effects or a [tracker fed by a local script](hardware/SKETCHES.md#build-a-tracker). Keep Orbit open while streaming.

## Shape the motion

Tap an eclipse to make it flare. Drag a liquid ribbon into a twist. Tilt a handful of glass beads. Each mode has its own controls alongside speed, size, glow and color. **Send** a scene once or turn on **Live** to see edits on the glass.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="hardware/modes-dark.png">
  <img src="hardware/modes.png" alt="Orbit Studio with a circular interactive preview, six mode thumbnails and controls for the selected scene">
</picture>

**Media** lets you position GIFs, trim video loops or stream a full clip. **Canvas** connects two displays so a wave can travel between them. You can try the modes and sketch editor without hardware.

## Bring your own board

| Waveshare model | Studio 0.13.1 |
| --- | --- |
| ESP32-S3-Touch-AMOLED-1.43 | Tested on a CO5300 display. Focus timer ran after a hardware reset with Studio closed. |
| ESP32-S3-Touch-AMOLED-1.75 | Experimental. Compiled and simulated, awaiting its first physical report. |

Check the complete model before flashing. The **1.43C** and **1.75C** are different boards. For any other model, try a [custom panel preview](hardware/boards/README.md#preview-a-different-panel) or request support first.

**[Request a board](https://github.com/tarz-one/orbit/issues/new?template=board-request.yml)** · **[Report a test](https://github.com/tarz-one/orbit/issues/new?template=board-test.yml)** · [Test sketch and driver guide](hardware/boards/README.md#test-a-board)

[Setup and test coverage](hardware/README.md) · [Contribute](hardware/README.md#contribute) · [MIT License](LICENSE) · Bryan Assi
