# Orbit

Orbit is a Mac app for turning round ESP32 touchscreens into interactive art. Play a loop on one display or pair two so a wave can travel from one screen to the other.

Connect a **Waveshare ESP32-S3-Touch-AMOLED-1.43** over USB, flash it from Orbit, then pair it over Wi-Fi. Import a GIF or tune a generative scene. Choose **Left**, **Right** or **Both** and press **Send** once, or turn on **Live** to follow your edits.

## Try the browser preview

This repo currently contains the interactive preview. The Mac app and firmware are separate.

[Download the ZIP](https://github.com/tarz-one/orbit/archive/refs/heads/main.zip), unzip it and open `index.html`. Pluck a string in **Resonance**, tap an eclipse in **Totality** or drag through **Gravity**. No hardware needed.

![A wave travels across two round displays in Resonance](preview.png)

## Contribute

New interactions, artwork and fixes are welcome. [Open an issue](https://github.com/tarz-one/orbit/issues) or send a pull request. Run `python3 smoke.py` with Node.js 18+ to check the simulations.

[MIT License](LICENSE) · Bryan Assi
