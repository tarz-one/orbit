"""Run Orbit's full test suite inside a fresh extraction, then launch the actual GUI."""
import os
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

import imageio_ffmpeg
from build import BUILD, ROOT, VERSION

with tempfile.TemporaryDirectory(prefix="Orbit preview ") as temp:
    with ZipFile(BUILD / f"Orbit-Studio-{VERSION}-Windows-x64.zip") as archive:
        archive.extractall(temp)
    app = Path(temp) / "Orbit Studio"
    env = dict(os.environ, PATH=str(Path(os.environ["SystemRoot"]) / "System32"),
               ORBIT_TEST_APP=str(app), ORBIT_FIXTURES=imageio_ffmpeg.get_ffmpeg_exe())
    subprocess.run([app / "runtime/python.exe", "-X", "utf8", "-B", "-m", "unittest",
                    "discover", "-s", ROOT / "tests", "-v"], cwd=temp, env=env,
                   check=True, timeout=180)
    subprocess.run([app / "Orbit Studio.exe", "--smoke"], cwd=temp,
                   env=env, check=True, timeout=60)
    print("Windows shell rendered the six modes and four workspace tabs.")
