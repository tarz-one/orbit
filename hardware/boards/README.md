# Orbit display compatibility

[Request a board](https://github.com/tarz-one/orbit/issues/new?template=board-request.yml) · [Report test results](https://github.com/tarz-one/orbit/issues/new?template=board-test.yml) · [Contribute a profile](#contribute-a-profile)

Studio 0.13.2 includes two exact Waveshare models. USB identifies the Espressif chip. Check every suffix on the printed board or order listing before choosing firmware. Different screens can use different pins, touch controllers, power circuits and flash layouts.

| Exact hardware | Status | What changes |
| --- | --- | --- |
| [Waveshare ESP32-S3-Touch-AMOLED-1.43](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.43) | Included · CO5300 hardware tested | 466 × 466, SH8601 or CO5300 detection, FT3168 touch, QMI8658 motion. |
| [Waveshare ESP32-S3-Touch-AMOLED-1.75](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75) | Included · experimental, awaiting hardware tests | 466 × 466, fixed CO5300, different QSPI pins, mirrored CST9217 touch, QMI8658. Test on USB power only. Excludes 1.75C. |
| [Waveshare ESP32-S3-Touch-AMOLED-1.43C](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.43C) | Research only | 8 MB flash, different display pins, CST820 and a different panel offset. Needs a storage layout and a plan for motion input. |
| [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) | Research only | 240 × 240, SPI GC9A01A, CST816S and 2 MB PSRAM. Needs a scaled renderer and memory tests for media and JavaScript. |
| [Seeed Round Display for XIAO + XIAO ESP32S3](https://wiki.seeedstudio.com/xiao_esp32s3_zephyr_rtos/) | Research only | A separate SPI screen and CHSC6X touch driver. Check the exact XIAO module and shield revision. |

## Test a board

**Unlisted display?** Keep its original firmware. Try the preview below and [request a profile](https://github.com/tarz-one/orbit/issues/new?template=board-request.yml) with the product link and exact revision. A similar size or chip is insufficient to select an image.

For an exact listed model, use the [Studio setup guide](../README.md#connect-one-display). Disconnect other displays. Flashing replaces the installed firmware and may affect saved data. Back up your board first. For an experimental board, have the manufacturer's recovery procedure and a known working image ready.

1. Confirm the model and port, then flash. After restart choose **Check USB → Test connection**. Record the reported panel and firmware. If you see a blank screen or a restart loop, stop, restore the known image using the manufacturer's instructions and report the failure.
2. Download [board-check.js](board-check.js) using **Download raw file**. Go to **Sketches → Import .js**, review the code, then choose **Run sketch**. Use **Install via USB → Check display → Send sketch**. Confirm only a matching code. Approving replaces the active sketch.
3. Look for an unbroken outer ring, TOP upright and red, green and blue bars from left to right. Touch the center and the four outer dots. Each should turn mint. Drag to check the white cursor and tilt to move the amber marker.
4. Install **Gallery → Focus timer**. Tap to start and pause. Close Studio, restart and check for 25:00. Try a second cold boot powered only by a USB charger. Hold for three seconds to exit. Restart once more to make sure it stays closed.
5. Optionally test Wi-Fi setup, all six modes, Send, Live, a GIF and video. Note resets, orientation or performance issues.
6. [Report the results](https://github.com/tarz-one/orbit/issues/new?template=board-test.yml) even if you only ran a few checks. Include the exact model, revision, OS and Studio version. Keep identifiers, setup screens, network details, pairing codes, logs and flash backups private.

## Preview a different panel

Open **Sketches → Preview a different panel** and select a round diameter or a rectangular width and height. Orbit centers the circle on the shorter side and reports the margins. Try 368 × 448 for a 368 px circle with 40 px above and below. This previews layout and touch positions. It cannot establish driver compatibility, available memory or frame rate.

[![Focus timer in the rectangular layout preview](panel-preview.png)](../SKETCHES.md)

## Compile the 1.75 experiment

Follow the [build prerequisites](../README.md#macos) and run this in `hardware`.

```sh
./flash-build.sh --board waveshare-1.75
bash tests/standalone.sh
```

The build uses the 1.43 archive for the shared QSPI transport and LVGL. It excludes the 1.43 panel probe and touch implementation. The 1.75 driver supplies the wiring, controller setup and touch protocol. Both profiles use the same renderer, 16 MB partition map and offline sketch runtime. The experimental output stays under `build/experimental/waveshare-1.75/`. Both desktop installers keep the two images separate. Neither command flashes a display.

The 1.75 profile follows Waveshare's [pin assignments](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/54816190c194c3a9cf612f85063899c89b18a776/examples/arduino/libraries/Mylibrary/pin_config.h), [panel sequence and touch orientation](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/54816190c194c3a9cf612f85063899c89b18a776/examples/esp-idf/03_esp-brookesia/components/esp32_s3_touch_amoled_1_75/esp32_s3_touch_amoled_1_75.c) and [CST9217 report format](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/54816190c194c3a9cf612f85063899c89b18a776/examples/arduino/libraries/SensorLib/src/touch/TouchDrvCST92xx.cpp). It leaves the AXP2101 at its power-on defaults. Battery power, sleep, the 1.75C variant and audio peripherals are outside this experiment.

## Contribute a profile

Start with a [board request](https://github.com/tarz-one/orbit/issues/new?template=board-request.yml) or an existing issue. A driver contribution can be build-only. Label it experimental and include public documentation for every board-specific assumption.

1. Fork the repository and create a directory under `hardware/boards/` for the exact revision. Follow [the 1.75 port](ws175/profile.py) for a similar QSPI screen. Document the panel, offsets, RGB order, power and reset sequence, touch transform, motion, memory and recovery procedure. Include source and license information. Keep binary images and private dumps out of the PR.
2. For a compatible ESP32-S3 with 16 MB flash and octal PSRAM, add the module under a unique slug in [prepare_board.py](../prepare_board.py). Each non-default profile builds under `build/experimental/<slug>/`. Check the [compiler options](../flash-build.sh) against the actual board. Other memory layouts, buses or chips need their own build and drivers.
3. For other shapes, [panel_fit.h](panel_fit.h) provides a scanline and touch mapper. For example, `orbit::PanelFit<368,448,192>` samples a 192-square source onto a portrait panel. Use an upright RGB565 source, draw black margins and convert touch through the same mapping. The existing LVGL paths use rotated strips. Integrating a different physical panel still requires a driver.
4. Run the checks below from `hardware`. Compile your own slug separately using `./flash-build.sh --board <slug>`. Verify the output, bootloader, partitions and recovery plan before using your board's documented upload tool. Never substitute a desktop image for another model.
5. Open a PR linking the issue, build command, simulator results and any physical report. The [board checks workflow](../../.github/workflows/board-tests.yml) runs without release credentials. New profiles stay out of the [desktop selector](../bridge/board_profiles.py) until reviewed and packaged. Hardware-tested status requires a physical report for the exact model and revision.

```sh
python3 -B -m unittest discover -s tests -p 'test_usb.py' -v
bash tests/standalone.sh
```

The simulator requires Python 3, a C++17 compiler, Bash and OpenSSL development headers on Linux. It downloads checksum-pinned QuickJS sources on first use. It exercises the board-check sketch, drawing, simulated flash storage, restart, USB transfer, touch decoding and panel geometry. A successful run does not prove that a physical display works.
