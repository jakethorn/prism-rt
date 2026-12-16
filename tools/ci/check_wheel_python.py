#!/usr/bin/env python3
"""Fails if a library or module in the prismrt wheels links a version-specific Python.

    python tools/ci/check_wheel_python.py <wheel or folder of wheels>...

Every file of every wheel is read by its format, whatever the host: PE files
(.dll, .pyd, .exe) by their import tables, ELF files by their DT_NEEDED
entries (readelf), Mach-O files by their load commands and undefined Python
C API symbols (otool, nm). python3.dll, the stable ABI's, may be linked by
the extension modules only; python3XX.dll, any libpython, a versioned Python
framework and OpenUSD's Python parts fail
(tools/build_wheel.py check_no_versioned_python). Prints the number of
binaries read per wheel.
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import build_wheel  # noqa: E402


def dependencies(path: Path) -> list[str] | None:
    with open(path, "rb") as f:
        magic = f.read(4)
    if magic[:2] == b"MZ":
        return build_wheel.pe_imports(path)
    if magic == b"\x7fELF":
        import wheel_linux
        return wheel_linux.Dynamic(path).needed
    if magic in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca"):
        # The load commands, and a libpython entry for a library (not an
        # extension module) that leaves Python's C API symbols to the process,
        # as OpenUSD built with Python and undefined dynamic lookup does.
        linked = [line.split(" (compatibility")[0].strip()
                  for line in run("otool", "-L", str(path)).splitlines()[1:]]
        if not build_wheel.EXTENSION_MODULE.match(path.name) and any(
                re.match(r"^_(Py|_Py)[A-Za-z]", symbol) for symbol in run("nm", "-u", str(path)).split()):
            linked.append("libpython3 (undefined Python C API symbols)")
        return linked
    return None


def run(*command: str) -> str:
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    wheels = []
    for argument in map(Path, sys.argv[1:]):
        wheels += sorted(argument.glob("*.whl")) if argument.is_dir() else [argument]
    if not wheels:
        print("error: no wheels", file=sys.stderr)
        return 1
    for wheel in wheels:
        with tempfile.TemporaryDirectory() as directory:
            with zipfile.ZipFile(wheel) as archive:
                archive.extractall(directory)
            read = []

            def counted(path: Path) -> list[str] | None:
                linked = dependencies(path)
                if linked is not None:
                    read.append(path)
                return linked

            build_wheel.check_no_versioned_python(Path(directory), counted)
            print(f"{wheel.name}: {len(read)} binaries, none links a version-specific Python")
    return 0


if __name__ == "__main__":
    sys.exit(main())
