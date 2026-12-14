# Make an Orbit sketch

A sketch is a small JavaScript program that draws a circular screen. Orbit runs it on your computer and streams the result over Wi-Fi. Try it without a board first.

1. Open **Sketches** and drag the Fireflies preview. Tap to scatter the lights.
2. Download [focus-timer.js](examples/focus-timer.js) using GitHub’s **Download raw file** button. Drop it into Sketches or choose **Import .js**.
3. Read the code. Change the first setting from 25 minutes to 5, then choose **Run sketch**. Tap the preview to start or pause.
4. With a display connected, turn off Live and stop any video stream. Choose a destination and click **Stream sketch**. Keep the editor open. Pause, edit or leave the tab to return to the previous scene.

Orbit keeps one edited draft on this computer. Use **Copy code** and save a plain-text `.js` file to keep multiple designs or share a sketch. Import accepts `.js` or `.txt` files up to 64 KB. Imported files wait for **Run sketch**. Only run code you trust.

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

The editor calls the code once per frame in a dedicated worker. Write the body directly. The canvas clears before every frame. The worker has no DOM, and its policy blocks network requests and external scripts. The editor stops an unresponsive worker. It is still important to review shared code.

| Name | What it gives you |
| --- | --- |
| `ctx` | Canvas 2D context with a logical 192 × 192 drawing area. Center at (96, 96) and keep important content inside a radius of 96. |
| `input.time`, `input.dt` | Elapsed seconds and time since the previous frame, with the step capped at 0.1 seconds. |
| `input.x`, `input.y` | Position in pixels from the top left. |
| `input.pressed`, `input.tap` | A held touch or drag, and a one-frame signal when a press starts. |
| `input.tiltX`, `input.tiltY` | Tilt from −1 to 1. Both are zero without a live display. |
| `input.data` | The latest local JSON object when **Local data** is enabled. Otherwise an empty object. |
| `state` | An object that persists between frames. Running again resets it. |

Streaming targets 10 frames per second. With multiple displays, the first board in the group supplies touch and tilt. Each board receives the same pixels. Use firmware 11 for on-device input. Firmware 10 can show the stream with interaction from the computer.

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

## Run a custom design without a computer

The six built-in modes run on the ESP32. A JavaScript sketch needs Orbit open. For a standalone mode, start with a source build on macOS.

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
