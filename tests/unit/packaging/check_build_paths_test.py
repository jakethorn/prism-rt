#!/usr/bin/env python3
"""Tests check_build_paths.py on made-up binaries: a forbidden folder is found as a whole path
component (ASCII and UTF-16, either slash style, any case) and not inside longer names, such as
the toolchain's /builddir/build or a symbol's bridge/build.cpp beside a build tree named /build.

usage: check_build_paths_test.py
"""
import contextlib
import io
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_build_paths  # noqa: E402

# (name, bytes in the binary, forbidden prefixes, expected to be found)
CASES = [
    ("source file", b"\0/build/src/scene.cpp\0", ["/build"], True),
    ("folder alone", b"\0/build\0", ["/build"], True),
    ("run path entry", b"\0$ORIGIN:/build/lib\0", ["/build"], True),
    ("other case", b"\0/BUILD/lib\0", ["/build"], True),
    ("UTF-16", "\0/build/src/a.cpp\0".encode("utf-16-le"), ["/build"], True),
    ("backslashes", b"\0\\work\\prism\\src\\a.cpp\0", ["/work/prism"], True),
    ("hidden folder", b"\0/var/lib/builder/.cache\0", ["/var/lib/builder"], True),
    ("toolchain tree", b"signed]/builddir/build/BUILD/gcc-14/obj-x86_64-redhat-linux/\0", ["/build"], False),
    ("symbol", b"a/bridge/build.cpp_Walk__Prototype_snapshot\0", ["/build"], False),
    ("longer folder", b"\0/build-linux/lib\0", ["/build"], False),
    ("UTF-16 longer name", "\0/builddir/x\0".encode("utf-16-le"), ["/build"], False),
]


def found(data, prefixes, folder):
    binary = os.path.join(folder, "binary")
    roots = os.path.join(folder, "roots.txt")
    with open(binary, "wb") as handle:
        handle.write(data)
    with open(roots, "w", encoding="utf-8") as handle:
        handle.write("\n".join(prefixes) + "\n")
    with contextlib.redirect_stdout(io.StringIO()):
        return check_build_paths.check(roots, [binary], None) != 0


def main():
    failures = 0
    with tempfile.TemporaryDirectory() as folder:
        for name, data, prefixes, expected in CASES:
            result = found(data, prefixes, folder)
            if result != expected:
                print(f"FAILED: {name}: {'found' if result else 'not found'}, expected "
                      f"{'found' if expected else 'not found'}")
                failures += 1
    if failures:
        return 1
    print(f"{len(CASES)} cases passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
