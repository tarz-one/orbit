"""Verify flash offsets against the compiled image and collect runtime notices."""
from importlib import metadata
import os
from pathlib import Path
import shutil
import sys
import sysconfig

from PyInstaller.archive.readers import CArchiveReader

from bridge.board_profiles import PROFILES

resources = Path(sys.argv[1])
esp = Path(os.getenv("ARDUINO_DATA_DIR", Path.home() / "Library/Arduino15")) / "packages/esp32"
core = esp / "hardware/esp32/3.3.0"
for profile in PROFILES.values():
    dest = resources / "bridge" / "firmware" / profile.folder
    dest.mkdir(exist_ok=True, parents=True)
    build = Path("build/experimental") / profile.folder if profile.folder else Path("build")
    merged = (build / "esp32/Orbit_Display.ino.merged.bin").read_bytes()
    regions = {
        0: (build / "firmware/Orbit_Display.ino.bootloader.bin"),
        0x8000: (build / "firmware/Orbit_Display.ino.partitions.bin"),
        0xe000: core / "tools/partitions/boot_app0.bin",
        0x10000: (build / "firmware/Orbit_Display.ino.bin"),
    }
    private_paths = (b"/Users/", b"/home/", os.fsencode(Path.cwd()) + b"/")
    for offset, source in regions.items():
        data = source.read_bytes()
        if not data or data != merged[offset:offset + len(data)]:
            raise SystemExit(f"Flash mismatch at {offset:#x} for {source.name}")
        if any(prefix in data for prefix in private_paths):
            raise SystemExit(f"Local build path in {source.name}. Rebuild with path remapping.")
        shutil.copyfile(source, dest / source.name)

# Scan inside compressed Python bytecode too. A plain search of the ZIP misses it.
for tool in ("OrbitBridge", "esptool"):
    archive = CArchiveReader(str(resources / "tools" / tool / tool))
    for name in archive.toc:
        if not name.endswith(".pyz"):
            continue
        modules = archive.open_embedded_archive(name)
        for module in modules.toc:
            raw = modules.extract(module, raw=True) or b""
            if os.fsencode(Path.home()) + b"/" in raw or os.fsencode(Path.cwd()) + b"/" in raw:
                raise SystemExit(f"Local build path in {tool} module {module}")

notices = resources / "Licenses"
notices.mkdir(exist_ok=True)
shutil.copyfile(Path(sysconfig.get_path("stdlib")) / "LICENSE.txt", notices / "Python.txt")
for dist in metadata.distributions():
    for path in dist.files or ():
        if ".dist-info" in str(path) and path.name.upper().startswith(("LICENSE", "LICENCE", "COPYING")):
            shutil.copyfile(path.locate(), notices / f"{dist.name}-{dist.version}-{path.name}.txt")
for source in Path("mac/notices").glob("*.txt"):
    shutil.copyfile(source, notices / source.name)
for source in ("build/esptool-5.0.2.tar.gz", "package-tools.sh", "mac/usb_cli.py", "requirements-build.txt"):
    shutil.copyfile(source, notices / Path(source).name)
