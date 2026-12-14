# Orbit Studio for Windows

This unsigned preview targets Windows 11 x64. Close Orbit and run **Setup.exe**. Launch Orbit Studio from Start. Setup installs for your Windows account and registers Orbit Studio under Installed apps. After confirming it opens from Start, you can remove the installer and the old portable folder. Windows may show an unknown publisher warning. If Orbit reports a missing browser runtime, use [Microsoft's WebView2 installer](https://developer.microsoft.com/microsoft-edge/webview2/).

Your library and pairing data stay in %LOCALAPPDATA%\Orbit Studio. The editor works offline. In Sketches, import a trusted .js sketch, review the source and choose Run sketch. If you flashed from an earlier version of Studio, back up your display and flash it once from 0.13.2, even if it reports firmware 12. Choose **Install via USB**. Tap the center if the six characters match. Wi-Fi is optional for standalone sketches. See the [sketch guide](https://github.com/tarz-one/orbit/blob/main/hardware/SKETCHES.md). For a display, open **Displays** and follow the USB and Wi-Fi steps on a trusted private network. The app leaves firewall rules alone. If your PC changes networks, close Orbit and reopen it.

## Build from source

1. On Ubuntu with the MinGW x64 cross compiler and NASM installed, run bash hardware/windows/codecs.sh. Copy the resulting hardware/build/codecs folder to the same location in a clean checkout on Windows.
2. On Windows with 64-bit Python 3.13, MinGW-w64 g++ and the .NET Framework compiler and Inno Setup 7 installed, open the hardware directory. Set ISCC to the full path to ISCC.exe and run python -X utf8 windows/build.py.
3. Install imageio-ffmpeg==0.6.0 for test fixtures only, then run python -X utf8 windows/check.py with the installed program folder as its only argument. GitHub Actions verifies installation, launch, reinstallation and removal on a clean runner.

## Components

Orbit is MIT licensed. The firmware and its notices come from the [Orbit v0.13.2 board build](https://github.com/tarz-one/orbit/tree/v0.13.2/hardware). It includes Arduino-ESP32 3.3.0, QuickJS-NG 0.14.0, LVGL, Montserrat, modified Waveshare V3 drivers and the Espressif SH8601 driver. The build verifies the firmware 12 build archive before extracting four flash segments for each of the two board profiles. Rebuild the firmware on macOS with the instructions in hardware/README.md.

The separate esptool command is distributed with its source in Licenses. The separate FFmpeg and ffprobe programs are built from the unmodified FFmpeg sources under LGPL 2.1 or later. The source, license and build script are in Licenses. The Microsoft WebView2 SDK license is there too. See runtime for the Python license and individual package notices, and bridge for the Space Grotesk and LVGL licenses.
