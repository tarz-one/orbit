"""Build the sketch locally with the vendor's exact V3 display and LVGL sources."""

import argparse
import hashlib
from pathlib import Path
import os
import shutil
import sys
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile

from prepare_js import prepare_js
from board_changes import DRIVERS, CHANGES
from boards.ws175 import profile as ws175

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "build"
PROFILES = {"waveshare-1.43": None, "waveshare-1.75": ws175}
URL = "https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.43/ESP32-S3-AMOLED-1.43-Demo-V3.zip"
SHA = "0d407137e944059426dd44b34e9c153f058bf6d00d540faf912f7805a33cd67e"
ARDUINO = "ESP32-S3-AMOLED-1.43-Demo/Arduino/"


def archive():
    path = Path(os.environ.get("ORBIT_WAVESHARE_ZIP", BUILD / "waveshare-v3.zip"))
    if not path.exists() and "ORBIT_WAVESHARE_ZIP" not in os.environ:
        print("Downloading the Waveshare V3 examples…", file=sys.stderr, flush=True)
        with tempfile.NamedTemporaryFile(dir=BUILD, delete=False) as scratch:
            with urlopen(URL, timeout=90) as response:
                shutil.copyfileobj(response, scratch)
        Path(scratch.name).replace(path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != SHA:
        raise SystemExit(
            "Waveshare archive changed. Check the source and checksum before building."
        )
    return ZipFile(path)


def prepare(board="waveshare-1.43"):
    profile = PROFILES[board]
    BUILD.mkdir(exist_ok=True)
    output = BUILD if profile is None else BUILD / "experimental" / board
    sketch = output / "source" / "Orbit_Display"
    sketch.mkdir(parents=True, exist_ok=True)
    for source in (ROOT / "Orbit_Display").iterdir():
        if source.suffix in {".h", ".ino", ".cpp", ".c"}:
            shutil.copyfile(source, sketch / source.name)
    prepare_js(BUILD, sketch / "src/qjs")
    changes = CHANGES
    if profile:
        profile.copy_sources(sketch)
        changes = sorted(CHANGES + profile.CHANGES, key=lambda edit: edit[:3])
    with archive() as z:
        for name in DRIVERS:
            if profile and name in profile.OMIT:
                # A previous build must never contribute stale drivers.
                (sketch / name).unlink(missing_ok=True)
                continue
            lines = z.read(ARDUINO + "examples/07_LVGL_Test/" + name).decode().splitlines()
            for file, start, end, replacement in reversed(changes):
                if name == file:
                    lines[start:end] = replacement.splitlines()
            if name == "esp_lcd_sh8601.c":
                lines.insert(
                    0, "// Modified for Orbit by Bryan Assi. Original Apache-2.0 notice follows."
                )
            (sketch / name).write_text("\n".join(lines) + "\n")
        for name in z.namelist():
            if not name.startswith(ARDUINO + "libraries/") or name.endswith("/"):
                continue
            rel = name[len(ARDUINO + "libraries/") :]
            if rel not in (
                "lv_conf.h",
                "lvgl/lvgl.h",
                "lvgl/library.properties",
                "lvgl/LICENCE.txt",
            ) and not rel.startswith("lvgl/src/"):
                continue
            target = output / "libraries" / rel
            if not target.resolve().is_relative_to((output / "libraries").resolve()):
                raise ValueError("Unexpected library path")
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(z.read(name))
        for size in (18, 48):
            name = f"lv_font_montserrat_{size}"
            font = (output / f"libraries/lvgl/src/font/{name}.c").read_text()
            font = font.replace("../../lvgl.h", "lvgl.h").replace(
                name.upper(), "ORBIT_FONT_" + str(size)
            )
            font = font.replace(name, f"usage_font_{size}")
            (sketch / f"usage_font_{size}.c").write_text(font)
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(allow_abbrev=False)
    parser.add_argument("--board", choices=PROFILES, default="waveshare-1.43")
    print(prepare(parser.parse_args().board))
