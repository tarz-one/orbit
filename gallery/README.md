# Orbit community sketch gallery

Open **Sketches → Gallery** in [Orbit Studio](https://github.com/tarz-one/orbit/releases/tag/v0.13.2) to try these six starters. The first five run on the display with firmware 12. **Usage meter** takes live data from your computer.

![The six starter sketches in Orbit Studio](../hardware/gallery.png)

| Source | Try it | Where it runs |
| --- | --- | --- |
| [Fireflies](fireflies.js) | Drag to gather the lights, then tap to scatter them. | Offline |
| [Focus timer](focus-timer.js) | Tap to start or pause. Edit the duration in the first setting. | Offline |
| [Tidepool](tidepool.js) | Move the center and reverse the current. | Offline |
| [Loom](loom.js) | Change the dye with a tap. Tilt to twist the threads. | Offline |
| [Night flight](night-flight.js) | Tilt through a star field and tap to accelerate. | Offline |
| [Usage meter](usage-meter.js) | Try the [disk space example](../hardware/examples/disk-meter.py) or send your own numbers. | Stream |

## Try a new sketch

Open a source link and choose **Download raw file**. In Orbit, choose **Import .js**, review the source, then **Run sketch**. Use **Install via USB** or **Install over Wi-Fi** to save a compatible sketch, or **Stream sketch** to keep rendering on the computer. [Installation and drawing guide](../hardware/SKETCHES.md).

## Contribute a sketch

1. Fork this repository. Add an original plain-text JavaScript file and a 192 × 192 PNG preview to this directory. Give them the same lowercase filename, such as `sun-dial.js` and `sun-dial.png`.
2. Add a row to [gallery.json](gallery.json) with a unique ID, the filename without its extension, a short title, your public credit and one interaction hint. Set `standalone` to true for offline designs. Keep account data and credentials out of code and previews.
3. Test touch, tilt and a clean restart in the preview. Run `bash hardware/tests/standalone.sh` from the repository root for offline designs on macOS or Linux. This uses a C++17 compiler, Python 3 and, on Linux, the OpenSSL development headers.
4. [Open a pull request](https://github.com/tarz-one/orbit/compare) with the interaction, intended runtime and devices you tested. Contributions use the repository’s [MIT license](../LICENSE).

The app ships a reviewed snapshot of this folder. New submissions appear in the app after review and a new release. You can import a file from GitHub in the meantime.
