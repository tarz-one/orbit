"""Fetch only the interpreter sources. No QuickJS host modules or file APIs."""
from hashlib import sha256
from pathlib import Path
from urllib.request import urlopen
from zipfile import ZipFile

VERSION = "0.14.0"
URL = f"https://codeload.github.com/quickjs-ng/quickjs/zip/refs/tags/v{VERSION}"
DIGEST = "e636bfa5ce3e871f41578afa0ef02d0d990799c4f48ed3115950de93151ceb06"


def prepare_js(build, destination):
    archive = build / f"quickjs-{VERSION}.zip"
    if not archive.exists():
        with urlopen(URL, timeout=90) as response:
            data = response.read()
        if sha256(data).hexdigest() != DIGEST:
            raise ValueError("QuickJS-NG archive failed verification")
        archive.write_bytes(data)
    if sha256(archive.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("QuickJS-NG checksum mismatch")
    destination.mkdir(parents=True, exist_ok=True)
    with ZipFile(archive) as src:
        for item in src.namelist():
            name = Path(item)
            if len(name.parts) != 2 or not (name.suffix == ".h" or name.name in (
                "dtoa.c", "quickjs.c", "libregexp.c", "libunicode.c", "LICENSE"
            )):
                continue
            data = src.read(item)
            if name.name == "quickjs.c":
                # Xtensa defines int32_t as long. Match the engine's pointer types.
                for declaration in (b"new_line_num, new_col_num, line_num, col_num, pc, v, ret;",
                                    b"radix, flags;", b"remainingElementsCount;", b"is_zero, index;"):
                    data = data.replace(b"int " + declaration, b"int32_t " + declaration)
                data = b"#define __STDC_NO_ATOMICS__ 1\n#define NDEBUG 1\n" + data
            (destination / name.name).write_bytes(data)
    api = (Path(__file__).parent / "bridge/device-api.js").read_text()
    (destination / "orbit_api.h").write_text(
        '#pragma once\nstatic const char orbitApi[] = R"ORBIT(' + api + ')ORBIT";\n'
    )
