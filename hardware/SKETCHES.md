# Make an Orbit sketch

An Orbit sketch draws a round screen with JavaScript. Open **Sketches → Gallery** to start with [a working example](../gallery/README.md), or drop your own file into the editor. You can preview everything without a board.

## Install on a display

1. Back up your board, [connect one display](README.md#connect-one-display) and flash it once from Studio 0.13.2. This replaces the firmware. Update even if Studio 0.13.0 or 0.13.1 already showed firmware 12.
2. Choose **Sketches → Gallery → Focus timer**. Tap the preview. Edit `minutes` and choose **Run sketch** to test a shorter session.
3. Stop streaming, turn off Live and leave **Local data** unchecked. Choose **Install via USB**, pick a single port, then **Check display → Send sketch**. If setup is open, hold the glass for three seconds to leave it first.
4. Compare the six characters in Orbit with the screen. Tap the center within 45 seconds only if they match. Let an unexpected prompt expire.
5. The glass shows **STARTING SKETCH** while the program loads. Wait for **Running on the display** in Orbit. Tap to start the timer. Keep the display powered when you close Orbit.

For a paired display or group on a trusted private network, select the destination and use **Install over Wi-Fi**. Confirm each screen separately. Wi-Fi transfers use local HTTP.

Each display saves one active sketch. The next successful install replaces it. Touch and tilt are independent on each board. A restart resets the program’s working state, including an in-progress timer. Hold the glass for **three seconds** or send a mode from Orbit to leave the sketch and clear its startup selection.

Orbit keeps one edited draft on this computer. Use **Copy code** and save a plain-text `.js` file to keep multiple designs or share a sketch. Import accepts `.js` or `.txt` up to 64 KB. Imported files wait for **Run sketch**. Only run code you trust.

## USB command line

Developers can also use the same transfer protocol from a terminal. Check [board compatibility](boards/README.md) and close any other serial monitor.

From `hardware`, substitute the actual port for `/dev/cu.usbmodem101`. On Windows use a port such as `COM5` with Python and pyserial. The first command checks the board. The second transfers the sketch. Check the six characters in the terminal against the glass and tap the center within 45 seconds to approve.

```sh
python3 bridge/usb_sketch.py /dev/cu.usbmodem101
python3 bridge/usb_sketch.py /dev/cu.usbmodem101 --install ../gallery/focus-timer.js
```

For Wi-Fi pairing, the same tool accepts `--setup` to open the setup screen. It does not read credentials. Use your phone to enter them on the display’s setup page. USB installation works without pairing.

## Offline drawing

The board uses [QuickJS-NG](https://github.com/quickjs-ng/quickjs/tree/v0.14.0) and Orbit’s [drawing API](bridge/device-api.js). Write the body of one frame. The drawing area clears before each call.

| Feature | On the display |
| --- | --- |
| Geometry | `fillRect`, `clearRect`, `beginPath`, `moveTo`, `lineTo`, `closePath`, `arc`, `stroke` and `fill` for full circles |
| Color | `fillStyle`, `strokeStyle`, hex, comma-separated HSL, black, white, `globalAlpha` and additive blending with `lighter` |
| Text | `fillText`, pixel font size and horizontal alignment. The board uses uppercase bitmap letters, digits and basic punctuation. |
| Limits | Up to 16,350 UTF-8 bytes of source. The runtime limits memory, drawing work and frame time. Keep loops small. |
| Inputs | Touch, tilt, elapsed time and persistent state between frames. No file, network or account APIs. |

**Offline compatible** means the sketch passed sample frames in the editor. The display tests the source again before saving it. A slower or more complex branch may still exceed the board’s limits. Simplify the drawing or use **Stream sketch** if it stops.

## Start with a dot

Paste this into the editor. Tap to switch colors. Drag to move the dot or release it and tilt the display.

```js
if (input.tap) state.warm = !state.warm;
const x = input.pressed ? input.x : 96 + input.tiltX * 60;
const y = input.pressed ? input.y : 96 + input.tiltY * 60;
ctx.fillStyle = state.warm ? "#ffb478" : "#57e9fb";
ctx.beginPath();
ctx.arc(x, y, 16 + 4 * Math.sin(input.time * 3), 0, 2 * Math.PI);
ctx.fill();
```

Desktop preview runs in a dedicated worker. The worker has no DOM, and its policy blocks network requests and external scripts. The editor stops an unresponsive worker. It is still important to review shared code.

| Name | What it gives you |
| --- | --- |
| `ctx` | Canvas 2D context with a logical 192 × 192 drawing area. Center at (96, 96) and keep important content inside a radius of 96. |
| `input.time`, `input.dt` | Elapsed seconds and time since the previous frame, with the step capped at 0.1 seconds. |
| `input.x`, `input.y` | Position in pixels from the top left. |
| `input.pressed`, `input.tap` | A held touch or drag, and a one-frame signal when a press starts. |
| `input.tiltX`, `input.tiltY` | Tilt from −1 to 1. Both are zero without a live display. |
| `input.data` | Desktop only. The latest JSON object when **Local data** is enabled, otherwise an empty object. |
| `state` | An object that persists between frames. Running again resets it. |

## Stream from the computer

For local data or browser drawing features, choose **Stream sketch**. Keep Orbit open on this tab. Stop, pause or edit the sketch to return to the previous scene. Streaming targets 10 frames per second. With multiple displays, the first board in the group supplies touch and tilt. Each board receives the same pixels. Use firmware 11 or later for on-device input. Firmware 10 can show the stream with interaction from the computer.

## Build a tracker

Choose **Usage meter**. It starts with a demo percentage you can change by tapping the circle. Turn on **Local data** and run the following from the repository root to see free space on your home drive. Use `py` on Windows if that is your Python launcher.

```sh
python3 hardware/examples/disk-meter.py
```

The [example script](examples/disk-meter.py) updates every 30 seconds. Stop it with Ctrl+C. To use your own tracker, send a percentage and a short label from any local program. This example sends a sample reading once.

```python
import json
from urllib.request import Request, urlopen

reading = {"value": 72, "label": "REMAINING"}
request = Request(
    "http://127.0.0.1:18766/studio/sketch/data",
    headers={"X-Orbit-Studio": "1", "Content-Type": "application/json"},
    data=json.dumps({"data": reading}).encode(),
)
with urlopen(request, timeout=3) as response:
    print(response.read().decode())
```

For a different dashboard, change the keys inside `data` and read them in your sketch. Keep the entire request under 2 KB. Orbit keeps the last reading in memory until a new one arrives or the bridge exits. Send only values you want displayed. Leave account credentials, API keys and private records in your own program.

## Extend the native renderer

To change one of the six built-in C++ modes, start with a source build on macOS. JavaScript sketches install directly through the app.

1. Fork Orbit and edit an existing branch such as `if(mode_==Nucleus)` in [Engine::render](Orbit_Display/visual_engine.cpp). Use `Engine::step` for persistent animation state. Both the desktop preview and board use this code.
2. Use the [466 × 466 frame and input types](Orbit_Display/visual_engine.h). Keep each frame within the 1,024-command limit. The [editor](bridge/studio.js) names the three mode controls `detail`, `form` and `motion`. Each ranges from 0 to 1.
3. From the repository root, check the renderer, then follow [Build from source](README.md#build-from-source). A full build compiles your firmware. The Windows packaging script uses the published board images.

```sh
c++ -std=c++17 -O2 -Ihardware/Orbit_Display hardware/tests/render.cpp \
  hardware/Orbit_Display/visual_engine.cpp hardware/Orbit_Display/visual_raster.cpp \
  -o /tmp/orbit-render-test
/tmp/orbit-render-test
```

4. Test the preview in the app you built. Back up the board before using **Displays → Flash display**. Flashing replaces the firmware. Importing a sketch never flashes a board.

Pull requests with original sketches are welcome. Include one example frame and describe how to interact with it. Use sample data in any tracker example.
