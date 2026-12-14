"""Exercise the packaged runtime on loopback with a blank home and no development PATH."""

from pathlib import Path
import hashlib
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from urllib.request import Request, urlopen
from urllib.error import HTTPError

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT / "build/Orbit Studio.app"
WINDOWS = sys.platform == "win32"
BUNDLE = Path(os.environ.get("ORBIT_TEST_APP", DEFAULT))
if not WINDOWS:
    BUNDLE /= "Contents/Resources"
TOOLS = BUNDLE / "tools"
PYTHON = [BUNDLE / "runtime/python.exe", "-X", "utf8", "-B"]


class PackagedTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.env = {"PATH": "/usr/bin:/bin", "HOME": tmp.name, "TMPDIR": tmp.name}
        self.env["LANG"] = "en_US.UTF-8"
        if WINDOWS:
            self.env = dict(os.environ, PATH=str(Path(os.environ["SystemRoot"]) / "System32"),
                            HOME=tmp.name, USERPROFILE=tmp.name, TEMP=tmp.name, TMP=tmp.name)

    def test_packaged_flash_images(self):
        # No serial endpoint and no write-flash command. Reassemble all four segments offline.
        esp = [*PYTHON, "-m", "esptool"] if WINDOWS else [TOOLS / "esptool/esptool"]
        for folder, expected in (
            ("", "99c7046e24b8af8ef1fd235a942c7b21d68e7b2b8cd4b5793214963468cb5cff"),
            ("waveshare-1.75", "385a67c8a65b7f2bf32f764127f7d01902779ebd6e1453f4eda6fd6ac48b99e6"),
        ):
            with self.subTest(folder=folder):
                fw = BUNDLE / "bridge/firmware" / folder
                result = self.home / (folder + "merged.bin")
                cmd = [*esp, "--chip", "esp32s3", "merge-bin", "-o", result, "--pad-to-size", "16MB",
                       "0x0", fw / "Orbit_Display.ino.bootloader.bin",
                       "0x8000", fw / "Orbit_Display.ino.partitions.bin",
                       "0xe000", fw / "boot_app0.bin", "0x10000", fw / "Orbit_Display.ino.bin"]
                subprocess.run(cmd, check=True, env=self.env, timeout=20, stdout=subprocess.DEVNULL)
                if WINDOWS:
                    self.assertEqual(hashlib.sha256(result.read_bytes()).hexdigest(), expected)
                else:
                    build = ROOT / "build"
                    if folder:
                        build = build / "experimental" / folder
                    self.assertEqual(result.read_bytes(), (build / "esp32/Orbit_Display.ino.merged.bin").read_bytes())

    def test_fresh_install(self):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        base = f"http://127.0.0.1:{port}"
        launcher = [*PYTHON, BUNDLE / "bridge/server.py"] if WINDOWS else [TOOLS / "OrbitBridge/OrbitBridge"]
        proc = subprocess.Popen(
            [*launcher, "--port", str(port), "--support", self.home / "studio"],
            cwd=self.home, env=self.env, stdout=subprocess.DEVNULL)
        self.addCleanup(proc.wait, timeout=10)
        self.addCleanup(proc.terminate)

        def get(route, body=None, filename=None):
            headers = {"X-Orbit-Studio": "1", "Content-Type": "application/json"}
            if filename:
                headers.update({"X-Orbit-Filename": filename, "Content-Type": "application/octet-stream"})
            elif body:
                body = json.dumps(body).encode()
            with urlopen(Request(base + route, body, headers), timeout=10) as response:
                return response.read()

        for _ in range(120):
            try:
                if json.loads(get("/health"))["bridge"] == "running":
                    break
            except OSError:
                time.sleep(.1)
        else:
            self.fail("Bundled helper did not start")
        for route in ("/modes", "/gifs", "/canvas", "/sketches", "/setup"):
            page = get(route)
            self.assertIn(b'aria-label="Dark mode"', page)
            for marker in (b"__CHROME__", b"__SKETCH_JS__", b"__PLANET__", b"__GALLERY__"):
                self.assertNotIn(marker, page)
        editor = get("/sketches")
        self.assertIn(b"Install via USB", editor)
        self.assertIn(b"Install over Wi-Fi", editor)
        self.assertIn(b"Test connection", get("/setup"))
        boards = json.loads(get("/firmware/status"))["boards"]
        self.assertEqual([(b["model"], b["experimental"], b["available"]) for b in boards],
                         [("ESP32-S3-Touch-AMOLED-1.43", False, True), ("ESP32-S3-Touch-AMOLED-1.75", True, True)])
        for action in ("install", "status", "setup"):
            with self.assertRaises(HTTPError) as failure:
                get("/studio/usb/" + action, {"port": "/invalid", "source": "x" * 4000 if action == "install" else ""})
            self.assertEqual(failure.exception.code, 400)
            self.assertIn(b"USB data cable", failure.exception.read())
            failure.exception.close()
        self.assertIn(b"Tidepool", editor)
        self.assertIn(b"Focus timer", editor)
        with urlopen(base + "/sketch-worker.js", timeout=5) as worker:
            self.assertIn("connect-src 'none'", worker.headers["Content-Security-Policy"])
            engine = worker.read()
            self.assertIn(b"OffscreenCanvas", engine)
            self.assertIn(b"function orbitDevice(", engine)
        self.assertEqual(json.loads(get("/studio/sketch/read", {"check": True}))["data"], {})
        example = {"value": 72, "label": "REMAINING"}
        get("/studio/sketch/data", {"data": example})
        self.assertEqual(json.loads(get("/studio/sketch/read", {"check": True}))["data"], example)
        self.assertTrue(json.loads(get("/firmware/status"))["available"])
        self.assertEqual(json.loads(get("/studio/status"))["assets"], [])
        for route in ("/studio/frame", "/studio/thumbnails", "/canvas/frame"):
            self.assertGreater(len(get(route)), 16)
        for ext in ("gif", "mp4", "mov"):
            path = self.home / ("sample." + ext)
            # FFmpeg is only used by the test harness to generate independent fixtures.
            subprocess.run([os.environ.get("ORBIT_FIXTURES", "ffmpeg"), "-v", "error", "-f", "lavfi", "-i",
                            "testsrc2=size=96x64:rate=12:duration=2", path], check=True)
            job = json.loads(get("/studio/import", path.read_bytes(), path.name))
            for _ in range(200):
                status = json.loads(get("/studio/status"))
                result = next((item for item in status["gifResults"] if item["id"] == job["id"]), None)
                if result:
                    break
                time.sleep(.05)
            self.assertTrue(result and result["state"] == "done", (ext, result))
            asset = next(item for item in status["assets"] if item["id"] == job["id"])
            self.assertEqual(asset["kind"], "gif" if ext == "gif" else "video")
            self.assertIn(asset["frames"], range(23, 26))
            if ext == "gif":
                continue
            if WINDOWS:
                import media
                decode = media.command(path, 0, 2, "cover", "pipe:1", stream=True)
            else:
                decode = [TOOLS / "OrbitMedia", "decode", path, "0", "2", "cover", "10", "pipe:1"]
            frames = subprocess.check_output(
                decode,
                env=self.env, timeout=10)
            size = 192 * 192 * 2
            self.assertEqual(len(frames), 20 * size)
            self.assertNotEqual(frames[:size], frames[-size:])
