# Orbit

Two round displays share one invisible strip of space. Pluck a string high on the left screen. The wave crosses the gap, bends the right-hand strings, then returns from the far edge.

![The two Orbit displays showing the thirteen strings of Resonance](preview.png)

## Play

[Download Orbit](https://github.com/tarz-one/orbit/archive/refs/heads/main.zip), extract the ZIP and open **index.html** in a current browser with Canvas 2D and pointer events. Everything runs offline in one file. A mouse, touch screen or keyboard is enough.

| Piece | Try this | Adjust |
| --- | --- | --- |
| **Resonance** | Touch above and below the middle to bend 13 strings in opposite directions. | Tension changes wave speed and twist. |
| **Totality** | Tap either eclipse. Follow the flare and watch the other corona swell as it arrives. | Corona controls the reach of the rays. |
| **Gravity** | Tap to scatter the balls. Hold and drag to push through a pile. Each well responds separately. | Tilt changes the direction of gravity in both wells. |

Tab to either display and press Space or Enter for a fixed-position tap. Use the arrow keys on the slider. Dragging requires a pointer. **Pause** holds a frame. Touching the glass resumes it. **Reset** restarts the current piece at its default tuning. Reduced-motion settings start each piece paused.

Prefer a local server? Run `python3 -m http.server 8000 --bind 127.0.0.1` in this folder and open [localhost](http://127.0.0.1:8000/).

## Inside the glass

This edition ports three pieces from Bryan Assi’s C++ display engine to JavaScript. The first script in `index.html` contains the simulation. The second supplies a clock, maps input to the glass and draws with Canvas 2D.

- **Resonance** samples 57 columns in a 1,016-unit world. Each 466-unit display clips its own section, leaving an 84-unit gap. The original 8-bit touch coordinates drive a direct pulse and a damped reflection. A new tap replaces the previous pulse.
- **Totality** shares the 18.4-second art clock. The flare follows a 1.68-second arc. The far corona starts responding at 1.55 seconds. Touch height sets the arc.
- **Gravity** preserves the golden-angle start, area-weighted collisions, filtered tilt, touch repulsion, and circular boundary. Each of 20 balls per well is integrated in substeps with six collision passes. At most 80 ms advances per frame, so a long browser stall slows time instead of launching particles through the rim.

The original shared-canvas drawing code and single-display Gravity engine have different coordinate systems. Keeping them separate means a wave can cross the gap while the balls stay in their own wells. Browser gradients and antialiasing differ from the display rasterizer. Precise trajectories can diverge over time as input timing and floating-point arithmetic vary.

## Scope and verification

There are no accounts, analytics, stored preferences, network requests or device permissions. The slider supplies simulated tilt. The file contains no board drivers, radio pairing, Wi-Fi configuration, alert integration or usage readers. The preview cannot establish performance, alignment or synchronization on physical hardware.

Run `python3 smoke.py` with Python 3.9+ and Node.js 18+ on PATH. No package installation is required. The runner extracts the actual inline engine, checks coordinates sampled from the original C++ drawing commands, then exercises propagation in both directions, collision response, boundary containment and deterministic replay.

Artwork, interaction design and original visual engine by **Bryan Assi** ([@tarz-one](https://github.com/tarz-one)). The preview was rendered in this edition. No third-party render libraries, firmware or media are bundled.

## License

This browser edition is available under the [PolyForm Noncommercial 1.0.0 license](LICENSE). For commercial licensing inquiries, [contact Bryan](https://bryanassi.studio/contact).

Required Notice: Copyright 2026 Bryan Assi (https://github.com/tarz-one)
