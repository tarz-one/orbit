"""Orbit assigns two USB displays to one private, direct radio link."""

import ctypes
import hmac
import json
import os
from pathlib import Path
import re
import secrets
import threading
import time
from orbit_studio import PORT, atomic, port_present
from media import WINDOWS

if WINDOWS:
    import serial
    WireError = serial.SerialException
else:
    import select
    import termios
    import tty
    WireError = termios.error

SIDES = ("left", "right")
MAC = re.compile(r"[0-9a-f]{12}")
ALIGN_LIMITS = {"a": (-1800, 1800), "b": (-1800, 1800), "shift": (-260, 260), "gap": (0, 255)}


class Wire:
    def __init__(self, port):
        if not isinstance(port, str) or not PORT.fullmatch(port):
            raise ValueError("Choose an Orbit USB display.")
        self.port = port

    def __enter__(self):
        if WINDOWS:
            if not port_present(self.port):
                raise ValueError("Reconnect the Orbit USB display.")
            self.usb = serial.Serial(self.port, 115200, timeout=0.12, write_timeout=1)
            return self
        self.fd = os.open(self.port, os.O_RDWR | os.O_NONBLOCK | os.O_NOCTTY)
        try:
            self.original = termios.tcgetattr(self.fd)
            tty.setraw(self.fd)
            attrs = termios.tcgetattr(self.fd)
            attrs[4] = attrs[5] = termios.B115200
            termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
            termios.tcflush(self.fd, termios.TCIFLUSH)
        except BaseException:
            os.close(self.fd)
            raise
        return self

    def __exit__(self, *args):
        if WINDOWS:
            self.usb.close()
            return
        try:
            termios.tcsetattr(self.fd, termios.TCSANOW, self.original)
        except (OSError, WireError):
            pass
        finally:
            os.close(self.fd)

    def ask(self, command):
        # A fresh CDC connection may miss its first line. Send gestures only once.
        data = (command + "\n").encode("ascii")
        deadline = time.monotonic() + 4.0
        send_at = 0
        gesture = command in ("ORBIT TAP", "ORBIT NEXT", "ORBIT PREV") or command.startswith(
            ("ORBIT TAP ", "ORBIT SWIPE ")
        )
        raw = bytearray()
        while time.monotonic() < deadline:
            now = time.monotonic()
            if now >= send_at:
                if WINDOWS:
                    self.usb.write(data)
                else:
                    os.write(self.fd, data)
                if gesture:
                    data = b"ORBIT STATE\n"
                send_at = now + 0.45
            if WINDOWS:
                raw.extend(self.usb.read(max(1, min(2048, self.usb.in_waiting))))
            elif select.select([self.fd], [], [], 0.12)[0]:
                try:
                    raw.extend(os.read(self.fd, 2048))
                except BlockingIOError:
                    continue
            else:
                continue
            while b"\n" in raw:
                row, _, rest = raw.partition(b"\n")
                raw = bytearray(rest)
                if row.startswith(b"ORBIT ERROR"):
                    raise ValueError("The display could not apply this setting.")
                start = row.rfind(b"ORBIT {")
                if start >= 0:
                    try:
                        result = json.loads(row[start + 6 :])
                    except ValueError:
                        continue
                    if isinstance(result, dict) and result.get("protocol") == 1 and MAC.fullmatch(str(result.get("mac", ""))):
                        return result
            if len(raw) > 4096:
                raw.clear()
        raise ValueError("Reconnect USB and install the shared-canvas firmware on this display.")


def read_flat_heading(port):
    if not port_present(port):
        return None
    try:
        with Wire(port) as wire:
            first = wire.ask("ORBIT STATE")
            if (
                first.get("side") not in (0, 1)
                or first.get("motion") not in (1, 2)
                or abs(first.get("az", 0)) < 90
            ):
                return None
            time.sleep(0.12)
            second = wire.ask("ORBIT STATE")
            delta = (second["angle"] - first["angle"] + 1800) % 3600 - 1800
            if first["mac"] == second["mac"] and abs(delta) < 8 and abs(second.get("az", 0)) >= 90:
                return (first["mac"], second["angle"])
    except (OSError, ValueError, KeyError, WireError):
        pass
    return None


def restore_flat_heading(port, reading):
    if not reading:
        return False
    mac, angle = reading
    deadline = time.monotonic() + 14
    while time.monotonic() < deadline:
        try:
            with Wire(port) as wire:
                record = wire.ask("ORBIT STATE")
                if (
                    record["mac"] != mac
                    or record.get("firmware", 0) < 7
                    or record.get("side") not in (0, 1)
                ):
                    return False
                if record.get("motion"):
                    if abs(record.get("az", 0)) < 90:
                        return False
                    reply = wire.ask("ORBIT HEADING %d" % angle)
                    return reply["mac"] == mac and reply.get("homeHeading") == angle
        except (OSError, ValueError, WireError):
            pass
        time.sleep(0.25)
    return False


class Canvas:
    def __init__(self, support, studio):
        self.path = Path(support) / "canvas.json"
        self.studio = studio
        self.lock = threading.RLock()
        self.usb_lock = studio.usb_lock
        self.devices = {}
        self.usb = {}
        self.guide = None
        self.home_grant = None
        self.home_challenge = None
        self.share_state = "idle"
        self.pair = {
            "left": None,
            "right": None,
            "mode": 0,
            "gap": 32,
            "swapped": False,
            "work": 0,
            "tuning": 50,
            "artRevision": 0,
            "alignment": {"a": 0, "b": 0, "shift": 0, "id": 0},
        }
        if self.path.is_file():
            with self.path.open() as f:
                self.pair.update(json.load(f))

    def _observe_layout(self, state):
        if (
            state.get("mac") != self.pair["left"]
            or state.get("side") != 0
            or not state.get("layout")
        ):
            return
        pending = self.pair.get("order")
        if pending and pending["layoutId"] != state["layoutId"]:
            return
        current = bool(state["swapped"])
        if pending or current != self.pair["swapped"]:
            self.pair.pop("order", None)
            self.pair["swapped"] = current
            atomic(self.path, self.pair)

    def _observe_art(self, state):
        if (
            state.get("mac") != self.pair["left"]
            or state.get("side") != 0
            or state.get("artRevision") != self.pair["artRevision"]
            or (state.get("fresh") and state.get("peerWork", -1) < 0)
        ):
            return
        # An acknowledged revision lets an on-device swipe become the new selection.
        if (state["work"], state["tuning"]) != (self.pair["work"], self.pair["tuning"]):
            self.pair.update(work=state["work"], tuning=state["tuning"])
            atomic(self.path, self.pair)

    def _guide_values(self):
        if self.guide and time.monotonic() >= self.guide["until"]:
            self.guide = None
        values = {**self.pair["alignment"], "gap": self.pair["gap"], "guide": 0}
        if self.guide:
            values.update(self.guide["values"], guide=1)
        return values

    def report(self, device, version, header, motion="", art="", alignment="", presented=None):
        if not device.startswith("round-") or not MAC.fullmatch(device[6:]):
            return None
        mac = device[6:]
        fields = header.split(",") if header else []
        with self.lock:
            state = {"mac": mac, "version": version, "at": time.time(), "side": -1}
            if presented:
                state["face"] = presented["face"]
            if len(fields) in (10, 14) and MAC.fullmatch(fields[7]):
                try:
                    side, fresh, near, joined, rssi, received, launches, mode, gap = map(
                        int, fields[:7] + fields[8:10]
                    )
                    if (
                        side in (-1, 0, 1)
                        and all(v in (0, 1) for v in (fresh, near, joined))
                        and -127 <= rssi <= 0
                        and mode in (0, 1, 2)
                        and 0 <= gap <= (255 if version >= 7 else 140)
                    ):
                        state.update(
                            side=side,
                            fresh=fresh,
                            near=near,
                            joined=joined,
                            rssi=rssi,
                            received=received,
                            launches=launches,
                            peer=fields[7],
                            mode=mode,
                            gap=gap,
                        )
                        if len(fields) == 14:
                            swapped, ack, capable, peer_swapped = map(int, fields[10:])
                            if (
                                all(v in (0, 1) for v in (swapped, capable, peer_swapped))
                                and 0 <= ack <= 2147483647
                            ):
                                state.update(
                                    layout=1,
                                    swapped=bool(swapped),
                                    layoutId=ack,
                                    peerLayout=bool(capable),
                                    peerSwapped=bool(peer_swapped),
                                )
                                self._observe_layout(state)
                except ValueError:
                    pass
            if state["side"] in (0, 1) and motion:
                try:
                    source, angle, peer_source, peer_angle = map(int, motion.split(","))
                    if (
                        0 <= source <= 3
                        and 0 <= peer_source <= 3
                        and abs(angle) <= 1800
                        and abs(peer_angle) <= 1800
                    ):
                        state["motion"] = {"source": source, "degrees": angle / 10}
                        if state["fresh"] and peer_source:
                            state["peerMotion"] = {
                                "source": peer_source,
                                "degrees": peer_angle / 10,
                            }
                except ValueError:
                    pass
            if version >= 6 and state["side"] in (0, 1) and art:
                try:
                    work, tuning, revision, peer_work, peer_tuning = map(int, art.split(","))
                    valid_peer = (peer_work, peer_tuning) == (-1, -1) or (
                        0 <= peer_work < 4 and 0 <= peer_tuning <= 100
                    )
                    if (
                        0 <= work < 4
                        and 0 <= tuning <= 100
                        and 0 <= revision <= 2147483647
                        and valid_peer
                    ):
                        state.update(
                            work=work,
                            tuning=tuning,
                            artRevision=revision,
                            peerWork=peer_work,
                            peerTuning=peer_tuning,
                        )
                        self._observe_art(state)
                except ValueError:
                    pass
            if version >= 7 and state["side"] in (0, 1) and alignment:
                try:
                    capable, visible, peer_visible, matched, a, b, h, g, identifier, clock_error = (
                        map(int, alignment.split(","))
                    )
                    values = dict(a=a, b=b, shift=h, gap=g)
                    if (
                        all(i in (0, 1) for i in (capable, visible, peer_visible, matched))
                        and all(lo <= values[k] <= hi for k, (lo, hi) in ALIGN_LIMITS.items())
                        and 0 <= identifier <= 2147483647
                        and -9200 <= clock_error <= 9200
                    ):
                        state.update(
                            peerAlignment=bool(capable),
                            guide=bool(visible),
                            peerGuide=bool(peer_visible),
                            peerAligned=bool(matched),
                            alignment={**values, "id": identifier},
                            clockError=clock_error,
                        )
                except ValueError:
                    pass
            self.devices[mac] = state
            self.devices = {
                k: v
                for k, v in self.devices.items()
                if time.time() - v["at"] < 180 or k in (self.pair["left"], self.pair["right"])
            }
            if self.pair["left"] == mac and state["side"] == 0:
                settings = {k: self.pair[k] for k in ("mode", "gap")}
                if version < 7 or (state.get("fresh") and not state.get("peerAlignment")):
                    settings["gap"] = min(140, settings["gap"])
                if "alignment" in state:
                    settings["alignment"] = self._guide_values()
                if state.get("layout") and self.pair.get("order"):
                    settings.update(self.pair["order"])
                if "artRevision" in state:
                    settings.update({k: self.pair[k] for k in ("work", "tuning", "artRevision")})
                return settings
            return None

    def enrolled(self):
        with self.lock:
            return self.pair["left"], self.pair["right"], self.pair["swapped"]

    def _home_status(self):
        if self.home_grant and time.monotonic() >= self.home_grant["until"]:
            self.home_grant = None
            self.share_state = "expired"
        peer = self.devices.get(self.pair["right"], {})
        fresh = time.time() - peer.get("at", 0) < 10
        if fresh and peer.get("connection") == "wifi":
            return "independent"
        if self.home_grant:
            return "connecting"
        if self.share_state == "expired":
            return "expired"
        if self.home_challenge and time.monotonic() - self.home_challenge[1] < 8 and fresh:
            return "ready"
        return "waiting"

    def network_report(self, mac, version, route, challenge, device_key):
        with self.lock:
            if mac in self.devices:
                self.devices[mac]["connection"] = route
            self._home_status()
            if mac != self.pair["right"]:
                return None
            if route == "wifi":
                self.home_challenge = None
                if device_key:
                    self.home_grant = None
                    self.share_state = "idle"
                return None
            if version < 9 or not re.fullmatch("[a-f0-9]{32}", challenge):
                return None
            self.home_challenge = (challenge, time.monotonic(), mac)
            g = self.home_grant
            if (
                not g
                or challenge != g["challenge"]
                or (self.pair["left"], mac) != (g["sender"], g["receiver"])
            ):
                return None
            g["offered"] = True
            return {"ticket": g["ticket"], "proof": g["proof"]}

    def share_wifi(self, body):
        with self.lock:
            status = self._home_status()
            sender, receiver = self.pair["left"], self.pair["right"]
            lead = self.devices.get(sender, {})
            if (
                body.get("confirm") != "share-home-wifi-once"
                or not sender
                or not receiver
                or (body.get("from"), body.get("to")) != (sender, receiver)
            ):
                raise ValueError("Choose the two displays for this Wi-Fi transfer.")
            if status in ("connecting", "independent"):
                return {"state": status}
            if (
                lead.get("version", 0) < 9
                or lead.get("connection") != "wifi"
                or not lead.get("fresh")
                or lead.get("peer") != receiver
                or time.time() - lead.get("at", 0) > 8
                or not self.home_challenge
                or self.home_challenge[2] != receiver
                or time.monotonic() - self.home_challenge[1] > 8
            ):
                raise ValueError("Keep both displays nearby with the independent Wi-Fi update.")
            challenge = self.home_challenge[0]
            ticket = secrets.token_hex(16)
            signing = hmac.digest(
                bytes.fromhex(self.pair["key"]), b"Orbit WiFi sharing v1", "sha256"
            )
            message = "|".join((sender, receiver, challenge, ticket)).encode("ascii")
            self.home_grant = dict(
                sender=sender,
                receiver=receiver,
                challenge=challenge,
                ticket=ticket,
                proof=hmac.digest(signing, message, "sha256").hex(),
                until=time.monotonic() + 90,
                offered=False,
            )
            self.share_state = "connecting"
            return {"state": "connecting"}

    def redeem_home(self, device, ticket):
        with self.lock:
            self._home_status()
            g = self.home_grant
            return bool(
                g
                and g["offered"]
                and (self.pair["left"], self.pair["right"]) == (g["sender"], g["receiver"])
                and device == g["receiver"]
                and isinstance(ticket, str)
                and re.fullmatch("[a-f0-9]{32}", ticket)
                and hmac.compare_digest(g["ticket"], ticket)
            )

    def pairing_mode(self, enabled):
        if type(enabled) != bool:
            raise ValueError("Choose independent displays or shared artwork.")
        with self.lock:
            mode = self.pair["mode"] or self.pair.get("joinRange", 1)
            current = {k: self.pair[k] for k in ("gap", "work", "tuning")}
        return self.apply({**current, "mode": mode if enabled else 0})

    def status(self):
        with self.lock:
            ports = [{k: v for k, v in item.items() if k != "at"} for item in self.usb.values()]
            return {
                **{
                    k: self.pair[k]
                    for k in (
                        "left",
                        "right",
                        "mode",
                        "gap",
                        "swapped",
                        "work",
                        "tuning",
                        "artRevision",
                    )
                },
                "alignment": self._guide_values(),
                "homeWifi": self._home_status(),
                "pendingSwap": (self.pair.get("order") or {}).get("swapped"),
                "devices": [v.copy() for v in self.devices.values() if time.time() - v["at"] < 12],
                "usb": ports,
            }

    def scan(self):
        with self.usb_lock:
            found = {}
            for port in self.studio.ports():
                path = port["port"]
                try:
                    with Wire(path) as wire:
                        record = wire.ask("ORBIT STATE")
                except (OSError, ValueError):
                    record = {"side": -1, "mac": None}
                found[path] = {**record, "port": path, "at": time.time()}
            with self.lock:
                self.usb = found
                for board in found.values():
                    self._observe_layout(board)
                    self._observe_art(board)
        return self.status()

    def assign(self, body):
        side = body.get("side")
        port = body.get("port")
        expected = body.get("mac")
        if side not in SIDES or not isinstance(expected, str) or not MAC.fullmatch(expected):
            raise ValueError("Find the updated USB display and choose its side.")
        with self.usb_lock, Wire(port) as wire:
            board = wire.ask("ORBIT STATE")
            if board["mac"] != expected:
                raise ValueError("The USB display changed. Find it again.")
            with self.lock:
                other = SIDES[1 - SIDES.index(side)]
                if self.pair[other] == expected or self.pair[side] not in (None, expected):
                    raise ValueError("Remove the current assignment before changing sides.")
                if "key" not in self.pair:
                    self.pair["key"] = secrets.token_hex(16)
                # Save the identity before the board writes it. A cable interruption
                # can then be retried with exactly the same link key.
                self.pair[side] = expected
                atomic(self.path, self.pair)
                gap = min(self.pair["gap"], 255 if board.get("firmware", 0) >= 7 else 140)
                command = "ORBIT JOIN %d %s %d %d" % (
                    SIDES.index(side),
                    self.pair["key"],
                    self.pair["mode"],
                    gap,
                )
            result = wire.ask(command)
            if result["mac"] != expected or result["side"] != SIDES.index(side):
                raise ValueError("The board did not confirm its side. Try assigning it again.")
            with self.lock:
                if (
                    side == "left"
                    and result.get("firmware", 0) >= 6
                    and result.get("artRevision") != self.pair["artRevision"]
                ):
                    result = wire.ask(
                        "ORBIT WORK {artRevision} {work} {tuning}".format(**self.pair)
                    )
                    if (
                        result.get("mac") != expected
                        or result.get("artRevision") != self.pair["artRevision"]
                    ):
                        raise ValueError("The display did not confirm the artwork. Send it again.")
                self.usb[port] = {**result, "port": port, "at": time.time()}
                self._observe_layout(result)
                self._observe_art(result)
        return self.status()

    def remove(self, body):
        port = body.get("port")
        mac = body.get("mac")
        with self.usb_lock, Wire(port) as wire:
            if wire.ask("ORBIT STATE")["mac"] != mac:
                raise ValueError("The USB display changed. Find it again.")
            result = wire.ask("ORBIT LEAVE")
            if result.get("side") != -1:
                raise ValueError("The board did not confirm removal.")
            with self.lock:
                for name in SIDES:
                    if self.pair[name] == mac:
                        self.pair[name] = None
                        self.pair["swapped"] = False
                        self.pair.pop("order", None)
                        mount = dict(self.pair["alignment"])
                        mount["a" if name == "left" else "b"] = 0
                        mount.update(shift=0, id=mount["id"] % 2147483647 + 1)
                        self.pair["alignment"] = mount
                        self.guide = None
                atomic(self.path, self.pair)
                self.usb[port] = {**result, "port": port, "at": time.time()}
        return self.status()

    def apply(self, body):
        mode, gap = body.get("mode"), body.get("gap")
        if type(mode) != int or mode not in (0, 1, 2) or type(gap) != int or not 0 <= gap <= 255:
            raise ValueError("Choose a supported canvas setting.")
        with self.lock:
            if not all(self.pair[s] for s in SIDES):
                raise ValueError("Assign both displays first.")
            left = self.pair["left"]
            usb = next((u.copy() for u in self.usb.values() if u.get("mac") == left), None)
            device = self.devices.get(left, {})
            online = time.time() - device.get("at", 0) < 8
            if (
                gap > 140
                and online
                and (
                    device.get("version", 0) < 7
                    or (device.get("fresh") and not device.get("peerAlignment"))
                )
            ):
                raise ValueError("Update both displays to set a gap above 140 pixels.")
            work, tuning = (
                body.get("work", self.pair["work"]),
                body.get("tuning", self.pair["tuning"]),
            )
            if (
                type(work) != int
                or not 0 <= work < 4
                or type(tuning) != int
                or not 0 <= tuning <= 100
            ):
                raise ValueError("Choose an artwork and a setting from 0 to 100.")
            if (work, tuning) != (self.pair["work"], self.pair["tuning"]):
                current = device if online else usb if usb and port_present(usb["port"]) else None
                if current and (
                    current.get("version", current.get("firmware", 0)) < 6
                    or (current.get("fresh") and current.get("peerWork", -1) < 0)
                ):
                    raise ValueError("Update both displays to use the artwork gallery.")
                self.pair.update(
                    work=work, tuning=tuning, artRevision=self.pair["artRevision"] % 2147483647 + 1
                )
            self.pair.update(mode=mode, gap=gap)
            if mode:
                self.pair["joinRange"] = mode
            atomic(self.path, self.pair)
        if usb and not online and port_present(usb["port"]):
            self.assign({"side": "left", "mac": left, "port": usb["port"]})
        return self.status()

    def align(self, body):
        action = body.get("action")
        with self.lock:
            saved = self._guide_values()
            lead = self.pair["left"]
            device = self.devices.get(lead, {})
            online = time.time() - device.get("at", 0) < 8
            usb = next(
                (
                    u
                    for u in self.usb.values()
                    if u.get("mac") == lead and port_present(u["port"])
                ),
                None,
            )
            board = device if online else usb or {}
            if action == "start":
                if (
                    not all(self.pair[k] for k in SIDES)
                    or not board.get("fresh")
                    or not board.get("peerAlignment")
                ):
                    raise ValueError("Connect both displays with the alignment update first.")
                if not self.guide:
                    self.guide = {
                        "session": secrets.token_hex(8),
                        "values": {k: saved[k] for k in ALIGN_LIMITS},
                    }
            elif action not in ("adjust", "keep", "save", "cancel"):
                raise ValueError("Unknown alignment action.")
            elif not self.guide or body.get("session") != self.guide["session"]:
                raise ValueError("The alignment session ended. Open the guides again.")
            if action in ("adjust", "save"):
                vals = {k: body.get(k, self.guide["values"][k]) for k in ALIGN_LIMITS}
                if any(
                    type(vals[k]) is not int or not lo <= vals[k] <= hi
                    for k, (lo, hi) in ALIGN_LIMITS.items()
                ):
                    raise ValueError("Choose a rotation, height and gap within the slider range.")
                self.guide["values"] = vals
            self.guide["until"] = time.monotonic() + 15
            session = self.guide["session"]
            if action == "save":
                vals = self.guide["values"]
                correction = {k: vals[k] for k in ("a", "b", "shift")}
                correction["id"] = self.pair["alignment"]["id"] % 2147483647 + 1
                updated = {**self.pair, "alignment": correction, "gap": vals["gap"]}
                atomic(self.path, updated)
                self.pair = updated
            if action in ("cancel", "save"):
                self.guide = None
            values = self._guide_values()
        if usb and not online:
            with self.usb_lock, Wire(usb["port"]) as wire:
                board = wire.ask("ORBIT STATE")
                if (
                    board.get("mac") != lead
                    or board.get("side") != 0
                    or board.get("firmware", 0) < 7
                ):
                    raise ValueError("The connected USB display changed.")
                board = wire.ask("ORBIT ALIGN {id} {a} {b} {shift} {gap} {guide}".format(**values))
                with self.lock:
                    self.usb[usb["port"]] = {**board, "port": usb["port"], "at": time.time()}
        return {"session": session if values["guide"] else None, "values": values}

    def swap(self, body):
        target = body.get("swapped")
        if type(target) != bool:
            raise ValueError("Choose a display order.")
        with self.lock:
            if not all(self.pair[s] for s in SIDES):
                raise ValueError("Assign both displays first.")
            if self._guide_values()["guide"]:
                raise ValueError("Finish alignment before swapping the displays.")
            left = self.pair["left"]
            device = self.devices.get(left, {})
            online = time.time() - device.get("at", 0) < 8
            usb = next((u.copy() for u in self.usb.values() if u.get("mac") == left), None)
            known = device if online else usb or {}
            if known and (
                not known.get("layout") or (known.get("fresh") and not known.get("peerLayout"))
            ):
                raise ValueError(
                    "Install the latest Orbit firmware on both displays to swap sides."
                )
            order = self.pair.get("order")
            if not order or order["swapped"] != target:
                if not order and self.pair["swapped"] == target:
                    return self.status()
                previous = (order or {}).get("layoutId", known.get("layoutId", 0))
                ident = (previous + secrets.randbelow(2147483646)) % 2147483647 + 1
                order = {"layoutId": ident, "swapped": target}
                self.pair["order"] = order
                atomic(self.path, self.pair)
        if usb and not online and port_present(usb["port"]):
            with self.usb_lock, Wire(usb["port"]) as wire:
                current = wire.ask("ORBIT STATE")
                if (
                    current.get("mac") == left
                    and current.get("side") == 0
                    and current.get("layout")
                ):
                    result = wire.ask("ORBIT LAYOUT %d %d" % (order["layoutId"], target))
                    with self.lock:
                        self.usb[usb["port"]] = {**result, "port": usb["port"], "at": time.time()}
                        self._observe_layout(result)
        return self.status()

    def frame(self, query):
        if not self.studio.lib or not hasattr(self.studio.lib, "orbit_canvas_frame"):
            raise ValueError("The shared canvas preview is unavailable.")

        def value(key, default):
            return int(query.get(key, [default])[0])

        phase, gap, near = value("phase", 0), value("gap", 32), value("near", 1)
        if not (0 <= phase < 4600 and 0 <= gap <= 255 and near in (0, 1)):
            raise ValueError("Invalid preview position.")
        work, tuning, clock = value("work", 0), value("tuning", 50), value("clock", 0)
        age, side, x, y = value("age", 3600), value("from", 0), value("x", 128), value("y", 128)
        if not (
            0 <= work < 4
            and 0 <= tuning <= 100
            and 0 <= clock < 18400
            and 0 <= age <= 3600
            and side in (0, 1)
            and 0 <= x <= 255
            and 0 <= y <= 255
        ):
            raise ValueError("Invalid artwork preview settings.")
        out = (ctypes.c_ubyte * (2 * (2 + 16 * 1024)))()
        if hasattr(self.studio.lib, "orbit_canvas_art_frame"):
            size = self.studio.lib.orbit_canvas_art_frame(
                phase, gap, near, work, tuning, clock, age, side, x, y, out, len(out)
            )
        elif work == 0:
            size = self.studio.lib.orbit_canvas_frame(phase, gap, near, out, len(out))
        else:
            raise ValueError("Rebuild Orbit to preview this artwork.")
        if not size:
            raise ValueError("The shared scene could not be drawn.")
        return bytes(out[:size])
