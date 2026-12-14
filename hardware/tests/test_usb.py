"""Check USB sketch transport without opening serial devices."""
import hashlib
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bridge"))
import usb_sketch


class Display:
    mac = "000000000001"

    def __init__(self):
        self.received = bytearray()
        self.status = "idle"
        self.sent = []

    def ask(self, command):
        assert len(command) < 108
        self.sent.append(command)
        parts = command.split()
        if len(parts) > 2:
            if parts[2] == "BEGIN":
                self.length = int(parts[3])
                self.digest = parts[4]
            elif parts[2] == "DATA":
                assert int(parts[3]) == len(self.received)
                self.received.extend(bytes.fromhex(parts[4]))
            elif parts[2] == "SAVE":
                assert len(self.received) == self.length
                assert hashlib.sha256(self.received).hexdigest() == self.digest == parts[3]
                self.status = "confirm," + self.digest
            else:
                raise AssertionError(command)
        return dict(mac=self.mac, ok=True, sketch=self.status, firmware=12,
                    offset=len(self.received), setup=False)


class UsbTests(unittest.TestCase):
    def test_upload_stops_for_physical_confirmation(self):
        wire = Display()
        # Split UTF-8 characters across chunks and exercise the maximum byte count.
        source = "a" + "€" * 5461
        result = usb_sketch.offer(wire, wire.mac, source)
        self.assertEqual(wire.received, source.encode())
        self.assertEqual(wire.status, "confirm," + result)

    def test_wrong_board_or_pending_install_writes_nothing(self):
        for status, mac in (("idle", "000000000002"), ("confirm,abc", Display.mac),
                            ("testing,abc", Display.mac)):
            wire = Display()
            wire.status = status
            with self.assertRaises(ValueError):
                usb_sketch.offer(wire, mac, "ctx.fillRect(0,0,2,2)")
            self.assertEqual(wire.sent, ["ORBIT SKETCH"])

    def test_empty_binary_oversize_rejected_before_io(self):
        for source in ("", "x\x00y", "a" * 16385):
            wire = Display()
            with self.assertRaises(ValueError):
                usb_sketch.offer(wire, wire.mac, source)
            self.assertFalse(wire.sent)

    def test_desktop_rechecks_identity_and_returns_only_display_fields(self):
        wire = Display()
        row = usb_sketch.control(wire, "status", {})
        self.assertNotIn("mac", row)
        self.assertEqual(row["phase"], "idle")
        self.assertEqual(wire.sent, ["ORBIT STATE", "ORBIT SKETCH"])
        req = {"device": row["device"], "source": "ctx.fillRect(1,2,3,4)"}
        wire.mac = "000000000002"
        for action in ("status", "install", "setup"):
            with self.assertRaisesRegex(ValueError, "changed"):
                usb_sketch.control(wire, action, req)
        self.assertEqual(wire.sent[2:], ["ORBIT STATE"] * 3)
        wire.mac = Display.mac
        result = usb_sketch.control(wire, "install", req)
        self.assertEqual(result["phase"], "confirm")
        self.assertEqual(result["id"], wire.digest)
        self.assertTrue(wire.received.endswith(req["source"].encode()))
        wire.status = "running," + wire.digest
        self.assertEqual(usb_sketch.control(wire, "status", req)["phase"], "running")

    def test_setup_requires_explicit_matching_device(self):
        wire = Display()
        with self.assertRaisesRegex(ValueError, "changed"):
            usb_sketch.control(wire, "setup", {})
        self.assertNotIn("ORBIT SETUP", wire.sent)
        def ask(command):
            result = Display.ask(wire, command)
            result["setup"] = "ORBIT SETUP" in wire.sent
            return result
        wire.ask = ask
        device = usb_sketch.control(wire, "status", {})["device"]
        self.assertTrue(usb_sketch.control(wire, "setup", {"device": device})["setup"])
        with self.assertRaises(ValueError):
            usb_sketch.control(wire, "install", {"device": device, "source": "ctx.fillRect(0,0,1,1)"})
        self.assertFalse(wire.received)

    def test_old_firmware_stops_at_status(self):
        wire = Display()
        wire.ask = lambda command: dict(Display.ask(wire, command), firmware=10)
        with self.assertRaisesRegex(ValueError, r"0\.13\.2"):
            usb_sketch.control(wire, "status", {})
        self.assertEqual(wire.sent, ["ORBIT STATE"])
