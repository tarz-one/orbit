"""Package reviewed sources and previews as inert data. No remote fetches."""
import base64
import json
from pathlib import Path
import re
import sys


def bundle():
    root = Path(__file__).resolve().parents[1] / "gallery"
    entries = json.loads((root / "gallery.json").read_text(encoding="utf-8"))
    ids = {"draft"}
    for entry in entries:
        name, key = entry["file"], entry["id"]
        if key in ids or not all(re.fullmatch("[a-z][a-z0-9-]{0,48}", x) for x in (key, name)):
            raise ValueError("Invalid or duplicate gallery entry")
        ids.add(key)
        code = (root / (name + ".js")).read_bytes()
        if len(code) > (16350 if entry["standalone"] else 65536):
            raise ValueError("Sketch exceeds size limit")
        entry["source"] = code.decode("utf-8")
        entry["preview"] = base64.b64encode((root / (name + ".png")).read_bytes()).decode()
    return json.dumps(entries, ensure_ascii=True).replace("<", "\\u003c")


if __name__ == "__main__":
    Path(sys.argv[1]).write_text(bundle(), encoding="utf-8")
