"""Bounded media decoding and a single audience-scoped Wi-Fi video stream."""

import json
import math
import os
from pathlib import Path
import shutil
import secrets
import re
import subprocess
import sys
import threading
import time

TOOLS = Path(sys.executable).resolve().parents[1] if getattr(sys, "frozen", False) else None
WINDOWS = sys.platform == "win32"
NATIVE = TOOLS / "OrbitMedia" if TOOLS else None
CHILD = {"creationflags": subprocess.CREATE_NO_WINDOW} if WINDOWS else {}
FRAME_BYTES = 192 * 192 * 2


def tool(name, *fallbacks):
    if WINDOWS:
        return Path(sys.executable).parent / "media" / (name + ".exe")
    choices = [Path(folder) / name for folder in ("/opt/homebrew/bin", "/usr/local/bin")]
    choices.extend(Path(p) for p in fallbacks)
    if shutil.which(name):
        choices.append(Path(shutil.which(name)))
    return next(
        (path for path in choices if path.is_file() and os.access(path, os.X_OK)), choices[0]
    )


FFMPEG = NATIVE or tool("ffmpeg")
FFPROBE = NATIVE or tool("ffprobe")


def input_options(source):
    with source.open("rb") as f:
        signature = f.read(12)
    if signature[:6] in (b"GIF87a", b"GIF89a"):
        options = ["-f", "gif", "-ignore_loop", "1"]
    elif signature[4:8] in (b"ftyp", b"moov", b"wide", b"mdat"):
        options = ["-f", "mov", "-enable_drefs", "0"]
    else:
        raise ValueError("Choose a GIF, MP4 or MOV file.")
    return ["-protocol_whitelist", "file,pipe", *options]


def inspect(source, runner):
    if not FFMPEG.is_file() or not FFPROBE.is_file():
        if NATIVE or WINDOWS:
            raise ValueError("Missing media helper. Reinstall Orbit Studio.")
        raise ValueError("Install FFmpeg and ffprobe, then reopen Orbit.")
    options = input_options(source)
    args = [str(NATIVE), "probe", str(source)] if NATIVE else [
        str(FFPROBE),
        "-v",
        "error",
        *options,
        "-select_streams",
        "V:0",
        "-show_entries",
        "stream=codec_name,width,height,duration:format=duration",
        "-of",
        "json",
        str(source),
    ]
    try:
        info = json.loads(
            runner(args, capture_output=True, text=True, timeout=15, check=True, **CHILD).stdout
        )
        stream = info["streams"][0]
        duration = float(stream.get("duration") or info["format"].get("duration") or 1)
        width, height = int(stream["width"]), int(stream["height"])
    except (subprocess.SubprocessError, KeyError, IndexError, TypeError, ValueError) as error:
        raise ValueError(
            "Could not read a video track. Try a different GIF, MP4 or MOV."
        ) from error
    if not math.isfinite(duration) or not 0 < duration <= 120:
        raise ValueError("Choose media up to two minutes long.")
    if (
        min(width, height) < 1
        or max(width, height) > 4096
        or max(width, height) > min(width, height) * 32
    ):
        raise ValueError("Choose a clip up to 4096 × 4096 with an aspect ratio under 32 to 1.")
    return duration, "gif" if stream["codec_name"] == "gif" else "video"


def command(source, start, duration, fit, output, *, stream=False):
    if NATIVE:
        input_options(source)
        return [str(NATIVE), "decode", str(source), str(start), str(duration), fit,
                "10" if stream else "12", str(output)]
    # Constrain the demuxer and inputs. No user text is interpolated into a shell.
    resize = (
        "scale=192:192:force_original_aspect_ratio=decrease,pad=192:192:(ow-iw)/2:(oh-ih)/2:black"
        if fit == "contain"
        else "scale=192:192:force_original_aspect_ratio=increase,crop=192:192"
    )
    fps = 10 if stream else 12
    return [
        str(FFMPEG),
        "-v",
        "error",
        "-nostdin",
        "-y",
        *input_options(source),
        "-ss",
        str(start),
        "-i",
        str(source),
        "-map",
        "0:V:0",
        "-an",
        "-sn",
        "-dn",
        "-t",
        str(duration),
        "-vf",
        f"fps={fps},{resize},setsar=1",
        "-frames:v",
        "1200" if stream else "72",
        "-pix_fmt",
        "rgb565le",
        "-f",
        "rawvideo",
        str(output),
    ]


class Video:
    """Keep the most recent frame only. A slow panel drops frames without delaying another one."""

    def __init__(self):
        self.lock = threading.RLock()
        self.proc = None
        self.sketch = None
        self.frame = None
        self.targets = ()
        self.message = ""
        self.started = 0
        self.duration = 0
        self.receivers = {}

    def _expire(self):
        if self.sketch and time.monotonic() - self.last_frame > 2:
            self.stop("Sketch disconnected.")

    def open_sketch(self, targets):
        with self.lock:
            self._expire()
            if self.proc or self.sketch:
                raise ValueError("Stop the current stream first.")
            self.targets = tuple(targets)
            self.started = self.last_frame = time.monotonic()
            self.duration = 0
            self.input = None
            self.input_at = 0
            self.receivers.clear()
            self.sketch = secrets.token_hex(16)
            self.message = "Streaming sketch"
            return self.sketch

    def push_sketch(self, session, frame):
        with self.lock:
            self._expire()
            if not self.sketch or not secrets.compare_digest(session, self.sketch):
                raise ValueError("The sketch stopped. Start streaming again.")
            if frame is None:
                self.stop()
                return {}
            if len(frame) != FRAME_BYTES:
                raise ValueError("Expected a 192 × 192 RGB565 frame.")
            self.frame = frame
            self.last_frame = time.monotonic()
            return {"input": self.input if self.last_frame - self.input_at < .8 else None,
                    "receiving": self.status()["receiving"]}

    def read_sketch(self, mac, gesture=""):
        with self.lock:
            self._expire()
            if not self.sketch or mac not in self.targets or self.frame is None:
                return None
            if mac == self.targets[0] and re.fullmatch(r"\d{1,3},\d{1,3},[01],-?\d{1,3},-?\d{1,3},\d{1,5}", gesture):
                x, y, down, gx, gy, taps = map(int, gesture.split(","))
                if x < 466 and y < 466 and taps <= 65535:
                    self.input = dict(x=x / 465, y=y / 465, pressed=bool(down), taps=taps,
                                      tiltX=max(-1,min(1,gx/100)), tiltY=max(-1,min(1,gy/100)))
                    self.input_at = time.monotonic()
            self.receivers[mac] = time.monotonic()
            return self.frame

    def status(self):
        with self.lock:
            self._expire()
            return dict(
                active=self.proc is not None or bool(self.sketch),
                message=self.message,
                targets=list(self.targets),
                elapsed=round(time.monotonic() - self.started, 1) if self.proc else 0,
                duration=self.duration,
                receiving=sum(time.monotonic() - t < 2 for t in self.receivers.values()),
            )

    def read(self, mac):
        with self.lock:
            if not self.sketch and mac in self.targets and self.frame is not None:
                self.receivers[mac] = time.monotonic()
                return self.frame

    def stop(self, message=""):
        with self.lock:
            old = self.proc
            self.proc = self.frame = self.sketch = None
            self.targets = ()
            self.receivers.clear()
            self.message = message
            if old is not None and old.poll() is None:
                old.terminate()

    def start(self, source, meta, targets):
        with self.lock:
            self._expire()
            if self.proc or self.sketch:
                raise ValueError("Stop the current stream first.")
            self.duration = meta["sourceDuration"]
            args = command(source, 0, self.duration, meta["fit"], "pipe:1", stream=True)
            proc = subprocess.Popen(
                args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, **CHILD
            )
            self.targets = tuple(targets)
            self.started = time.monotonic()
            self.message = "Starting video…"
            self.proc = proc
            threading.Thread(target=self._produce, args=(proc,), daemon=True).start()

    def _produce(self, proc):
        frames = 0
        try:
            with proc.stdout:
                while True:
                    frame = proc.stdout.read(FRAME_BYTES)
                    if len(frame) != FRAME_BYTES:
                        break
                    with self.lock:
                        if proc is not self.proc:
                            return
                        self.frame = frame
                        self.message = "Streaming from Orbit"
                    frames += 1
                    time.sleep(max(0, self.started + frames / 10 - time.monotonic()))
            ok = proc.wait(timeout=2) == 0 and frames
        except (OSError, subprocess.SubprocessError):
            ok = False
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
        with self.lock:
            if proc is self.proc:
                self.stop(
                    "Video ended. Returning to the saved scene."
                    if ok
                    else "Could not stream this video."
                )
