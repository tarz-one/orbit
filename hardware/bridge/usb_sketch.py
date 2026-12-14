"""Direct USB transport for a single display. Approval stays on the glass."""
from hashlib import sha256
import secrets
import time


def query(wire, expected_mac, command="ORBIT SKETCH"):
    result = wire.ask(command)
    if result.get("mac") != expected_mac:
        raise ValueError("The USB display changed. Select it again.")
    if result.get("firmware", 0) < 12 or "sketch" not in result:
        raise ValueError("Update this display to the USB sketch build.")
    if not result.get("ok"):
        raise ValueError("USB transfer interrupted. Check setup mode and try again.")
    return result


def offer(wire, expected_mac, source):
    data = source.encode("utf-8")
    if not 0 < len(data) <= 16384 or b"\x00" in data:
        raise ValueError("Choose a non-empty UTF-8 sketch up to 16 KB.")
    digest = sha256(data).hexdigest()
    state = query(wire, expected_mac)
    if state.get("setup") or state["sketch"].split(",")[0] in ("confirm", "testing"):
        raise ValueError("Finish Wi-Fi setup or the previous install first.")
    query(wire, expected_mac, f"ORBIT SKETCH BEGIN {len(data)} {digest}")
    # Every line, including the offset and newline, fits the 108-byte USB parser.
    for offset in range(0, len(data), 40):
        chunk = data[offset:offset+40]
        ack = query(wire, expected_mac, f"ORBIT SKETCH DATA {offset} {chunk.hex()}")
        if ack.get("offset") != offset + len(chunk):
            raise ValueError("USB chunk was not acknowledged.")
    query(wire, expected_mac, "ORBIT SKETCH SAVE " + digest)
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        state = query(wire, expected_mac)
        phase, _, returned = state["sketch"].partition(",")
        if returned == digest and phase == "confirm":
            return digest
        if returned == digest and phase in ("failed", "storage"):
            break
        time.sleep(0.12)
    raise ValueError("The display did not acknowledge the sketch.")


def control(wire, action, data):
    """Re-check board identity on every open, including after USB re-enumeration."""
    try:
        board = wire.ask("ORBIT STATE")
    except ValueError:
        raise ValueError("No Orbit response. Check the cable and flash the correct model in Displays.") from None
    if board.get("firmware", 0) < 12:
        raise ValueError("Flash the firmware bundled with Studio 0.13.1 or later in Displays.")
    mac = board["mac"]
    device = sha256(mac.encode("ascii")).hexdigest()[:24]
    if data.get("device") != device and (action != "status" or "device" in data):
        raise ValueError("The USB display changed. Check the connection again.")
    if action == "install":
        source = data.get("source")
        if not isinstance(source, str) or not source.strip() or len(source.encode()) > 16350:
            raise ValueError("Choose a sketch up to 16,350 UTF-8 bytes.")
        # Each offer gets a fresh approval code, even when reinstalling the same program.
        digest = offer(wire, mac, "// Orbit " + secrets.token_hex(8) + "\n" + source)
        return dict(device=device, phase="confirm", id=digest)
    report = query(wire, mac)
    phase, _, digest = report["sketch"].partition(",")
    if action == "setup" and not report["setup"]:
        if phase in ("confirm", "testing"):
            raise ValueError("Finish the sketch install first.")
        query(wire, mac, "ORBIT SETUP")
        for _ in range(20):
            time.sleep(0.25)
            report = query(wire, mac)
            if report["setup"]:
                break
        else:
            raise ValueError("Setup did not open. Check the display and retry.")
    return dict(device=device, phase=phase, id=digest, setup=bool(report["setup"]),
                firmware=board["firmware"], panel=board.get("panel", ""))


def main():
    import argparse
    from pathlib import Path
    from orbit_canvas import Wire

    parser = argparse.ArgumentParser(description="Test one USB-connected Orbit display.")
    parser.add_argument("port", help="Orbit serial port, e.g. COM5 or /dev/cu.usbmodem101")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--setup", action="store_true", help="Open Wi-Fi setup on the display")
    action.add_argument("--install", type=Path, help="Send a UTF-8 sketch for approval")
    args = parser.parse_args()
    try:
        with Wire(args.port) as wire:
            board = wire.ask("ORBIT STATE")
            mac = board["mac"]
            if board.get("firmware", 0) < 12:
                parser.error("This board needs a firmware build with USB sketch support.")
            report = query(wire, mac)
            print(f"Orbit USB · {mac[-4:].upper()} · {board.get('panel')} · firmware {board['firmware']}")
            if args.setup:
                query(wire, mac, "ORBIT SETUP")
                for _ in range(20):
                    if query(wire, mac)["setup"]:
                        print("Follow the Wi-Fi setup instructions on the display.")
                        return
                    time.sleep(0.25)
                parser.error("The board did not enter setup.")
            elif args.install:
                if args.install.stat().st_size > 16384:
                    parser.error("Sketches must fit in 16 KB.")
                digest = offer(wire, mac, args.install.read_bytes().decode("utf-8"))
                print(f"Match {digest[:6]} on the display. Tap the center within 45 seconds to save.", flush=True)
                deadline = time.monotonic() + 55
                while time.monotonic() < deadline:
                    report = query(wire, mac)
                    phase, _, current = report["sketch"].partition(",")
                    if current != digest:
                        parser.error("Install canceled or the display restarted.")
                    if phase == "running":
                        print("Sketch running. Hold the glass for three seconds to exit.")
                        return
                    if phase not in ("confirm", "testing"):
                        parser.error(f"Install stopped at {phase} ({report.get('stage', 'unknown')}).")
                    time.sleep(0.4)
                parser.error("No installation result. Check display status.")
            else:
                print("Wi-Fi setup open" if report["setup"] else report["sketch"].partition(",")[0])
    except (OSError, ValueError, KeyError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
