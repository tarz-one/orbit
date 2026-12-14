"""Build on Windows x64 with Python 3.13 and MinGW-w64. See windows/README.md."""
from hashlib import sha256
import os
from pathlib import Path
import shutil
import struct
import tarfile
import subprocess
import sys
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
APP = BUILD / "windows" / "Orbit Studio"
RUNTIME = APP / "runtime"
BRIDGE = APP / "bridge"
NOTICES = APP / "Licenses"
PY = "3.13.17"
WEB = "1.0.4370.26"
VERSION = "0.13.1"


def download(url, digest):
    dest = BUILD / url.rsplit("/", 1)[-1]
    if not dest.exists():
        with urlopen(url, timeout=90) as response, dest.open("wb") as output:
            shutil.copyfileobj(response, output)
    if sha256(dest.read_bytes()).hexdigest() != digest:
        raise ValueError(f"Unexpected checksum for {dest.name}. Remove the cached file and retry.")
    return dest


def package():
    if sys.platform != "win32" or sys.version_info[:2] != (3, 13) or sys.maxsize <= 2**32:
        raise SystemExit("Build with 64-bit Python 3.13 on Windows.")
    os.chdir(ROOT)
    iscc = os.environ.get("ISCC") or shutil.which("ISCC.exe")
    if not iscc:
        raise SystemExit("Install Inno Setup 7 and set ISCC to its ISCC.exe path.")
    APP.mkdir(parents=True, exist_ok=False)
    NOTICES.mkdir()
    BRIDGE.mkdir()
    for src in Path("bridge").iterdir():
        if src.suffix in (".js", ".html"):
            text = src.read_text(encoding="utf-8").replace("Mac", "PC").replace("⌘C", "Ctrl+C")
            (BRIDGE / src.name).write_text(text, encoding="utf-8")
        elif src.suffix in (".py", ".css", ".webp", ".png", ".ttf", ".txt"):
            shutil.copy2(src, BRIDGE)
    subprocess.run([sys.executable, "-B", "gallery_bundle.py", BRIDGE / "gallery.json"], check=True)
    shutil.copy2("../LICENSE", APP)
    for src in Path("mac/notices").glob("*.txt"):
        if src.name != "Third-party.txt":
            shutil.copy2(src, NOTICES)
    shutil.copy2("windows/README.md", APP)
    # Pin the exact firmware shipped in the Mac app and copy only named files.
    board = download(
        "https://github.com/tarz-one/orbit/releases/download/v0.13.1/Orbit-Firmware-0.13.1-build-resources.tar.gz",
        "5b00be05fd94d08a64517c4bfc13945ed5ba1c70ca2374914208017abe6ee878")
    with tarfile.open(board, "r:gz") as z:
        names = ["bridge/LVGL-LICENCE.txt", "Licenses/esptool-5.0.2.tar.gz"]
        for directory in ("bridge/firmware", "bridge/firmware/waveshare-1.75"):
            (APP / directory).mkdir()
            names.extend(directory + "/" + file for file in (
                "Orbit_Display.ino.bootloader.bin", "Orbit_Display.ino.partitions.bin",
                "Orbit_Display.ino.bin", "boot_app0.bin"))
        for name in names:
            (APP / name).write_bytes(z.extractfile(name).read())
    python = download(f"https://www.python.org/ftp/python/{PY}/python-{PY}-embed-amd64.zip",
                      "9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38")
    with ZipFile(python) as z:
        z.extractall(RUNTIME)
    (RUNTIME / "python313._pth").write_text("python313.zip\n.\npackages\n../bridge\nimport site\n")
    packages = RUNTIME / "packages"
    subprocess.run([sys.executable, "-m", "pip", "install", "--disable-pip-version-check",
                    "--no-compile", "--target", packages, "esptool==5.0.2", "pyserial==3.5"],
                   check=True)
    for scripts in ("bin", "Scripts"):
        if (packages / scripts).is_dir():
            shutil.rmtree(packages / scripts)
    for name in ("ffmpeg.exe", "ffprobe.exe", "codecs.sh", "ffmpeg-8.1.4.tar.xz", "COPYING.LGPLv2.1"):
        dest = RUNTIME / "media" if name.endswith(".exe") else NOTICES
        dest.mkdir(exist_ok=True)
        shutil.copy2(BUILD / "codecs" / name, dest)
    sdk = download(
        f"https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/{WEB}/microsoft.web.webview2.{WEB}.nupkg",
        "1c0dacac84b70109b3fd42f90c53a0ba942abc3a87590d7a4e0ccd86e4a06cf4")
    assemblies = ["Microsoft.Web.WebView2.Core.dll", "Microsoft.Web.WebView2.WinForms.dll"]
    with ZipFile(sdk) as z:
        for dll in assemblies:
            (APP / dll).write_bytes(z.read("lib/net462/" + dll))
        (APP / "WebView2Loader.dll").write_bytes(z.read("runtimes/win-x64/native/WebView2Loader.dll"))
        (NOTICES / "WebView2.txt").write_bytes(z.read("LICENSE.txt"))
    subprocess.run(["g++", "-std=c++17", "-O2", "-shared", "-static", "-s",
                    "-Wl,--export-all-symbols", "-IOrbit_Display", "mac/PreviewEngine.cpp",
                    "Orbit_Display/visual_engine.cpp", "-o", BRIDGE / "OrbitPreview.dll"], check=True)
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    subprocess.run([csc, "/nologo", "/target:winexe", "/platform:x64", "/optimize+",
                    f"/win32icon:{ROOT / 'windows' / 'Orbit.ico'}", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll",
                    *[f"/r:{APP / dll}" for dll in assemblies],
                    f"/out:{APP / 'Orbit Studio.exe'}", ROOT / "windows/Orbit.cs",
                    ROOT / "windows/WindowLayout.cs"], check=True)
    # Reuse the embedded 256 px PNG as Setup's small header image.
    icon = Path("windows/Orbit.ico").read_bytes()
    for i in range(struct.unpack_from("<H", icon, 4)[0]):
        w, h, length, offset = struct.unpack_from("<BB6xII", icon, 6 + 16 * i)
        if w == h == 0:
            (BUILD / "Orbit.png").write_bytes(icon[offset:offset + length])
            break
    else:
        raise ValueError("Expected a 256 px Orbit icon")
    subprocess.run([iscc, "/Qp", f"/DOrbitVersion={VERSION}", ROOT / "windows/Orbit.iss"], check=True)


if __name__ == "__main__":
    package()
