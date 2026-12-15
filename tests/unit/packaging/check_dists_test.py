#!/usr/bin/env python3
"""Tests tools/ci/check_dists.py's licence check on made-up wheels: a wheel
holding the prism library (libprism.so, prism.dll or libprism.dylib in
<package>/bin/) must carry the library's licences; a wheel without the library
needs none.

usage: check_dists_test.py
"""
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/ci"))
import check_dists  # noqa: E402

LICENCES = [f"licenses/{name}" for name in check_dists.PRISM_LIBRARY_LICENSES]
# (name, files under the package folder, licences expected missing)
CASES = [
    ("Linux library with its licences", ["bin/libprism.so", *LICENCES], 0),
    ("Windows library with its licences", ["bin/prism.dll", *LICENCES], 0),
    ("macOS library without licences", ["bin/libprism.dylib"], len(LICENCES)),
    ("library with one licence", ["bin/libprism.so", LICENCES[0]], len(LICENCES) - 1),
    ("no library", ["bin/libtbb.so.12", "licenses/oneTBB-LICENSE.txt"], 0),
    ("library-like names", ["bin/libprism_usd.so", "bin/libprism.so.bak", "resources/libprism.so"], 0),
]


def main() -> int:
    failures = 0
    with tempfile.TemporaryDirectory() as folder:
        for index, (name, files, expected) in enumerate(CASES):
            wheel = Path(folder) / f"case{index}.whl"
            with zipfile.ZipFile(wheel, "w") as archive:
                for member in files:
                    archive.writestr(f"prismrt/{member}", b"x")
                archive.writestr("prismrt-1.0.0.dist-info/METADATA", "Name: prismrt\n")
            with zipfile.ZipFile(wheel) as archive:
                missing = check_dists.missing_library_licenses(archive.namelist())
            if len(missing) != expected:
                print(f"FAILED: {name}: {len(missing)} licence(s) missing, expected {expected}: {missing}")
                failures += 1
    if failures:
        return 1
    print(f"check_dists licence check: ok ({len(CASES)} cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
