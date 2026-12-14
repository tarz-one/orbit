"""Run after building with python3 -B -m unittest discover -s tests -v. No physical board required."""

import hashlib
import io
import os
from types import SimpleNamespace
import json
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
if sys.platform != "win32":
    sys.path.insert(0, str(ROOT / "bridge"))
import media
import orbit_studio
from orbit_studio import Studio
from orbit_canvas import Canvas
import server

BUNDLE = Path(os.environ.get("ORBIT_TEST_APP", ROOT / "build/Orbit Studio.app"))
BUNDLE /= "bridge" if media.WINDOWS else "Contents/Resources/bridge"
PANELS = [f"{index:012x}" for index in range(1, 7)]


def wait_until(read, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = read()
        if result:
            return result
        time.sleep(0.025)
    raise AssertionError("Timed out waiting for Orbit")


class OrbitTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.app = self.make_app()

    def make_app(self):
        app = Studio(self.base, BUNDLE)
        app.canvas = Canvas(self.base, app)
        self.addCleanup(app.video.stop)
        return app

    def connect(self, count=1, version=10):
        for mac in PANELS[:count]:
            self.app.observe(version, 1, "", panel={"connection": "wifi"}, mac=mac)

    def group(self, prefix="all:"):
        return next(
            row["id"] for row in self.app.status()["targets"] if row["id"].startswith(prefix)
        )

    def generate(self, extension):
        path = self.base / ("moving." + extension)
        subprocess.run(
            [
                os.environ.get("ORBIT_FIXTURES", str(media.FFMPEG)),
                "-nostdin",
                "-v",
                "error",
                "-f",
                "lavfi",
                "-i",
                "testsrc2=size=96x64:rate=12:duration=2",
                str(path),
            ],
            check=True,
        )
        job = self.app.import_media(path.read_bytes(), path.name)
        result = wait_until(
            lambda: next(
                (row for row in self.app.status()["gifResults"] if row["id"] == job["id"]), None
            )
        )
        self.assertEqual(result["state"], "done", result)
        return job["id"]

    def test_solo_without_canvas_pair(self):
        app = self.app
        app.apply({"mode": "gravity"})
        self.connect()
        self.assertEqual(len(app.status()["targets"]), 1)
        self.assertEqual(app.status()["draft"]["mode"], "gravity")
        self.assertEqual(app.device_settings(10, PANELS[0])["mode"], "nucleus")
        app.send(PANELS[0])
        self.assertEqual(app.device_settings(10, PANELS[0])["mode"], "gravity")
        app.set_live(True, PANELS[0])
        app.apply({"bounce": 0.4}, PANELS[0])
        self.assertEqual(app.device_settings(10, PANELS[0])["bounce"], 0.4)
        app.set_live(False, PANELS[0])
        app.apply({"bounce": 0.2}, PANELS[0])
        self.assertEqual(app.device_settings(10, PANELS[0])["bounce"], 0.4)
        self.assertEqual(self.make_app().status()["draft"]["bounce"], 0.2)

    def test_six_independent_then_all_then_pair(self):
        app = self.app
        self.connect(6)
        for index, mac in enumerate(PANELS):
            app.select(mac)
            app.apply({"mode": orbit_studio.MODES[index + 1]})
            app.send(mac)
        self.assertEqual(
            [app.device_settings(10, m)["mode"] for m in PANELS], orbit_studio.MODES[1:7]
        )
        self.assertEqual(app.select(PANELS[2])["draft"]["mode"], "sigil")
        group = self.group()
        self.assertEqual(app.select(group)["previewSource"], PANELS[2])
        app.apply({"mode": "liquid"})
        self.assertEqual(self.make_app().status()["draft"]["mode"], "liquid")
        app.set_live(True, group)
        app.apply({"speed": 1.5}, group)
        self.assertTrue(all(app.device_settings(10, m)["speed"] == 1.5 for m in PANELS))
        app.set_live(False, group)
        app.canvas.pair.update(left=PANELS[0], right=PANELS[1])
        pair = self.group("pair:")
        app.select(pair)
        app.apply({"mode": "gravity"})
        app.send(pair)
        self.assertEqual(
            [app.device_settings(10, m)["mode"] for m in PANELS], ["gravity"] * 2 + ["liquid"] * 4
        )

    def test_changed_destination_cannot_broadcast(self):
        self.connect(2)
        old = self.group()
        self.app.select(old)
        self.connect(3)
        with self.assertRaises(ValueError):
            self.app.send(old)
        self.assertEqual(self.app.device_settings(10, PANELS[2])["revision"], 1)

    def test_preview_frames(self):
        for mode in orbit_studio.MODES[1:7]:
            self.app.apply({"mode": mode})
            self.assertGreater(len(self.app.frame({})), 2)
        for work in range(4):
            self.assertGreater(len(self.app.canvas.frame({"work": [str(work)]})), 4)

    def test_media_import_position_trim_delivery(self):
        app = self.app
        self.connect(2)
        for ext in ("gif", "mp4", "mov"):
            asset = self.generate(ext)
            app.apply({"mode": "gif", "asset": asset, "gifX": 10, "gifY": -4, "gifScale": 125})
            app.send(PANELS[0])
            controls = app.device_settings(10, PANELS[0])
            data = app.asset(controls["asset"])
            self.assertEqual(data[:4], b"ORBG")
            self.assertEqual(hashlib.sha256(data).hexdigest(), controls["assetHash"])
            self.assertNotEqual(controls["asset"], asset)
            self.assertTrue(app.packed_asset(controls["asset"]))
            self.assertEqual(app.device_settings(10, PANELS[1])["asset"], "")
        job = app.edit_gif({"id": asset, "start": 0.5, "duration": 1, "fit": "cover"})
        trimmed = wait_until(
            lambda: next((item for item in app.status()["assets"] if item["id"] == job["id"]), None)
        )
        self.assertEqual(trimmed["frames"], 12)
        self.assertEqual(trimmed["kind"], "video")
        with self.assertRaises(ValueError):
            app.import_media(b"not a movie!", "clip.mov")

    def test_stream_target_isolation_stop_and_version(self):
        asset = self.generate("mp4")
        app = self.app
        self.connect(6, 9)
        app.apply({"mode": "gif", "asset": asset})
        start = {"enabled": True, "asset": asset}
        with self.assertRaises(ValueError):
            app.stream(start, PANELS[0], PANELS[0])
        self.connect(6)
        app.stream(start, PANELS[0], PANELS[0])
        first = wait_until(lambda: app.video.read(PANELS[0]))
        self.assertEqual(len(first), 192 * 192 * 2)
        self.assertIsNone(app.video.read(PANELS[1]))
        app.stream({"enabled": False}, None, None)
        self.assertIsNone(app.video.read(PANELS[0]))
        group = self.group()
        app.select(group)
        app.apply({"mode": "gif", "asset": asset})
        app.stream(start, group, PANELS[0])
        wait_until(lambda: app.video.read(PANELS[0]))
        for mac in PANELS:
            self.assertEqual(len(app.video.read(mac)), media.FRAME_BYTES)
        self.assertEqual(app.video.status()["receiving"], 6)
        wait_until(lambda: not app.video.status()["active"])
        self.assertEqual(app.device_settings(10, PANELS[0])["mode"], "nucleus")

    def test_pairing_and_network_boundaries(self):
        session = server.PairingSession()
        code = session.issue()["code"]
        self.assertTrue(session.redeem(code))
        self.assertFalse(session.redeem(code))
        token = secrets.token_hex(32)

        def allowed(path, auth):
            return server.allow_request(
                "192.168.1.2", "192.168.1.3:18766", path, auth, "192.168.1.3", 18766, token
            )

        self.assertFalse(allowed("/device", ""))
        self.assertTrue(allowed("/device", "Bearer " + token))
        self.assertFalse(allowed("/studio/status", "Bearer " + token))
        self.assertFalse(allowed("/firmware/status", "Bearer " + token))

    def test_standalone_install_handshake(self):
        args = SimpleNamespace(lan_ip="192.168.1.5", support=self.base, port=18766)
        with patch.object(server, "Studio", return_value=self.app):
            handler = server.make_handler(args)
        key = (self.base / "pairing-key").read_text()
        mac = PANELS[0]

        def poll(target=mac, version=12, state="idle", token=key):
            raw = (
                f"GET /device HTTP/1.0\r\nHost: {args.lan_ip}:{args.port}\r\n"
                f"Authorization: Bearer {token}\r\nX-Round-Device: round-{target}\r\n"
                f"X-Orbit-Firmware: {version}\r\nX-Orbit-Standalone: {state}\r\n\r\n"
            )
            result = io.BytesIO()
            socket = SimpleNamespace(makefile=lambda *_: io.BytesIO(raw.encode()), sendall=result.write)
            handler(socket, ("192.168.1.20", 8000), None)
            return result.getvalue().split(b"\r\n\r\n", 1)

        source = 'ctx.fillStyle="#fcbe24";ctx.fillRect(0,0,192,192)'
        poll(version=11)
        with self.assertRaises(ValueError):
            self.app.install_sketch(source, mac, mac)
        poll()
        poll(PANELS[1])
        reply = self.app.install_sketch(source, mac, mac)
        self.assertEqual(reply["count"], 1)
        self.assertIn(b"403", poll(token="invalid")[0])
        self.assertNotIn(b"X-Orbit-Install", poll(PANELS[1])[0])
        self.assertNotIn(b"X-Orbit-Install", poll(version=11)[0])
        headers, data = poll()
        digest = hashlib.sha256(data).hexdigest()
        self.assertEqual(reply["id"], digest)
        self.assertIn(b"X-Orbit-Install: " + digest.encode(), headers)
        self.assertTrue(data.decode().endswith(source))
        self.assertEqual(poll()[1], data)
        for phase in ["confirm", "testing", "running"]:
            header, data = poll(state=phase + "," + digest)
            self.assertNotIn(b"X-Orbit-Install", header)
            self.assertEqual(json.loads(data)["controls"]["mode"], "nucleus")
            self.assertEqual(self.app.status()["deliveries"][0]["install"]["phase"], phase)
        self.assertNotIn(source, (self.base / "studio.json").read_text())
        self.assertFalse(self.app.installs)

    def test_standalone_group_preflight_and_expiry(self):
        app = self.app
        for mac in PANELS:
            app.observe(12, 1, "", panel={"connection":"wifi", "standalone":"idle"}, mac=mac)
        target = self.group()
        app.select(target)
        origin = app.status()["previewSource"]
        source = "ctx.fillRect(1,1,40,40)"
        for bad in ("", "x"*16384, "x\0", None):
            with self.assertRaises(ValueError):
                app.install_sketch(bad, target, origin)
        with self.assertRaises(ValueError):
            app.install_sketch(source, PANELS[0], origin)
        app.reports[PANELS[3]]["connection"] = "peer"
        with self.assertRaises(ValueError):
            app.install_sketch(source, target, origin)
        self.assertFalse(app.installs)
        app.reports[PANELS[3]]["connection"] = "wifi"
        result = app.install_sketch(source, target, origin)
        self.assertEqual(result["count"], 6)
        with self.assertRaises(ValueError):
            app.install_sketch(source, target, origin)
        for mac in PANELS:
            self.assertEqual(app.sketch_offer(mac, "idle")[0], result["id"])
            app.installs[mac]["expires"] -= 21
            self.assertIsNone(app.sketch_offer(mac, "idle"))
        app.install_sketch(source, target, origin)
        app.send(target, origin)
        self.assertFalse(app.installs)

    def test_authenticated_video_over_the_device_protocol(self):
        # Exercise the same HTTP parser and app routes as a real panel, with no listener.
        args = SimpleNamespace(lan_ip="192.168.1.5", support=self.base, port=18766)
        with patch.object(server, "Studio", return_value=self.app):
            handler = server.make_handler(args)
        token = (self.base / "pairing-key").read_text()

        def request(mac, key, version=10, gesture=""):
            socket = SimpleNamespace()
            raw = (
                f"GET /device HTTP/1.0\r\nHost: {args.lan_ip}:{args.port}\r\n"
                f"Authorization: Bearer {key}\r\nX-Round-Device: round-{mac}\r\n"
                f"X-Orbit-Input: {gesture}\r\nX-Orbit-Firmware: {version}\r\nX-Orbit-Stream: rgb565le-192\r\n\r\n"
            )
            socket.makefile = lambda *_: io.BytesIO(raw.encode())
            result = io.BytesIO()
            socket.sendall = result.write
            handler(socket, ("192.168.1.10", 8000), None)
            return result.getvalue().split(b"\r\n\r\n", 1)

        self.assertIn(b"403", request(PANELS[0], "")[0])
        for mac in PANELS:
            header, body = request(mac, token)
            self.assertEqual(json.loads(body)["controls"]["mode"], "nucleus")
        asset = self.generate("mov")
        self.app.apply({"mode": "gif", "asset": asset})
        self.app.stream({"enabled": True, "asset": asset}, PANELS[0], PANELS[0])
        wait_until(lambda: self.app.video.read(PANELS[0]))
        headers, pixels = request(PANELS[0], token)
        self.assertIn(b"application/octet-stream", headers)
        self.assertEqual(len(pixels), media.FRAME_BYTES)
        self.assertIn(b"application/json", request(PANELS[1], token)[0])
        self.assertIn(b"application/json", request(PANELS[0], token, 9)[0])
        self.app.video.stop()
        self.assertIn(b"application/json", request(PANELS[0], token)[0])

        request(PANELS[0], token, 11)
        result = self.app.start_sketch(PANELS[0], PANELS[0])
        self.assertTrue(result["interactive"])
        session = result["session"]
        push = self.app.video.push_sketch
        frame = bytes([1, 254]) * (192 * 192)
        with self.assertRaises(ValueError):
            push("other session", frame)
        with self.assertRaises(ValueError):
            push(session, frame[:-1])
        self.assertIsNone(push(session, frame)["input"])
        self.assertIn(b"403", request(PANELS[0], "wrong", 11)[0])
        self.assertIn(b"application/json", request(PANELS[1], token, 11)[0])
        headers, body = request(PANELS[0], token, 11, "465,0,1,-50,75,3")
        self.assertIn(b"X-Orbit-Sketch: 1", headers)
        self.assertEqual(body, frame)
        reply = push(session, frame)
        self.assertEqual(reply["receiving"], 1)
        self.assertEqual(reply["input"], dict(x=1, y=0, pressed=True, tiltX=-.5, tiltY=.75, taps=3))
        push(session, None)
        self.assertIn(b"application/json", request(PANELS[0], token, 11)[0])

    def test_sketch_does_not_replace_a_saved_scene(self):
        self.connect(2)
        config = self.app.status()["config"]
        with self.assertRaises(ValueError):
            self.app.start_sketch(PANELS[1], PANELS[1])
        result = self.app.start_sketch(PANELS[0], PANELS[0])
        self.assertFalse(result["interactive"])
        with self.assertRaises(ValueError):
            self.app.start_sketch(PANELS[0], PANELS[0])
        self.app.video.last_frame -= 3
        self.assertFalse(self.app.video.status()["active"])
        with self.assertRaises(ValueError):
            self.app.video.push_sketch(result["session"], bytes(media.FRAME_BYTES))
        self.assertEqual(self.app.status()["config"], config)

    def test_flash_requires_usb_and_explicit_confirmation(self):
        calls = []
        port = "COM12" if media.WINDOWS else "/dev/cu.usbmodemORBITTEST"
        if media.WINDOWS:
            devices = [SimpleNamespace(device="COM12", vid=0x303A, serial_number=None),
                       SimpleNamespace(device="COM4", vid=0x067B, serial_number=None),
                       SimpleNamespace(device="LPT1", vid=0x303A, serial_number=None)]
            self.enterContext(patch("serial.tools.list_ports.comports", return_value=devices))
            self.enterContext(patch("orbit_canvas.read_flat_heading", return_value=None))
            self.assertEqual([p["port"] for p in self.app.ports()], ["COM12"])

        def run(cmd, **kw):
            calls.append("upload" if "write-flash" in cmd else cmd[1])
            data = {
                "detected_ports": [
                    {
                        "port": {
                            "address": port,
                            "protocol": "serial",
                            "properties": {"vid": "0x303a"},
                        }
                    }
                ]
            }
            return subprocess.CompletedProcess(cmd, 0, stdout=json.dumps(data))

        self.app.runner = run
        with patch.object(orbit_studio, "CLI", Path(sys.executable)):
            with self.assertRaises(ValueError):
                self.app.update_firmware({"port": port})
            req = {"port": port, "confirm": "replace-display-firmware"}
            with self.assertRaises(ValueError):
                self.app.update_firmware(req)
            self.assertNotIn("upload", calls)
            req["model"] = "ESP32-S3-Touch-AMOLED-1.43"
            self.app.update_firmware(req)
            wait_until(lambda: self.app.firmware["state"] == "done")
            self.assertEqual(calls.count("upload"), 1)

    def test_verified_and_experimental_images_are_separate(self):
        from board_profiles import confirmed_profile, DEFAULT
        exp = "ESP32-S3-Touch-AMOLED-1.75"
        for model in ("../", exp + "C", "any", None, DEFAULT + "C"):
            with self.assertRaises(ValueError):
                confirmed_profile({"model": model, "experimental": True})
        for risk in (None, False, 1, "true"):
            with self.assertRaisesRegex(ValueError, "experimental"):
                confirmed_profile({"model": exp, "experimental": risk})
        self.assertTrue(confirmed_profile({"model": exp, "experimental": True}).experimental)
        for model, folder in [(DEFAULT, ""), (exp, "waveshare-1.75")]:
            cmd = self.app.flash_command("COM12", model)
            root = BUNDLE / "firmware" / folder
            self.assertEqual(Path(cmd[-1]), root / "Orbit_Display.ino.bin" if "write-flash" in cmd else root)
            self.assertTrue(self.app.firmware_ready(model))

    def test_usb_lock_and_disconnected_port_block_io(self):
        with patch.object(self.app, "ports", return_value=[{"port": "COM12"}]), patch("orbit_canvas.Wire") as wire:
            with self.assertRaisesRegex(ValueError, "Reconnect"):
                self.app.usb_sketch("status", {"port": "COM9"})
            with self.app.canvas.usb_lock:
                with self.assertRaisesRegex(ValueError, "busy"):
                    self.app.usb_sketch("status", {"port": "COM12"})
            self.app.live = True
            with self.assertRaisesRegex(ValueError, "Stop Live"):
                self.app.usb_sketch("install", {"port": "COM12"})
            self.assertFalse(self.app.usb_lock.locked())
            wire.assert_not_called()
