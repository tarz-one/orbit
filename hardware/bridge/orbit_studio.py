"""Orbit's local mode editor, exact C++ preview, GIF preparation, and USB updater."""

from collections import OrderedDict, deque
import ctypes
import hashlib
import json
import math
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess
import sys
import threading
import time
import zlib

import media
import usb_sketch
from board_profiles import DEFAULT, PROFILES, confirmed_profile

MODES = ["usage", "nucleus", "liquid", "sigil", "entity", "organism", "gravity", "gif"]
LIMITS = {
    "speed": (0.25, 2),
    "scale": (0.6, 1.2),
    "intensity": (0.25, 1.5),
    "ballSize": (0.7, 1.6),
    "gravity": (0.25, 2),
    "bounce": (0, 0.98),
    "detail": (0, 1),
    "form": (0, 1),
    "motion": (0, 1),
}
DEFAULTS = dict(
    mode="nucleus",
    palette=0,
    paused=False,
    speed=1.0,
    scale=1.0,
    intensity=1.0,
    ballSize=1.0,
    gravity=1.0,
    bounce=0.78,
    detail=0.5,
    form=0.5,
    motion=0.5,
    accent=0,
    asset="",
    gifScale=100,
    gifSpeed=100,
    gifX=0,
    gifY=0,
    pulse=0,
    revision=1,
)
FQBN = "esp32:esp32:esp32s3:FlashMode=qio120,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,EventsCore=0,CDCOnBoot=default"
PORT = re.compile(r"COM[1-9][0-9]{0,3}" if media.WINDOWS else r"/dev/cu\.usbmodem[0-9A-Za-z_-]+")


def port_present(port):
    if not media.WINDOWS:
        return os.path.exists(port)
    from serial.tools import list_ports
    return bool(PORT.fullmatch(port)) and any(
        item.device == port and item.vid == 0x303A for item in list_ports.comports()
    )


FLASHER = (Path(sys.executable) if media.WINDOWS else
           media.TOOLS / "esptool" / "esptool" if media.TOOLS else None)
CLI = FLASHER or media.tool(
    "arduino-cli",
    "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli",
)


def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    temp = path.with_name(path.name + "." + secrets.token_hex(4))
    fd = os.open(temp, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(data, f, allow_nan=False)
    os.replace(temp, path)


def bounded(value, lo, hi):
    if (
        isinstance(value, bool)
        or not isinstance(value, (float, int))
        or not math.isfinite(value)
        or not lo <= value <= hi
    ):
        raise ValueError("Value outside the supported range")
    return float(value)


def visible_settings(config):
    mode = config["mode"]
    if mode == "usage":
        return (mode,)
    if mode == "gif":
        return (
            mode,
            config["asset"],
            config["gifScale"],
            config["gifSpeed"],
            config.get("gifX", 0),
            config.get("gifY", 0),
            config["paused"],
        )
    keys = ("speed", "scale", "intensity", "palette", "accent", "paused")
    if mode == "gravity":
        keys += ("ballSize", "gravity", "bounce")
    return (mode, *(config[key] for key in keys))


def wire_asset(config, version):
    asset = config["asset"]
    if not asset or config["mode"] != "gif" or version < 2:
        return asset
    percent = config["gifScale"]
    x, y = config.get("gifX", 0), config.get("gifY", 0)
    if x or y:
        return hashlib.sha256(f"gif-position-v1/{asset}/{percent}/{x}/{y}".encode()).hexdigest()[
            :32
        ]
    if version == 2 and percent != 100:
        return hashlib.sha256(f"gif-scale-v1/{asset}/{percent}".encode()).hexdigest()[:32]
    return asset


def valid_offset(value):
    return type(value) is int and -288 <= value <= 288


class GifTransfer:
    def __init__(self, raw):
        self.raw = raw
        self.digest = hashlib.sha256(raw).hexdigest()
        self.encoded = None


def pack_gif(raw):
    """Independent blocks can inflate directly into the one playback buffer."""
    stride = 192 * 192 * 2
    result = bytearray(struct.pack("<4sI", b"OGZ1", len(raw)))
    for start in range(0, len(raw), 16384):
        block = raw[start : start + 16384]
        choices = [(0, block), (1, zlib.compress(block, 6))]
        if start >= 12 + stride:
            previous = raw[start - stride : start - stride + len(block)]
            delta = (int.from_bytes(block, "little") ^ int.from_bytes(previous, "little")).to_bytes(
                len(block), "little"
            )
            choices.append((2, zlib.compress(delta, 6)))
        mode, payload = min(choices, key=lambda entry: len(entry[1]))
        result.extend(struct.pack("<BH", mode, len(payload)))
        result.extend(payload)
    return bytes(result)


class Studio:
    def __init__(self, support, resources, runner=subprocess.run):
        self.support, self.resources, self.runner = Path(support), Path(resources), runner
        self.video = media.Video()
        self.lock, self.preview_lock = threading.RLock(), threading.Lock()
        self.config = dict(DEFAULTS)
        self.draft = dict(DEFAULTS)
        self.canvas = None
        self.usb_lock = threading.Lock()
        self.target = "auto"
        self.configs = {}
        self.preview_drafts = {}
        self.group_source = None
        self.legacy_preview = None
        self.reports = {}
        self.installs = {}
        self.live = False
        self.presets = {}
        self.gif_scales = {}
        self.gif_speeds = {}
        self.gif_positions = {}
        self.scaled_clips = OrderedDict()
        self.scaled_lock = threading.Lock()
        self.packing_lock = threading.Lock()
        self.assets = self.support / "assets"
        self.assets.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.job = {"state": "idle"}
        self.gif_queue = deque()
        self.gif_results = deque(maxlen=128)
        self.firmware = {"state": "idle", "message": "Connect your display with USB to update."}
        self.last_device = None
        self.lib = None
        self.preview = None
        self.preview_time = time.monotonic()
        self.preview_pulse = -1
        self.preview_context = None
        try:
            saved = json.loads((self.support / "studio.json").read_text())
            self.presets = saved.get("presets", {})
            scales = saved.get("gifScales", {})
            self.gif_scales = {
                key: size
                for key, size in (scales.items() if isinstance(scales, dict) else ())
                if re.fullmatch("[a-f0-9]{32}", key) and type(size) is int and 25 <= size <= 300
            }
            speeds = saved.get("gifSpeeds", {})
            self.gif_speeds = {
                key: speed
                for key, speed in (speeds.items() if isinstance(speeds, dict) else ())
                if re.fullmatch("[a-f0-9]{32}", key) and type(speed) is int and 25 <= speed <= 300
            }
            positions = saved.get("gifPositions", {})
            if isinstance(positions, dict):
                self.gif_positions = {
                    key: tuple(pos)
                    for key, pos in positions.items()
                    if re.fullmatch("[a-f0-9]{32}", key)
                    and isinstance(pos, list)
                    and len(pos) == 2
                    and all(valid_offset(v) for v in pos)
                }
            self._apply(saved.get("config", {}), persist=False)
            self.config = dict(self.draft)
            self._apply(saved.get("draft", saved.get("config", {})), persist=False)
            self.live = False  # Live requires explicit consent on each launch.
            self.target = saved.get("target", "auto")
            for mac, settings in saved.get("displayConfigs", {}).items():
                if not re.fullmatch("[a-f0-9]{12}", mac) or not isinstance(settings, dict):
                    continue
                try:
                    cfg = self._read_settings(settings)
                    self.configs[mac] = {**cfg, "solo": settings.get("solo") is True}
                except (ValueError, TypeError):
                    continue
            self.group_source = saved.get("groupPreviewSource")
            for scope, settings in saved.get("previewDrafts", {}).items():
                if not re.fullmatch(
                    r"auto|[a-f0-9]{12}(?:(?:\+[a-f0-9]{12}){1,5}/[a-f0-9]{12})?", scope
                ):
                    continue
                try:
                    self.preview_drafts[scope] = self._read_settings(settings)
                except (ValueError, TypeError):
                    continue
            if "previewDrafts" not in saved and not self.live:
                # Old versions shared one draft. A look already sent to a board
                # belongs to that board. Carry genuinely unsent work forward.
                sent = [self.config, *self.configs.values()]
                if not any(
                    all(self.draft[k] == c[k] for k in DEFAULTS if k != "revision") for c in sent
                ):
                    self.legacy_preview = dict(self.draft)
        except (OSError, ValueError, TypeError):
            pass
        library = self.resources / ("OrbitPreview.dll" if media.WINDOWS else "libOrbitPreview.dylib")
        if library.exists():
            self.lib = ctypes.CDLL(str(library))
            self.lib.orbit_preview_create.restype = ctypes.c_void_p
            self.lib.orbit_preview_destroy.argtypes = [ctypes.c_void_p]
            self.lib.orbit_preview_destroy.restype = None
            self.lib.orbit_preview_frame.argtypes = [
                ctypes.c_void_p,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.POINTER(ctypes.c_float),
                ctypes.c_uint,
                ctypes.c_float,
                ctypes.c_float,
                ctypes.c_float,
                ctypes.c_int,
                ctypes.c_float,
                ctypes.c_float,
                ctypes.c_int,
                ctypes.POINTER(ctypes.c_ubyte),
                ctypes.c_int,
            ]
            self.lib.orbit_preview_frame.restype = ctypes.c_int
            if hasattr(self.lib, "orbit_canvas_art_frame"):
                self.lib.orbit_canvas_art_frame.argtypes = [
                    ctypes.c_uint,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_uint,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.POINTER(ctypes.c_ubyte),
                    ctypes.c_int,
                ]
                self.lib.orbit_canvas_art_frame.restype = ctypes.c_int
            self.lib.orbit_place_gif.argtypes = [
                ctypes.c_char_p,
                ctypes.c_size_t,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.POINTER(ctypes.c_uint16),
                ctypes.c_size_t,
            ]
            self.lib.orbit_place_gif.restype = ctypes.c_int
            self.preview = self.lib.orbit_preview_create()

    def _read_settings(self, settings):
        if not isinstance(settings, dict):
            raise ValueError("Expected saved display settings")
        draft, presets = self.draft, self.presets
        try:
            self.draft, self.presets = dict(DEFAULTS), {}
            return self._apply({k: v for k, v in settings.items() if k in DEFAULTS}, persist=False)
        finally:
            self.draft, self.presets = draft, presets

    def _apply(self, patch, persist=True):
        if not isinstance(patch, dict):
            raise ValueError("Expected mode settings")
        allowed = set(DEFAULTS) - {"revision", "pulse"}
        if set(patch) - allowed - ({"revision", "pulse"} if not persist else set()):
            raise ValueError("Unknown setting")
        value = dict(self.draft)
        mode = patch.get("mode", value["mode"])
        if mode not in MODES[1:]:
            raise ValueError("Unknown display mode")
        if mode != value["mode"]:
            self.presets[value["mode"]] = {
                k: v
                for k, v in value.items()
                if k in LIMITS or k in ("palette", "accent", "paused")
            }
            value.update(
                {
                    k: v
                    for k, v in DEFAULTS.items()
                    if k in LIMITS or k in ("palette", "accent", "paused")
                }
            )
            value.update(
                {
                    k: v
                    for k, v in self.presets.get(mode, {}).items()
                    if k in LIMITS or k in ("palette", "accent", "paused")
                }
            )
        asset = patch.get("asset", value["asset"])
        if not isinstance(asset, str) or (asset and not re.fullmatch("[a-f0-9]{32}", asset)):
            raise ValueError("Invalid GIF identifier")
        if asset != value["asset"]:
            value["gifScale"] = self.gif_scales.get(asset, 100)
            value["gifSpeed"] = self.gif_speeds.get(asset, 100)
            value["gifX"], value["gifY"] = (
                self.gif_positions.get(asset, (0, 0)) if persist else (0, 0)
            )
        value.update({k: v for k, v in patch.items() if k in allowed})
        for key, (lo, hi) in LIMITS.items():
            value[key] = bounded(value[key], lo, hi)
        if (
            type(value["palette"]) is not int
            or not 0 <= value["palette"] <= 2
            or type(value["paused"]) is not bool
        ):
            raise ValueError("Invalid palette or playback state")
        if type(value["accent"]) is not int or not 0 <= value["accent"] <= 0xFFFFFF:
            raise ValueError("Invalid color")
        if type(value["gifScale"]) is not int or not 25 <= value["gifScale"] <= 300:
            raise ValueError("Choose a clip scale between 25% and 300%")
        if type(value["gifSpeed"]) is not int or not 25 <= value["gifSpeed"] <= 300:
            raise ValueError("Choose a playback speed between 0.25× and 3×")
        if not valid_offset(value["gifX"]) or not valid_offset(value["gifY"]):
            raise ValueError("Use whole pixel position values between −288 and 288.")
        if mode == "gif" and not (self.assets / value["asset"] / "clip.orbg").is_file():
            raise ValueError("Import media before sending a loop.")
        value["revision"] = (
            self.draft["revision"] + 1
            if persist
            else int(bounded(patch.get("revision", 1), 0, 2147483647))
        )
        if not persist:
            value["pulse"] = int(bounded(patch.get("pulse", 0), 0, 2147483647))
        self.draft = value
        if persist:
            if asset and mode == "gif":
                self.gif_scales[asset] = value["gifScale"]
                self.gif_speeds[asset] = value["gifSpeed"]
                self.gif_positions[asset] = (value["gifX"], value["gifY"])
            if self.live:
                position_edit = bool({"gifX", "gifY"} & patch.keys()) and patch.keys() <= {
                    "gifX",
                    "gifY",
                    "gifScale",
                }
                self._send(position_edit=position_edit)
            else:
                self._remember_preview()
            self._save()
        return dict(value)

    def _save(self):
        atomic(
            self.support / "studio.json",
            {
                "config": self.config,
                "draft": self.draft,
                "live": self.live,
                "presets": self.presets,
                "gifScales": self.gif_scales,
                "gifSpeeds": self.gif_speeds,
                "gifPositions": self.gif_positions,
                "displayConfigs": self.configs,
                "target": self.target,
                "previewDrafts": self.preview_drafts,
                "groupPreviewSource": self.group_source,
            },
        )

    def _choices(self):
        primary, partner, swapped = self.canvas.enrolled() if self.canvas else (None, None, False)
        pair = {"left": partner if swapped else primary, "right": primary if swapped else partner}
        choices = {}
        for side, mac in pair.items():
            if mac:
                choices[mac] = side.title() + " display"
        for mac in (*self.reports, *self.configs):
            choices.setdefault(mac, "Display " + mac[-4:].upper())
        return choices, pair

    @staticmethod
    def _groups(choices, pair):
        # Membership is part of the ID so delayed UI events cannot send to a new board.
        groups = {}
        if pair["left"] and pair["right"] and len(choices) > 2:
            members = [pair["left"], pair["right"]]
            groups["pair:" + "+".join(sorted(members))] = (members, "Canvas pair")
        if 2 <= len(choices) <= 6:
            members = list(choices)
            groups["all:" + "+".join(sorted(members))] = (members, f"All displays ({len(members)})")
        return groups

    def _target_ids(self):
        choices, pair = self._choices()
        groups = self._groups(choices, pair)
        if self.target in groups:
            return groups[self.target][0]
        if self.target in choices:
            return [self.target]
        if self.target != "auto":
            self.live = False
            self.video.stop()
            self.target = next(iter(choices), "auto")
        return list(choices)[:1]

    def _selection(self, ids):
        return self.target if len(ids) > 1 else ids[0] if ids else "auto"

    def _desired(self, mac):
        if mac in self.configs:
            return self.configs[mac]
        if mac:
            return DEFAULTS
        return self.config

    def _display_preview(self, mac):
        desired = self._desired(mac)
        cfg = {k: desired[k] for k in DEFAULTS}
        device = self.reports.get(mac) or {}
        shown = device.get("presented", {})
        face = shown.get("face", -1)
        if (
            device.get("revision") == 0
            and time.time() - device["at"] < 15
            and shown.get("revision") == cfg["revision"]
            and 1 <= face < len(MODES)
        ):
            if MODES[face] != "gif":
                cfg["mode"] = MODES[face]
            else:
                asset = shown.get("asset", "")
                if asset and asset == wire_asset({**cfg, "mode": "gif"}, device["version"]):
                    asset = cfg["asset"]
                if (
                    re.fullmatch("[a-f0-9]{32}", asset)
                    and (self.assets / asset / "clip.orbg").is_file()
                ):
                    if asset != cfg["asset"]:
                        cfg["gifScale"] = self.gif_scales.get(asset, 100)
                        cfg["gifX"], cfg["gifY"] = self.gif_positions.get(asset, (0, 0))
                    cfg.update(
                        mode="gif", asset=asset, gifSpeed=device.get("gifSpeed", cfg["gifSpeed"])
                    )
        return cfg

    def _preview_scope(self, ids):
        source = self.group_source if self.group_source in ids else next(iter(ids), None)
        scope = "+".join(sorted(ids)) + "/" + source if len(ids) > 1 else source or "auto"
        return scope, source

    def _load_preview(self, ids):
        scope, source = self._preview_scope(ids)
        if self.legacy_preview is not None:
            self.preview_drafts[scope] = self.legacy_preview
            self.legacy_preview = None
        if self.target == "auto" and len(ids) == 1 and "auto" in self.preview_drafts:
            self.preview_drafts.setdefault(scope, self.preview_drafts.pop("auto"))
        stored = self.preview_drafts.get(scope) if not self.live else None
        self.draft = dict(stored) if stored is not None else self._display_preview(source)
        return scope, source

    def _remember_preview(self):
        scope, source = self._preview_scope(self._target_ids())
        base = self._display_preview(source)
        if any(self.draft[k] != base[k] for k in DEFAULTS if k != "revision"):
            self.preview_drafts[scope] = dict(self.draft)
        else:
            self.preview_drafts.pop(scope, None)

    def _check_target(self, expected, preview_source=None):
        ids = self._target_ids()
        active = self._selection(ids)
        if (expected is not None and expected != active) or (
            preview_source is not None and preview_source != self._preview_scope(ids)[1]
        ):
            raise ValueError("The selected display changed. Check the destination and try again.")

    def select(self, target, expected=None, preview_source=None):
        with self.lock:
            self._check_target(expected, preview_source)
            choices, pair = self._choices()
            groups = self._groups(choices, pair)
            if target not in choices and target not in groups:
                raise ValueError("Choose a paired display.")
            old_ids = self._target_ids()
            self._load_preview(old_ids)
            if target in groups and len(old_ids) == 1 and old_ids[0] in groups[target][0]:
                self.group_source = old_ids[0]
            self.video.stop()
            self.target = target
            self._load_preview(self._target_ids())
            self._save()
        return self.status()

    def _next_revision(self):
        used = {self.config["revision"], *(cfg["revision"] for cfg in self.configs.values())}
        revision = max(used) % 2147483647 + 1
        while revision in used:
            revision = revision % 2147483647 + 1
        return revision

    def _send(self, *, position_edit=False):
        self.video.stop()
        revision = self._next_revision()
        ids = self._target_ids()
        if ids:
            # Moving a playing GIF while shared artwork is off keeps that
            # display's existing artwork preference. An explicit Send takes it over.
            keep_artwork = position_edit and not (self.canvas and self.canvas.status()["mode"])
            for mac in ids:
                self.installs.pop(mac, None)
                current = self._desired(mac)
                same_gif = (
                    current["mode"] == self.draft["mode"] == "gif"
                    and current["asset"] == self.draft["asset"]
                )
                solo = current.get("solo", False) if keep_artwork and same_gif else True
                self.configs[mac] = {**self.draft, "revision": revision, "solo": solo}
        else:
            self.config = {**self.draft, "revision": revision}
        scope, _ = self._preview_scope(ids)
        for key in (scope, *ids):
            self.preview_drafts.pop(key, None)
        if len(ids) > 1:
            for mac in ids:
                self.preview_drafts.pop("+".join(sorted(ids)) + "/" + mac, None)
        return dict(self._desired(ids[0] if ids else None))

    def resume_canvas(self):
        with self.lock:
            self.video.stop()
            _, pair = self._choices()
            revision = self._next_revision()
            changed = False
            for mac in pair.values():
                if self.configs.get(mac, {}).get("solo"):
                    self.configs[mac] = {**self.configs[mac], "solo": False, "revision": revision}
                    changed = True
            if changed:
                self._save()

    def send(self, expected=None, preview_source=None):
        with self.lock:
            self._check_target(expected, preview_source)
            self._load_preview(self._target_ids())
            config = self._send()
            self._save()
            return config

    def set_live(self, enabled, expected=None, preview_source=None):
        if type(enabled) is not bool:
            raise ValueError("Choose Preview or Live")
        with self.lock:
            self._check_target(expected, preview_source)
            self._load_preview(self._target_ids())
            self.live = enabled
            if enabled:
                self._send()
            self._save()
            return {"live": self.live}

    def apply(self, patch, expected=None, preview_source=None, editing_asset=None):
        with self.lock:
            self._check_target(expected, preview_source)
            self._load_preview(self._target_ids())
            if self.video.status()["active"] and ("mode" in patch or "asset" in patch):
                self.video.stop()
            if editing_asset is not None and (
                self.draft["mode"] != "gif" or editing_asset != self.draft["asset"]
            ):
                raise ValueError(
                    "The selected clip changed. Try the adjustment on the current GIF."
                )
            return self._apply(patch)

    def pulse(self, expected=None, preview_source=None):
        with self.lock:
            self._check_target(expected, preview_source)
            self._load_preview(self._target_ids())
            self.draft["pulse"] += 1
            self.draft["revision"] += 1
            if self.live:
                self._send()
            else:
                self._remember_preview()
            self._save()
            return dict(self.draft)

    def observe(self, version, revision, asset, gif_load=None, panel=None, mac=None):
        with self.lock:
            self.last_device = {
                "at": time.time(),
                "version": version,
                "revision": revision,
                "asset": asset,
            }
            if gif_load:
                self.last_device["gifLoad"] = gif_load
            if panel:
                self.last_device.update(panel)
            if mac:
                if mac not in self.reports and mac not in self.configs:
                    if self.target == "auto" and not self.reports and not self.configs:
                        self.target = mac
                        if "auto" in self.preview_drafts:
                            self.preview_drafts[mac] = self.preview_drafts.pop("auto")
                    self.configs[mac] = dict(DEFAULTS)
                    self._save()
                self.reports[mac] = {
                    **self.last_device,
                    "mac": mac,
                    "offeredRevision": self._desired(mac)["revision"],
                }

    def _scaled_clip(self, config, identifier):
        with self.scaled_lock:
            if identifier in self.scaled_clips:
                self.scaled_clips.move_to_end(identifier)
                return self.scaled_clips[identifier]
            original = (self.assets / config["asset"] / "clip.orbg").read_bytes()
            pixels = (len(original) - 12) // 2
            if not self.lib or not 1 <= pixels <= 72 * 192 * 192:
                raise ValueError("Could not resize this GIF")
            buffer = (ctypes.c_uint16 * pixels)()
            if not self.lib.orbit_place_gif(
                original,
                len(original),
                config["gifScale"],
                config["gifX"],
                config["gifY"],
                buffer,
                pixels,
            ):
                raise ValueError("Could not position this GIF")
            clip = GifTransfer(original[:12] + bytes(buffer))
            # Cache one transformed clip per display, plus in-flight transfers.
            if len(self.scaled_clips) >= 12:
                self.scaled_clips.popitem(last=False)
            self.scaled_clips[identifier] = clip
            return clip

    def _served_variant(self, identifier):
        with self.scaled_lock:
            if identifier in self.scaled_clips:
                self.scaled_clips.move_to_end(identifier)
                return self.scaled_clips[identifier]
        # A board can resume a published transfer after the Mac app restarts.
        with self.lock:
            configs = [self.config, *self.configs.values()]
            match = next(
                (
                    dict(cfg)
                    for cfg in configs
                    if identifier != cfg["asset"]
                    and identifier in (wire_asset(cfg, 2), wire_asset(cfg, 9))
                ),
                None,
            )
        if match is None:
            raise ValueError("GIF is still being prepared")
        return self._scaled_clip(match, identifier)

    def device_settings(self, version=3, mac=None):
        with self.lock:
            result = dict(self._desired(mac))
        identifier = wire_asset(result, version)
        if identifier != result["asset"]:
            clip = self._scaled_clip(result, identifier)
            result.update(
                asset=identifier,
                assetHash=clip.digest,
                assetBytes=len(clip.raw),
                gifScale=100,
                gifX=0,
                gifY=0,
            )
            return result
        if result["asset"]:
            try:
                meta = json.loads((self.assets / result["asset"] / "meta.json").read_text())
                result.update(assetHash=meta["hash"], assetBytes=meta["bytes"])
            except (OSError, ValueError, KeyError):
                result["asset"] = ""
        return result

    def _sync(self, config, device, paired_canvas):
        expected_asset = wire_asset(config, device["version"]) if device else ""
        if device and (
            device["version"] < 2
            or (config["mode"] == "gif" and config["gifSpeed"] != 100 and "gifSpeed" not in device)
        ):
            return "update_required"
        if (
            device
            and device["version"] >= 8
            and config.get("solo")
            and config["mode"] == "gif"
            and device.get("offeredRevision") == config["revision"]
            and device["asset"] != expected_asset
            and time.time() - device["at"] < 75
        ):
            return "loading"
        if not device or time.time() - device["at"] >= 15:
            return "offline"
        if device.get("standalone", "").startswith("running,") and device.get("presented", {}).get("face")==12:
            return "standalone"
        if device["version"] < 8 and paired_canvas:
            return "update_required" if config.get("solo") else "canvas"
        if device["revision"] == 0:
            return "device_changed"
        if device["revision"] != config["revision"]:
            return "syncing"
        if device["version"] >= 8:
            played = device.get("presented", {})
            if played.get("face") == 8 and not config.get("solo"):
                return "canvas"
            if played.get("face") == 10:
                return "setup"
            if played.get("revision") != config["revision"] or played.get("face") != MODES.index(
                config["mode"]
            ):
                return "syncing"
            if config["mode"] == "gif" and played.get("asset") != expected_asset:
                return "syncing"
        if config["mode"] == "gif" and device["asset"] != expected_asset:
            return "syncing"
        return "live"

    def status(self):
        with self.lock:
            choices, pair = self._choices()
            ids = self._target_ids()
            scope, source = self._load_preview(ids)
            selected = self._selection(ids)
            canvas_active = bool(self.canvas and self.canvas.status()["mode"])
            rows = []
            for mac in ids or [None]:
                device = self.reports.get(mac) if mac else self.last_device
                cfg = self._desired(mac)
                rows.append(
                    {
                        "id": mac,
                        "name": choices.get(mac, "Display"),
                        "device": device,
                        "install": self._install_state(mac, device),
                        "config": dict(cfg),
                        "previewAsset": wire_asset(self.draft, device["version"])
                        if device
                        else None,
                        "sync": self._sync(
                            cfg, device, bool(mac in pair.values() and canvas_active)
                        ),
                    }
                )
            config, device = rows[0]["config"], rows[0]["device"]
            statuses = {r["sync"] for r in rows}
            sync = next(iter(statuses)) if len(statuses) == 1 else "partial"
            draft = dict(self.draft)
            mixed = (
                len(ids) > 1
                and len({visible_settings(self._display_preview(mac)) for mac in ids}) > 1
            )
            private = not self.live and scope in self.preview_drafts
            live = self.live
            job = dict(self.job)
            gif_results = list(self.gif_results)
            dirty = any(
                any(draft[k] != row["config"].get(k) for k in DEFAULTS if k != "revision")
                for row in rows
            )
        library = []
        for path in sorted(
            self.assets.glob("*/meta.json"), key=lambda p: p.stat().st_mtime, reverse=True
        ):
            try:
                meta = json.loads(path.read_text())
                packed = path.with_name("clip-v1.ogz")
                if packed.is_file():
                    meta["wireBytes"] = packed.stat().st_size
                library.append(meta)
            except (OSError, ValueError):
                pass
        options = [{"id": mac, "name": name} for mac, name in choices.items()]
        options.extend(
            {"id": key, "name": label} for key, (_, label) in self._groups(choices, pair).items()
        )
        return {
            "video": self.video.status(),
            "config": config,
            "draft": draft,
            "live": live,
            "dirty": dirty,
            "assets": library,
            "job": job,
            "gifResults": gif_results,
            "previewSource": source,
            "mixedTargets": mixed,
            "previewEdited": private,
            "sync": sync,
            "device": device,
            "preview_available": bool(self.lib),
            "target": selected,
            "targets": options,
            "deliveries": rows,
        }

    def thumbnails(self):
        """Render one fixed sample per mode without advancing the user's preview."""
        if not self.lib:
            raise ValueError("Preview engine unavailable")
        with self.preview_lock:
            if hasattr(self, "_thumbnails"):
                return self._thumbnails
            values = (ctypes.c_float * len(LIMITS))(*[DEFAULTS[key] for key in LIMITS])
            out = (ctypes.c_ubyte * 16386)()
            samples = []
            for mode in range(6):
                instance = self.lib.orbit_preview_create()
                try:
                    for _ in range(32):
                        size = self.lib.orbit_preview_frame(
                            instance, mode, 0, 0, values, 0, 0.04, 233, 233, 0, 0, 0.35, 0,
                            out, len(out),
                        )
                    if size < 2:
                        raise ValueError("Missing scene sample")
                    samples.append(bytes(out[:size]))
                finally:
                    self.lib.orbit_preview_destroy(instance)
            self._thumbnails = b"".join(samples)
            return self._thumbnails

    def frame(self, query):
        if not self.lib:
            raise ValueError("The preview engine is unavailable. Rebuild Orbit.")
        with self.lock:
            self._check_target(
                query.get("destination", [None])[0], query.get("previewSource", [None])[0]
            )
            context = self._load_preview(self._target_ids())
            config = dict(self.draft)
        mode = MODES.index(config["mode"]) - 1
        if not 0 <= mode < 6:
            return b"\0\0"

        def input_value(name, default, lo, hi):
            try:
                value = float(query.get(name, [str(default)])[0])
                return value if math.isfinite(value) and lo <= value <= hi else default
            except (ValueError, TypeError):
                return default

        with self.preview_lock:
            if self.preview_context != context:
                if self.preview_context is not None:
                    self.lib.orbit_preview_destroy(self.preview)
                    self.preview = self.lib.orbit_preview_create()
                self.preview_context = context
                self.preview_pulse = config["pulse"]
                self.preview_time = time.monotonic()
            now = time.monotonic()
            dt = min(0.05, max(0.001, now - self.preview_time))
            self.preview_time = now
            pulse = config["pulse"] != self.preview_pulse
            self.preview_pulse = config["pulse"]
            values = (ctypes.c_float * len(LIMITS))(*[config[key] for key in LIMITS])
            out = (ctypes.c_ubyte * 16386)()
            size = self.lib.orbit_preview_frame(
                self.preview,
                mode,
                config["palette"],
                config["paused"] or bool(input_value("freeze", 0, 0, 1)),
                values,
                config["accent"],
                dt,
                input_value("x", 233, 0, 465),
                input_value("y", 233, 0, 465),
                int(input_value("touch", 0, 0, 1)),
                input_value("gx", 0, -1, 1),
                input_value("gy", 0.35, -1, 1),
                int(pulse or input_value("pulse", 0, 0, 1)),
                out,
                len(out),
            )
            if size < 2:
                raise ValueError("The preview could not render this frame")
            return bytes(out[:size])

    def install_sketch(self, source, destination, preview_source):
        """Offer only to explicitly selected, recently connected direct boards."""
        if not isinstance(source, str) or not source.strip() or "\0" in source:
            raise ValueError("Choose a JavaScript sketch first.")
        payload = ("// Orbit " + secrets.token_hex(8) + "\n" + source).encode()
        if len(payload) > 16384:
            raise ValueError("Keep standalone sketches below 16 KB or use Stream sketch.")
        with self.lock:
            self._check_target(destination, preview_source)
            targets = self._target_ids()
            if not destination or not targets or not preview_source:
                raise ValueError("Choose a connected display.")
            if self.live or self.video.status()["active"] or self.firmware["state"] == "working":
                raise ValueError("Stop Live, streaming or the USB update before installing.")
            for mac in targets:
                row = self.reports.get(mac, {})
                if time.time() - row.get("at", 0) > 5 or row.get("connection") != "wifi":
                    raise ValueError("Connect every selected display directly over Wi-Fi.")
                if row.get("version", 0) < 12 or not row.get("standalone"):
                    raise ValueError("Update to firmware 12 in Displays to install sketches.")
                if self._install_state(mac, row)["phase"] in ("queued", "confirm", "testing"):
                    raise ValueError("Another install is waiting. Finish it on the display first.")
            digest = hashlib.sha256(payload).hexdigest()
            for mac in targets:
                self.installs[mac] = dict(digest=digest, payload=payload,
                                          expires=time.monotonic() + 20)
            return {"id": digest, "count": len(targets)}

    def _install_state(self, mac, row):
        phase, _, digest = (row or {}).get("standalone", "idle").partition(",")
        job = self.installs.get(mac)
        if job:
            if job["digest"] == digest or time.monotonic() > job["expires"]:
                self.installs.pop(mac, None)
            else:
                phase, digest = "queued", job["digest"]
        return dict(phase=phase, id=digest)

    def sketch_offer(self, mac, report):
        with self.lock:
            if self._install_state(mac, {"standalone": report})["phase"] == "queued":
                job = self.installs[mac]
                return job["digest"], job["payload"]
        return None

    def start_sketch(self, destination, preview_source):
        with self.lock:
            self._check_target(destination, preview_source)
            targets = self._target_ids()
            if not targets or not destination:
                raise ValueError("Connect a display over Wi-Fi first.")
            if self.live or self.firmware["state"] == "working":
                raise ValueError("Turn off Live and finish any USB update first.")
            for mac in targets:
                report = self.reports.get(mac, {})
                if (report.get("version", 0) < 10 or report.get("connection") != "wifi"
                        or time.time() - report.get("at", 0) > 5):
                    raise ValueError("Choose a connected display on direct Wi-Fi with firmware 10 or later.")
            return {"session": self.video.open_sketch(targets),
                    "interactive": self.reports[targets[0]]["version"] >= 11}

    def stream(self, body, destination, preview_source):
        if body.get("enabled") is False:
            self.video.stop("Stream stopped. Returning to the saved scene.")
            return self.video.status()
        with self.lock:
            if body.get("enabled") is not True or not destination:
                raise ValueError("Choose a video and a destination first.")
            self._check_target(destination, preview_source)
            targets = self._target_ids()
            self._load_preview(targets)
            if self.live:
                raise ValueError("Turn off Live edits before starting a video.")
            asset = body.get("asset")
            if self.draft["mode"] != "gif" or not asset or asset != self.draft["asset"]:
                raise ValueError("Select the video again before streaming.")
            if not targets:
                raise ValueError("Connect your display first.")
            for mac in targets:
                report = self.reports.get(mac, {})
                if (
                    report.get("version", 0) < 10
                    or report.get("connection") != "wifi"
                    or time.time() - report.get("at", 0) > 5
                ):
                    raise ValueError(
                        "Streaming requires firmware 10 and direct Wi-Fi on each selected display."
                    )
            folder = self.assets / asset
            meta = json.loads((folder / "meta.json").read_text())
            if meta.get("kind") != "video":
                raise ValueError("Select a video to stream. Use Send for a GIF.")
            self.video.start(folder / "source", meta, targets)
            return self.video.status()

    def import_media(self, raw, name):
        if not 10 <= len(raw) <= 64 * 1024 * 1024:
            raise ValueError("Choose a GIF, MP4 or MOV up to 64 MB.")
        if raw[:6] in (b"GIF87a", b"GIF89a") and len(raw) > 12 * 1024 * 1024:
            raise ValueError("Choose a GIF up to 12 MB.")
        if raw[:6] not in (b"GIF87a", b"GIF89a") and raw[4:8] not in (
            b"ftyp",
            b"moov",
            b"wide",
            b"mdat",
        ):
            raise ValueError("Choose a GIF, MP4 or MOV.")
        identifier = secrets.token_hex(16)
        folder = self.assets / identifier
        folder.mkdir(mode=0o700)
        try:
            fd = os.open(folder / "source", os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            with os.fdopen(fd, "wb") as f:
                f.write(raw)
        except OSError:
            shutil.rmtree(folder, ignore_errors=True)
            raise
        name = re.sub(r"[\x00-\x1f]", "", Path(name).name)[:80] or "Untitled clip"
        return self._queue_gif(identifier, name, 0, 6, "contain")

    def _queue_gif(
        self, identifier, name, start, duration, fit, scale=100, speed=100, position=(0, 0)
    ):
        job = {"state": "working", "id": identifier, "name": name, "message": f"Preparing {name}…"}
        task = (job, (identifier, name, start, duration, fit, scale, speed, position))
        with self.lock:
            if self.job["state"] == "working":
                self.gif_queue.append(task)
                return {**job, "state": "queued"}
            self.job = job
            threading.Thread(target=self._run_gif_queue, args=(task,), daemon=True).start()
            return dict(job)

    def _run_gif_queue(self, task):
        while True:
            job, arguments = task
            try:
                self._prepare(*arguments)
                result = {**job, "state": "done", "message": "Ready for your display"}
            except Exception as error:
                folder = self.assets / job["id"]
                if not (folder / "meta.json").exists():
                    shutil.rmtree(folder, ignore_errors=True)
                message = (
                    str(error)
                    if isinstance(error, ValueError)
                    else "Could not prepare this file. Try a smaller file or shorter clip."
                )
                result = {**job, "state": "error", "message": message}
            with self.lock:
                self.gif_results.append(result)
                if not self.gif_queue:
                    self.job = result
                    return
                task = self.gif_queue.popleft()
                self.job = task[0]

    def edit_gif(self, data, expected=None, preview_source=None):
        identifier = data.get("id", "")
        if (
            not isinstance(identifier, str)
            or not re.fullmatch("[a-f0-9]{32}", identifier)
            or not (self.assets / identifier / "meta.json").is_file()
        ):
            raise ValueError("Choose an imported clip")
        start = bounded(data.get("start", 0), 0, 120)
        duration = bounded(data.get("duration", 6), 0.25, 6)
        fit = data.get("fit", "contain")
        if fit not in ("contain", "cover"):
            raise ValueError("Choose Fit or Fill")
        with self.lock:
            self._check_target(expected, preview_source)
            self._load_preview(self._target_ids())
            meta = json.loads((self.assets / identifier / "meta.json").read_text())
            new_id = secrets.token_hex(16)
            if self.draft["mode"] == "gif" and self.draft["asset"] == identifier:
                scale, speed = self.draft["gifScale"], self.draft["gifSpeed"]
                position = self.draft["gifX"], self.draft["gifY"]
            else:
                scale = self.gif_scales.get(identifier, 100)
                speed = self.gif_speeds.get(identifier, 100)
                position = self.gif_positions.get(identifier, (0, 0))
        # The displayed clip stays available while an independent copy is prepared.
        folder = self.assets / new_id
        folder.mkdir(mode=0o700)
        try:
            shutil.copyfile(self.assets / identifier / "source", folder / "source")
            (folder / "source").chmod(0o600)
        except OSError:
            shutil.rmtree(folder, ignore_errors=True)
            raise ValueError("Could not read the original clip") from None
        return self._queue_gif(new_id, meta["name"], start, duration, fit, scale, speed, position)

    def _prepare(
        self, identifier, name, start, duration, fit, scale=100, speed=100, position=(0, 0)
    ):
        folder = self.assets / identifier
        source_duration, kind = media.inspect(folder / "source", self.runner)
        if start >= source_duration:
            raise ValueError("The clip starts after the video ends.")
        duration = min(duration, source_duration - start)
        raw_path = folder / "prepared.rgb565"
        self.runner(
            media.command(folder / "source", start, duration, fit, raw_path),
            capture_output=True,
            timeout=45,
            check=True,
            **media.CHILD,
        )
        raw = raw_path.read_bytes()
        count = len(raw) // (192 * 192 * 2)
        if not 1 <= count <= 72 or len(raw) != count * 192 * 192 * 2:
            raise ValueError("The clip has no usable frames")
        packed = struct.pack("<4sHHHH", b"ORBG", 192, 192, count, 12) + raw
        digest = hashlib.sha256(packed).hexdigest()
        temp = folder / "clip.next"
        temp.write_bytes(packed)
        temp.chmod(0o600)
        os.replace(temp, folder / "clip.orbg")
        raw_path.unlink(missing_ok=True)
        self.packed_asset(identifier)
        meta = {
            "kind": kind,
            "id": identifier,
            "name": name,
            "width": 192,
            "height": 192,
            "frames": count,
            "fps": 12,
            "duration": count / 12,
            "sourceDuration": source_duration,
            "start": start,
            "fit": fit,
            "bytes": len(packed),
            "hash": digest,
        }
        with self.lock:
            if scale != 100 or speed != 100 or position != (0, 0):
                self.gif_scales[identifier] = scale
                self.gif_speeds[identifier] = speed
                self.gif_positions[identifier] = position
                self._save()
            atomic(folder / "meta.json", meta)

    def asset(self, identifier):
        if not re.fullmatch("[a-f0-9]{32}", identifier):
            raise ValueError("Unknown GIF")
        path = self.assets / identifier / "clip.orbg"
        return path.read_bytes() if path.is_file() else self._served_variant(identifier).raw

    def packed_asset(self, identifier):
        if not re.fullmatch("[a-f0-9]{32}", identifier):
            raise ValueError("Unknown GIF")
        folder = self.assets / identifier
        if not folder.is_dir():
            clip = self._served_variant(identifier)
            with self.packing_lock:
                if clip.encoded is None:
                    clip.encoded = pack_gif(clip.raw)
                return clip.encoded
        target = folder / "clip-v1.ogz"
        with self.packing_lock:
            if target.is_file():
                return target.read_bytes()
            encoded = pack_gif(self.asset(identifier))
            temp = target.with_name("clip-" + secrets.token_hex(8) + ".tmp")
            try:
                with os.fdopen(
                    os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb"
                ) as f:
                    f.write(encoded)
                os.replace(temp, target)
            finally:
                temp.unlink(missing_ok=True)
            return encoded

    def usb_sketch(self, action, data):
        from orbit_canvas import Wire, WireError

        port = data.get("port")
        if action not in ("status", "install", "setup") or port not in [row["port"] for row in self.ports()]:
            raise ValueError("Reconnect your display with a USB data cable and check USB again.")
        with self.lock:
            if self.firmware["state"] == "working" or not self.usb_lock.acquire(blocking=False):
                raise ValueError("USB is busy. Finish the other operation and try again.")
        try:
            if action != "status" and (self.live or self.video.status()["active"]):
                raise ValueError("Stop Live or streaming before using USB.")
            with Wire(port) as wire:
                return usb_sketch.control(wire, action, data)
        except (OSError, WireError):
            raise ValueError("Close any serial monitor, reconnect USB and try again.") from None
        finally:
            self.usb_lock.release()

    def flash_command(self, port, model=DEFAULT):
        folder = self.resources / "firmware" / PROFILES[model].folder
        if not FLASHER:
            return [str(CLI), "upload", "--fqbn", FQBN, "--port", port, "--input-dir", str(folder)]
        return [
            str(FLASHER), *(["-X", "utf8", "-B", "-m", "esptool"] if media.WINDOWS else []),
            "--chip", "esp32s3", "--port", port, "--baud", "921600",
            "--before", "default-reset", "--after", "hard-reset", "write-flash", "-z",
            "--flash-mode", "keep", "--flash-freq", "keep", "--flash-size", "keep",
            "0x0", str(folder / "Orbit_Display.ino.bootloader.bin"),
            "0x8000", str(folder / "Orbit_Display.ino.partitions.bin"),
            "0xe000", str(folder / "boot_app0.bin"),
            "0x10000", str(folder / "Orbit_Display.ino.bin"),
        ]

    def firmware_ready(self, model=DEFAULT):
        folder = self.resources / "firmware" / PROFILES[model].folder
        return CLI.is_file() and (not FLASHER or (folder / "boot_app0.bin").is_file()) and all(
            (folder / ("Orbit_Display.ino" + ext + ".bin")).is_file()
            for ext in ("", ".bootloader", ".partitions")
        )

    def ports(self):
        if not CLI.is_file():
            return []
        try:
            if FLASHER:
                from serial.tools import list_ports
                found = [
                    {"port": {"address": usb.device, "protocol": "serial", "properties": {
                        "vid": hex(usb.vid or 0), "serialNumber": usb.serial_number or ""}}}
                    for usb in list_ports.comports()
                ]
            else:
                value = self.runner(
                    [str(CLI), "board", "list", "--format", "json"],
                    capture_output=True,
                    text=True,
                    timeout=8,
                    check=True,
                )
                found = json.loads(value.stdout).get("detected_ports", [])
            ports = []
            for item in found:
                port = item.get("port", {})
                props = port.get("properties", {})
                if (
                    port.get("protocol") != "serial"
                    or props.get("vid", "").lower() != "0x303a"
                    or not PORT.fullmatch(port.get("address", ""))
                ):
                    continue
                serial = props.get("serialNumber", "").replace(":", "")
                suffix = (
                    " · " + serial[-4:].upper() if re.fullmatch("[0-9a-fA-F]{12}", serial) else ""
                )
                ports.append({"port": port["address"], "name": "Espressif USB" + suffix + " · USB"})
            return ports
        except (OSError, subprocess.SubprocessError, ValueError):
            return []

    def firmware_status(self):
        with self.lock:
            result = dict(self.firmware)
        result["boards"] = [dict(model=p.model, experimental=p.experimental,
                                 available=self.firmware_ready(p.model)) for p in PROFILES.values()]
        result["available"] = any(p["available"] for p in result["boards"])
        if not result["available"]:
            result["message"] = ("Missing USB tools or firmware. Reinstall Orbit Studio."
                                 if FLASHER else "Check Arduino CLI and rebuild Orbit with firmware.")
        result["ports"] = self.ports() if result["state"] != "working" else []
        return result

    def update_firmware(self, data):
        # The button must explicitly request replacement. No editor change invokes this.
        if data.get("confirm") != "replace-display-firmware":
            raise ValueError("Confirm the display update first")
        port = data.get("port")
        if port not in [p["port"] for p in self.ports()]:
            raise ValueError("Reconnect the ESP32 display with USB and choose it again")
        profile = confirmed_profile(data)
        if not self.firmware_ready(profile.model):
            raise ValueError("This Orbit build is missing display firmware.")
        with self.lock:
            if self.firmware["state"] == "working":
                raise ValueError("A display update is already running")
            if not self.usb_lock.acquire(blocking=False):
                raise ValueError("Finish the current USB operation first.")
            self.firmware = {
                "state": "working",
                "message": "Updating display… Keep USB connected.",
                "started": time.time(),
            }

        def run():
            try:
                self.video.stop()
                heading = None
                if port_present(port):
                    from orbit_canvas import read_flat_heading, restore_flat_heading

                    heading = read_flat_heading(port)
                result = self.runner(
                    self.flash_command(port, profile.model),
                    capture_output=True,
                    text=True,
                    timeout=120,
                    **media.CHILD,
                )
                if result.returncode:
                    raise ValueError(
                        "Update failed. Close Arduino’s Serial Monitor, reconnect USB, and retry. If needed, hold BOOT while connecting."
                    )
                message = "Display updated. After restart, open Sketches to install via USB or open Wi-Fi setup here."
                if heading:
                    message = (
                        "Display updated with its tabletop heading restored."
                        if restore_flat_heading(port, heading)
                        else "Display updated. Check its heading in Canvas."
                    )
                with self.lock:
                    self.firmware = {"state": "done", "message": message}
            except Exception as error:
                with self.lock:
                    self.firmware = {
                        "state": "error",
                        "message": str(error)
                        if isinstance(error, ValueError)
                        else "The update timed out. Reconnect USB and retry.",
                    }

            finally:
                self.usb_lock.release()

        threading.Thread(target=run, daemon=True).start()
        return dict(self.firmware)
