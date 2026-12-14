#!/usr/bin/env python3
"""Orbit's local editor and authenticated, LAN-only display endpoint."""

import argparse
import base64
import hmac
import html
import ipaddress
import json
import math
import os
from pathlib import Path
import re
import secrets
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit, parse_qs, unquote

if getattr(sys, "frozen", False):
    ROOT = Path(sys.executable).resolve().parents[2] / "bridge"
else:
    ROOT = Path(__file__).resolve().parent
    sys.path.insert(0, str(ROOT))
from orbit_studio import Studio
from orbit_canvas import Canvas

# Empty legacy wire slots keep older paired displays compatible. No account readers.
EMPTY_SLOTS = [
    dict(name=label, remaining=-1, age=-1, reset_in=-1, state="unavailable", reset="", window="")
    for label in ("Codex", "Claude")
]


def page(name):
    template = (ROOT / name).read_text()
    brand = base64.b64encode((ROOT / "planet.png").read_bytes()).decode()
    chrome = (ROOT / "chrome.html").read_text().replace("__PLANET__", brand)
    return template.replace("__CHROME__", chrome)


def style():
    css = (ROOT / "orbit-style.css").read_text()
    font = (ROOT / "SpaceGrotesk.ttf").read_bytes()
    return css.replace("__ORBIT_FONT__", base64.b64encode(font).decode())


def pairing_key(path):
    if path.exists():
        value = path.read_text().strip()
        if len(value) != 64 or any(c not in "0123456789abcdef" for c in value):
            raise ValueError("Invalid pairing key file")
        return value
    value = secrets.token_hex(32)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(value)
    return value


class PairingSession:
    """Short-lived, one-use code; the long-lived device credential stays private."""

    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.lock = threading.Lock()
        self.code = None
        self.expires = 0
        self.attempts = 0
        self.state = "idle"

    def _status(self):
        remaining = max(0, math.ceil(self.expires - self.clock()))
        if self.state == "ready" and not remaining:
            self.code = None
            self.state = "expired"
        return {
            "state": self.state,
            "code": self.code if self.state == "ready" else None,
            "expires_in": remaining if self.state == "ready" else 0,
        }

    def status(self):
        with self.lock:
            return self._status()

    def issue(self):
        with self.lock:
            self.code = f"{secrets.randbelow(1_000_000):06d}"
            self.expires = self.clock() + 300
            self.attempts = 0
            self.state = "ready"
            return self._status()

    def redeem(self, code):
        with self.lock:
            self._status()
            if self.state != "ready":
                return False
            self.attempts += 1
            valid = (
                isinstance(code, str)
                and re.fullmatch(r"[0-9]{6}", code)
                and hmac.compare_digest(code, self.code)
            )
            if valid:
                self.code = None
                self.state = "paired"
                return True
            if self.attempts >= 10:
                self.code = None
                self.state = "locked"
            return False


def allow_pairing_post(client, host, path, origin, marker, lan_ip, port):
    hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
    if lan_ip:
        hosts.add(f"{lan_ip}:{port}")
    if not lan_ip or host not in hosts:
        return False
    if path == "/pair":
        # Firmware sends JSON directly. Browser origins are never accepted here.
        return not origin
    return (
        path == "/pairing/code"
        and ipaddress.ip_address(client).is_loopback
        and marker == "1"
        and (not origin or origin == "http://" + host)
    )


def home_device_key(token, mac):
    return hmac.digest(
        bytes.fromhex(token), ("Orbit home display v1|" + mac).encode("ascii"), "sha256"
    ).hex()


def allow_request(client, host, path, authorization, lan_ip, port, token, device_id=""):
    # Host validation prevents unrelated web origins from using DNS rebinding.
    hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
    if lan_ip:
        hosts.add(f"{lan_ip}:{port}")
    if host not in hosts:
        return False
    if ipaddress.ip_address(client).is_loopback:
        return path in (
            "/",
            "/setup",
            "/health",
            "/pairing/status",
            "/modes",
            "/sketches",
            "/sketch-worker.js",
            "/gifs",
            "/canvas",
            "/canvas/status",
            "/canvas/frame",
            "/studio/status",
            "/studio/frame",
            "/studio/thumbnails",
            "/firmware/status",
            "/firmware.js",
        ) or bool(re.fullmatch(r"/asset/[a-f0-9]{32}", path))
    if not token or not (path == "/device" or re.fullmatch(r"/asset/[a-f0-9]{32}", path)):
        return False
    if authorization.isascii() and hmac.compare_digest(authorization, "Bearer " + token):
        return True
    return bool(
        re.fullmatch(r"round-[a-f0-9]{12}", device_id)
        and re.fullmatch(r"[a-f0-9]{64}", token)
        and authorization.isascii()
        and hmac.compare_digest(authorization, "Bearer " + home_device_key(token, device_id[6:]))
    )


def setup_page(lan_ip, port):
    address = f"http://{lan_ip}:{port}" if lan_ip else "Wi-Fi bridge not started"
    template = page("setup.html")
    return (
        template.replace("__ORBIT_STYLE__", style())
        .replace("__MAC_ADDRESS__", html.escape(address))
        .replace("__STUDIO_STYLE__", (ROOT / "studio.css").read_text())
    )


def make_handler(args):
    args.support.mkdir(mode=0o700, parents=True, exist_ok=True)
    token = pairing_key(args.support / "pairing-key") if args.lan_ip else None
    pairing = PairingSession()
    studio = Studio(args.support, ROOT)
    canvas = Canvas(args.support, studio)
    studio.canvas = canvas
    sketch_data = {}
    last_display = [None]
    display_lock = threading.Lock()

    class Handler(BaseHTTPRequestHandler):
        def json_reply(self, status, value):
            body = json.dumps(value).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def raw_reply(self, status, body, content_type, *, sketch=False, worker=False, install=None):
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("X-Frame-Options", "DENY")
            if install:
                self.send_header("X-Orbit-Install", install)
            if sketch:
                self.send_header("X-Orbit-Sketch", "1")
            if worker:
                self.send_header("Content-Security-Policy",
                                 "default-src 'none'; script-src 'unsafe-eval'; connect-src 'none'; worker-src 'none'")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def studio_post(self):
            host = self.headers.get("Host", "")
            origin = self.headers.get("Origin", "")
            if (
                not ipaddress.ip_address(self.client_address[0]).is_loopback
                or host not in {f"127.0.0.1:{args.port}", f"localhost:{args.port}"}
                or self.headers.get("X-Orbit-Studio") != "1"
                or (origin and origin != "http://" + host)
            ):
                self.json_reply(403, {"error": "Open this control in Orbit Studio"})
                return
            try:
                frame = self.path == "/studio/sketch/frame"
                install = self.path in ("/studio/sketch/install", "/studio/usb/install")
                is_upload = self.path == "/studio/import" or frame
                length = int(self.headers.get("Content-Length", "0"))
                expected = "application/octet-stream" if is_upload else "application/json"
                if (
                    not 0 < length <= (192*192*2 if frame else 64 * 1024 * 1024 if is_upload else 100000 if install else 2048)
                    or self.headers.get("Transfer-Encoding")
                    or self.headers.get_content_type() != expected
                ):
                    raise ValueError(
                        "Choose a clip up to 64 MB" if is_upload else "Invalid settings request"
                    )
                self.connection.settimeout(15 if is_upload else 3)
                raw = self.rfile.read(length)
                if len(raw) != length:
                    raise ValueError("The upload was interrupted. Try again.")
                value = None if is_upload else json.loads(raw)
                if not is_upload and not isinstance(value, dict):
                    raise ValueError("Invalid settings request")
                destination = None if is_upload else value.pop("destination", None)
                preview_source = None if is_upload else value.pop("previewSource", None)
                if self.path == "/studio/config":
                    editing_asset = value.pop("editingAsset", None)
                    result = studio.apply(value, destination, preview_source, editing_asset)
                elif self.path in ("/studio/usb/status", "/studio/usb/setup", "/studio/usb/install"):
                    result = studio.usb_sketch(self.path.rsplit("/", 1)[1], value)
                elif install:
                    result = studio.install_sketch(value.get("source"), destination, preview_source)
                elif self.path == "/studio/sketch/start":
                    result = studio.start_sketch(destination, preview_source)
                elif frame or self.path == "/studio/sketch/stop":
                    result = studio.video.push_sketch(self.headers.get("X-Orbit-Sketch",""), raw if frame else None)
                elif self.path == "/studio/sketch/data":
                    if not isinstance(value.get("data"), dict):
                        raise ValueError("Provide a JSON object under data.")
                    sketch_data["current"] = value["data"]
                    result = {"updated": True}
                elif self.path == "/studio/sketch/read":
                    result = {"data": sketch_data.get("current", {})}
                elif self.path == "/studio/pulse":
                    result = studio.pulse(destination, preview_source)
                elif self.path == "/studio/target":
                    result = studio.select(value.get("target"), destination, preview_source)
                elif self.path == "/studio/stream":
                    result = studio.stream(value, destination, preview_source)
                elif self.path == "/studio/send":
                    result = studio.send(destination, preview_source)
                elif self.path == "/studio/live":
                    result = studio.set_live(value.get("enabled"), destination, preview_source)
                elif self.path == "/studio/import":
                    result = studio.import_media(
                        raw, unquote(self.headers.get("X-Orbit-Filename", "Untitled clip"))
                    )
                elif self.path == "/studio/edit-gif":
                    result = studio.edit_gif(value, destination, preview_source)
                elif self.path == "/studio/canvas/scan":
                    result = canvas.scan()
                elif self.path == "/studio/canvas/assign":
                    result = canvas.assign(value)
                elif self.path == "/studio/canvas/remove":
                    result = canvas.remove(value)
                elif self.path == "/studio/canvas/apply":
                    with studio.lock:
                        result = canvas.apply(value)
                        if result["mode"]:
                            studio.resume_canvas()
                elif self.path == "/studio/canvas/align":
                    result = canvas.align(value)
                elif self.path == "/studio/canvas/share-wifi":
                    result = canvas.share_wifi(value)
                elif self.path == "/studio/canvas/pair-mode":
                    with studio.lock:
                        result = canvas.pairing_mode(value.get("enabled"))
                        if result["mode"]:
                            studio.resume_canvas()
                elif self.path == "/studio/canvas/swap":
                    result = canvas.swap(value)
                elif self.path == "/firmware/update":
                    result = studio.update_firmware(value)
                else:
                    raise ValueError("Unknown Orbit control")
                self.json_reply(200, result)
            except (ValueError, OSError, TypeError) as error:
                self.json_reply(
                    400,
                    {
                        "error": str(error)
                        if isinstance(error, ValueError)
                        else "Orbit couldn’t save this change. Try again."
                    },
                )

        def do_POST(self):
            if self.path.startswith("/studio/") or self.path == "/firmware/update":
                self.studio_post()
                return
            if not allow_pairing_post(
                self.client_address[0],
                self.headers.get("Host", ""),
                self.path,
                self.headers.get("Origin", ""),
                self.headers.get("X-Orbit-Pairing", ""),
                args.lan_ip,
                args.port,
            ):
                self.json_reply(403, {"error": "Pairing unavailable"})
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if (
                    not 0 < length <= 512
                    or self.headers.get("Transfer-Encoding")
                    or self.headers.get_content_type() != "application/json"
                ):
                    raise ValueError()
                self.connection.settimeout(3)
                payload = json.loads(self.rfile.read(length))
                if not isinstance(payload, dict):
                    raise ValueError()
            except (ValueError, OSError):
                self.json_reply(400, {"error": "Invalid pairing request"})
                return
            if self.path == "/pair" and ipaddress.ip_address(self.client_address[0]).is_loopback:
                self.json_reply(403, {"error": "Pair from your display."})
                return
            if self.path == "/pairing/code":
                self.json_reply(200, pairing.issue())
            elif "ticket" in payload:
                mac = payload.get("device")
                if (
                    canvas.redeem_home(mac, payload["ticket"])
                    and not ipaddress.ip_address(self.client_address[0]).is_loopback
                ):
                    self.json_reply(200, {"schema": 1, "key": home_device_key(token, mac)})
                else:
                    self.json_reply(403, {"error": "Wi-Fi enrollment expired."})
            elif pairing.redeem(payload.get("code")):
                self.json_reply(200, {"schema": 1, "key": token})
            else:
                self.json_reply(
                    403,
                    {
                        "error": "Code incorrect, expired, or already used. Create a new code in Orbit."
                    },
                )

        def do_GET(self):
            target = urlsplit(self.path)
            self.path = target.path
            if not allow_request(
                self.client_address[0],
                self.headers.get("Host", ""),
                self.path,
                self.headers.get("Authorization", ""),
                args.lan_ip,
                args.port,
                token,
                self.headers.get("X-Round-Device", ""),
            ):
                self.send_error(403)
                return
            try:
                if self.path == "/canvas/status":
                    self.json_reply(200, canvas.status())
                    return
                if self.path == "/canvas/frame":
                    self.raw_reply(
                        200, canvas.frame(parse_qs(target.query)), "application/octet-stream"
                    )
                    return
                if self.path == "/canvas":
                    template = page("canvas.html").replace("__STYLE__", style())
                    template = template.replace(
                        "__ART_PLATES__",
                        base64.b64encode((ROOT / "canvas-works.webp").read_bytes()).decode("ascii"),
                    )
                    script = (
                        (ROOT / "draw-frame.js").read_text()
                        + "\n"
                        + (ROOT / "canvas.js").read_text()
                    )
                    self.raw_reply(
                        200,
                        template.replace("__SCRIPT__", script).encode(),
                        "text/html; charset=utf-8",
                    )
                    return
                if self.path == "/studio/status":
                    self.json_reply(200, studio.status())
                    return
                if self.path == "/studio/thumbnails":
                    self.raw_reply(200, studio.thumbnails(), "application/octet-stream")
                    return
                if self.path == "/studio/frame":
                    self.raw_reply(
                        200, studio.frame(parse_qs(target.query)), "application/octet-stream"
                    )
                    return
                if self.path == "/firmware/status":
                    self.json_reply(200, studio.firmware_status())
                    return
                if self.path == "/firmware.js":
                    self.raw_reply(
                        200, (ROOT / "firmware.js").read_bytes(), "text/javascript; charset=utf-8"
                    )
                    return
                if self.path.startswith("/asset/"):
                    identifier = self.path.rsplit("/", 1)[1]
                    compact = self.headers.get("X-Orbit-GIF") == "blocks-v1"
                    self.raw_reply(
                        200,
                        studio.packed_asset(identifier) if compact else studio.asset(identifier),
                        "application/octet-stream",
                    )
                    return
                if self.path == "/sketch-worker.js":
                    self.raw_reply(200, (ROOT / "device-api.js").read_bytes() + b"\n" + (ROOT / "sketch-worker.js").read_bytes(),
                                   "application/javascript; charset=utf-8", worker=True)
                    return
                if self.path == "/sketches":
                    html = page("sketches.html").replace("__ORBIT_STYLE__", style())
                    catalog = ROOT / "gallery.json"
                    if catalog.exists():
                        entries = catalog.read_text(encoding="utf-8")
                    else:
                        sys.path.insert(0, str(ROOT.parent))
                        from gallery_bundle import bundle
                        entries = bundle()
                    html = html.replace("__SKETCH_JS__", (ROOT / "sketches.js").read_text())
                    html = html.replace("__GALLERY__", entries)
                    self.raw_reply(200, html.encode(), "text/html; charset=utf-8")
                    return
                if self.path in ("/modes", "/gifs"):
                    template = (
                        page("studio.html").replace("__ORBIT_STYLE__", style())
                    )
                    script = (
                        (ROOT / "draw-frame.js").read_text()
                        + "\n"
                        + (ROOT / "studio.js").read_text()
                    )
                    template = template.replace(
                        "__STUDIO_STYLE__", (ROOT / "studio.css").read_text()
                    ).replace("__STUDIO_JS__", script)
                    self.raw_reply(
                        200,
                        template.replace("__STUDIO_PAGE__", self.path[1:]).encode(),
                        "text/html; charset=utf-8",
                    )
                    return
            except (OSError, ValueError) as error:
                self.json_reply(400, {"error": str(error)})
                return
            if self.path == "/pairing/status":
                self.json_reply(200, {**pairing.status(), "enabled": bool(token)})
                return
            if self.path == "/health":
                self.json_reply(
                    200,
                    {
                        "app": "Orbit Studio",
                        "bridge": "running",
                        "wifi": bool(token),
                        "lastDisplay": last_display[0],
                    },
                )
                return
            elif self.path == "/setup":
                body = setup_page(args.lan_ip, args.port).encode()
            elif self.path == "/device":
                try:
                    version = int(self.headers.get("X-Orbit-Firmware", "1"))
                except ValueError:
                    version = 1
                version = version if 1 <= version <= 100 else 1
                device = self.headers.get("X-Round-Device", "")
                identified = (
                    re.fullmatch(r"round-[0-9a-f]{12}", device)
                    and not ipaddress.ip_address(self.client_address[0]).is_loopback
                )
                try:
                    controls = studio.device_settings(version, device[6:] if identified else None)
                except (ValueError, OSError):
                    self.json_reply(503, {"error": "Orbit could not prepare the selected GIF."})
                    return
                payload = {"schema": 1, "providers": EMPTY_SLOTS, "controls": controls}
                if identified:
                    shown = re.fullmatch(
                        r"(1[0-3]|[0-9]),([0-9]{1,10}),([a-f0-9]{32}|),([0-9]{1,10})",
                        self.headers.get("X-Orbit-Presented", ""),
                    )
                    presented = None
                    if version >= 8 and shown:
                        presented = dict(
                            face=int(shown[1]),
                            revision=int(shown[2]),
                            asset=shown[3],
                            frames=int(shown[4]),
                        )
                    update = canvas.report(
                        device,
                        version,
                        self.headers.get("X-Orbit-Canvas", ""),
                        self.headers.get("X-Orbit-Motion", ""),
                        self.headers.get("X-Orbit-Art", ""),
                        self.headers.get("X-Orbit-Alignment", ""),
                        presented,
                    )
                    if update is not None:
                        payload["canvas"] = update
                    route = "peer" if self.headers.get("X-Orbit-Delivery") == "peer" else "wifi"
                    own_key = bool(
                        token
                        and hmac.compare_digest(
                            self.headers.get("Authorization", ""),
                            "Bearer " + home_device_key(token, device[6:]),
                        )
                    )
                    grant = canvas.network_report(
                        device[6:], version, route, self.headers.get("X-Orbit-Invite", ""), own_key
                    )
                    if grant:
                        payload["homeOffer"] = grant
                    with display_lock:
                        last_display[0] = time.time()
                    try:
                        revision = int(self.headers.get("X-Orbit-Revision", "0"))
                        asset = self.headers.get("X-Orbit-Asset", "")
                        load = re.fullmatch(
                            r"([a-f0-9]{32}),(wifi|cache),([0-9]{1,7}),([0-9]{1,8}),(0|1)",
                            self.headers.get("X-Orbit-GIF-Load", ""),
                        )
                        gif_load = None
                        if load and load[1] == asset:
                            gif_load = dict(
                                source=load[2],
                                elapsedMs=int(load[3]),
                                wireBytes=int(load[4]),
                                cached=load[5] == "1",
                            )
                        panel = {
                            "connection": "peer"
                            if self.headers.get("X-Orbit-Delivery") == "peer"
                            else "wifi"
                        }
                        count = self.headers.get("X-Orbit-Panel-Frames", "")
                        speed = self.headers.get("X-Orbit-GIF-Rate", "")
                        driver = self.headers.get("X-Orbit-Panel", "")
                        if (
                            re.fullmatch(r"[0-9]{1,10}", count)
                            and re.fullmatch(r"[0-9]{1,3}", speed)
                            and driver in ("SH8601", "CO5300")
                        ):
                            panel.update(
                                panelFrames=int(count), gifSpeed=int(speed), panelDriver=driver
                            )
                        if presented:
                            panel["presented"] = presented
                        standalone = self.headers.get("X-Orbit-Standalone", "")
                        if (version >= 12 and route == "wifi" and
                                re.fullmatch(r"idle|(?:confirm|testing|running|failed|expired|storage),[a-f0-9]{64}", standalone)):
                            panel["standalone"] = standalone
                        studio.observe(
                            version,
                            revision,
                            asset if re.fullmatch(r"[a-f0-9]{32}", asset) else "",
                            gif_load,
                            panel,
                            device[6:],
                        )
                        if "standalone" in panel:
                            offer = studio.sketch_offer(device[6:], standalone)
                            if offer:
                                digest, source = offer
                                self.raw_reply(200, source, "application/octet-stream", install=digest)
                                return
                        if (
                            version >= 10
                            and route == "wifi"
                            and self.headers.get("X-Orbit-Stream") == "rgb565le-192"
                        ):
                            gesture = self.headers.get("X-Orbit-Input", "") if version >= 11 else ""
                            pixels = studio.video.read_sketch(device[6:], gesture)
                            if pixels:
                                self.raw_reply(200, pixels, "application/octet-stream", sketch=True)
                                return
                            pixels = studio.video.read(device[6:])
                            if pixels:
                                self.raw_reply(200, pixels, "application/octet-stream")
                                return
                    except ValueError:
                        pass
                body = json.dumps(payload).encode()
            else:
                body = setup_page(args.lan_ip, args.port).encode()
            self.send_response(200)
            self.send_header(
                "Content-Type",
                "application/json"
                if self.path in ("/device", "/health")
                else "text/html; charset=utf-8",
            )
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    Handler.stop_stream = staticmethod(studio.video.stop)
    return Handler


def serve(args):
    os.umask(0o077)
    Handler = make_handler(args)
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    if args.lan_ip:
        lan_server = ThreadingHTTPServer((args.lan_ip, args.port), Handler)
        threading.Thread(target=lan_server.serve_forever, daemon=True).start()
        print(f"Paired-display endpoint: http://{args.lan_ip}:{args.port}/device", flush=True)
    print(f"Orbit Studio: http://127.0.0.1:{args.port}", flush=True)
    if getattr(args, "follow_parent", False):
        def watch_parent():
            # The Windows launcher owns the only write end of this pipe.
            sys.stdin.buffer.read()
            Handler.stop_stream()
            server.shutdown()

        threading.Thread(target=watch_parent, daemon=True).start()
    server.serve_forever()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--support", type=Path, required=True)
    parser.add_argument("--port", type=int, default=18766)
    parser.add_argument("--lan-ip")
    parser.add_argument("--follow-parent", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.lan_ip:
        ip = ipaddress.ip_address(args.lan_ip)
        if not any(
            ip in ipaddress.ip_network(cidr)
            for cidr in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")
        ):
            parser.error("Choose a local IPv4 address.")
    serve(args)


if __name__ == "__main__":
    main()
