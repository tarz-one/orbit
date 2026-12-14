"""Feed the Usage meter the percentage of free space on your home drive."""
import json
from pathlib import Path
import shutil
import time
from urllib.request import Request, urlopen


def update():
    disk = shutil.disk_usage(Path.home())
    percent = round(100 * disk.free / disk.total)
    body = {"data": {"value": percent, "label": "DISK FREE"}}
    request = Request(
        "http://127.0.0.1:18766/studio/sketch/data",
        data=json.dumps(body).encode(),
        headers={"Content-Type": "application/json", "X-Orbit-Studio": "1"},
    )
    with urlopen(request, timeout=3) as response:
        response.read()
    print(f"Disk free {percent}%")


if __name__ == "__main__":
    try:
        while True:
            update()
            time.sleep(30)
    except KeyboardInterrupt:
        pass
    except OSError:
        raise SystemExit("Open Orbit Studio, then run this script again.")
