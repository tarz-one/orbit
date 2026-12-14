#!/bin/bash
# Build two independent console programs. esptool is invoked only as a separate process.
set -euo pipefail
cd "$(dirname "$0")"
export PYINSTALLER_CONFIG_DIR="$PWD/build/pyinstaller-cache"
if [[ ! -x build/pack-env/bin/python ]]; then uv venv --python 3.13 build/pack-env; fi
py="$PWD/build/pack-env/bin/python"
uv pip sync --python "$py" requirements-build.txt
# uv records its installation folder in CPython's build variables. Give the
# frozen helpers a relocatable copy without changing the developer's interpreter.
"$py" - <<'PYCONFIG'
import importlib
from pathlib import Path
import sys
import sysconfig

name = sysconfig._get_sysconfigdata_name()
source = Path(importlib.import_module(name).__file__).read_text()
folder = Path("build/portable-config")
folder.mkdir(exist_ok=True)
(folder / (name + ".py")).write_text(source.replace(sys.base_prefix, "/usr/local"))
PYCONFIG
pack() {
  "$py" -m PyInstaller --noconfirm --log-level WARN --onedir --distpath build/tools \
    --paths "$PWD/build/portable-config" --workpath build/tool-work --specpath build/tool-spec --exclude-module tkinter \
    --exclude-module unittest --exclude-module pytest --exclude-module IPython "$@"
}
pack --name OrbitBridge --paths "$PWD/bridge" --hidden-import serial.tools.list_ports "$PWD/bridge/server.py"
pack --name esptool --collect-data esptool --copy-metadata esptool "$PWD/mac/usb_cli.py"
build/tools/esptool/esptool version
archive=build/esptool-5.0.2.tar.gz
if [[ ! -f "$archive" ]]; then
  curl -fsSL https://files.pythonhosted.org/packages/6c/d1/92d407cffc2d7d0113ba965a1b79bf80c1ccfdb9f86495e31de07669472f/esptool-5.0.2.tar.gz -o "$archive.part"
  mv "$archive.part" "$archive"
fi
echo "05cc4732eb2a9a7766c9e3531f7943d76ff0ca06dc9cd308d1d3d0b72f74aac2  $archive" | shasum -a 256 -c -
