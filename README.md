# <img src="hardware/bridge/planet.png" width="42" align="absmiddle" alt=""> Orbit

Orbit is a Mac and Windows app for making interactive art on round ESP32 touchscreens. Plug a **Waveshare ESP32-S3-Touch-AMOLED-1.43** into USB, flash it from Orbit, then control one to six displays over Wi-Fi.

**[Download for Mac · DMG](https://github.com/tarz-one/orbit/releases/download/v0.13.0/Orbit-Studio-0.13.0-Apple-Silicon.dmg)** &nbsp; Apple silicon, macOS 14+ · Signed and notarized<br>
**[Download for Windows · Setup.exe](https://github.com/tarz-one/orbit/releases/download/v0.13.0/Orbit-Studio-0.13.0-Windows-x64-Setup.exe)** &nbsp; Windows 11 x64 · Unsigned preview

[Connect a display](hardware/README.md#connect-one-display) · [Sketch gallery](gallery/README.md) · [Write a sketch](hardware/SKETCHES.md) · [Build from source](hardware/README.md#build-from-source) · [Release notes](https://github.com/tarz-one/orbit/releases/tag/v0.13.0)

![Six animated Orbit modes rendered by the firmware engine. Nucleus, Liquid, Sigil, Entity, Organism and Gravity.](hardware/scenes.webp)

## Install a sketch, then close the laptop

Open **Sketches → Gallery** or import your own JavaScript and choose **Run sketch**. Click **Install on display**, compare the codes, then tap the center of the glass. Firmware 12 saves the sketch and runs it when the board powers up. Each screen responds to its own touch and tilt.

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

**Experimental release.** Standalone installation and restart have passed software simulation. Physical testing of firmware 12 is pending.

[Setup and test coverage](hardware/README.md) · [Contribute](hardware/README.md#contribute) · [MIT License](LICENSE) · Bryan Assi
