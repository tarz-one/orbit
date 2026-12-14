"""Exercise the installed Windows app with developer tools removed from PATH."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import imageio_ffmpeg
from build import ROOT

app = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="Orbit preview ") as temp:
    env = dict(os.environ, PATH=str(Path(os.environ["SystemRoot"]) / "System32"),
               ORBIT_TEST_APP=str(app), ORBIT_FIXTURES=imageio_ffmpeg.get_ffmpeg_exe())
    subprocess.run([app / "runtime/python.exe", "-X", "utf8", "-B", "-m", "unittest",
                    "discover", "-s", ROOT / "tests", "-v"], cwd=temp, env=env,
                   check=True, timeout=180)
    subprocess.run([app / "Orbit Studio.exe", "--smoke"], cwd=temp,
                   env=env, check=True, timeout=60)
    print("Installed Windows shell rendered the six modes, five workspace tabs and an offline-compatible Fireflies sketch in the gallery.")
