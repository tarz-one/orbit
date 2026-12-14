# Orbit

Orbit is a Mac app for turning a round ESP32 touchscreen into interactive art. Plug it in over USB, flash it from Orbit, then control it over Wi-Fi.

Tune a generative scene, import a GIF or loop part of a video. **Send** a scene once, turn on **Live** to follow your edits, or **Stream** a full clip from your Mac.

**[Download Orbit Studio for Mac](https://github.com/tarz-one/orbit/releases/download/v0.11.0/Orbit-Studio-0.11.0-Apple-Silicon.zip)** · Apple silicon, macOS 14+

[Connect a display](hardware/README.md#connect-one-display) · [Build from source](hardware/README.md#build-from-source) · [Contribute](hardware/README.md#contribute)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="hardware/modes-dark.png">
  <img src="hardware/modes.png" alt="Orbit’s single-display editor showing Liquid, a set of rippling contours, alongside speed, size, glow and palette controls">
</picture>

One **Waveshare ESP32-S3-Touch-AMOLED-1.43** is enough. Control up to six displays individually or together. An optional two-screen canvas lets a wave travel from one screen to the other.

**Experimental release.** Orbit has run on physical displays. Full-length video streaming and groups of six have been tested in software.

No hardware? Try all six scenes in the Mac app, or [download the browser preview](https://github.com/tarz-one/orbit/archive/refs/heads/main.zip) and open `index.html` to play three scenes offline.

[MIT License](LICENSE) · Bryan Assi
