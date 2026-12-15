#!/usr/bin/env python3
"""Fails when a shipped binary embeds a path of the build machine.

usage: check_build_paths.py [--macho] <forbidden-prefix-file> <binary>...

The first argument is a text file with one forbidden path prefix per line (the source tree, the
build tree, the dependency prefixes, the user's home folder). Each is searched in the binaries as
ASCII and UTF-16 text, with both slash styles and ignoring case, as whole path components: a match
next to a letter, digit, '_', '.' or '-' is part of another name (a build tree /build is not in
/builddir/build or bridge/build.cpp), as tools/build_wheels_manylinux.sh scans its packages.

--macho reads each Mach-O binary as the macOS wheel and packages ship it (tools/wheel_macos.py): a
copy without its run paths, which they replace, and stripped of its debug and local symbols, whose
debug map names the object files of the build tree.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile


def variants(prefix):
    prefix = prefix.strip().rstrip("/\\")
    if not prefix:
        return
    forward = prefix.replace("\\", "/")
    yield forward
    yield forward.replace("/", "\\")


# The characters of a name: a prefix next to one is part of a longer name, not the folder.
NAME_CHARACTER = rb"[A-Za-z0-9_.\-]"


def patterns(text):
    """The ASCII and UTF-16 patterns of a prefix, matched as whole path components."""
    ascii_text = re.escape(text.encode("ascii", "ignore"))
    utf16_text = re.escape(text.encode("utf-16-le"))
    return (re.compile(rb"(?<!" + NAME_CHARACTER + rb")" + ascii_text + rb"(?!" + NAME_CHARACTER + rb")", re.I),
            re.compile(rb"(?<!" + NAME_CHARACTER + rb"\x00)" + utf16_text + rb"(?!" + NAME_CHARACTER + rb"\x00)",
                       re.I))


def as_shipped(path, folder):
    """A copy of a Mach-O binary without its run paths and with its debug and local symbols
    stripped (strip -x, as tools/wheel_macos.py strips)."""
    copy = os.path.join(folder, f"{len(os.listdir(folder))}_{os.path.basename(path)}")
    shutil.copyfile(path, copy)
    commands = subprocess.run(["otool", "-l", copy], capture_output=True, text=True, check=True).stdout
    lines = [line.strip() for line in commands.splitlines()]
    for index, line in enumerate(lines):
        if line == "cmd LC_RPATH":
            rpath = next(l for l in lines[index + 1:] if l.startswith("path ")).split()[1]
            subprocess.run(["install_name_tool", "-delete_rpath", rpath, copy], capture_output=True, check=True)
    subprocess.run(["strip", "-x", copy], capture_output=True, check=True)
    return copy


def main():
    args = sys.argv[1:]
    macho = args[:1] == ["--macho"]
    if macho:
        args = args[1:]
    if len(args) < 2:
        print(__doc__)
        return 2
    with tempfile.TemporaryDirectory() as folder:
        return check(args[0], args[1:], folder if macho else None)


def check(prefix_file, binaries, macho_folder):
    with open(prefix_file, encoding="utf-8") as handle:
        prefixes = sorted({v for line in handle for v in variants(line)})
    needles = [(text, pattern) for text in prefixes for pattern in patterns(text)]
    failures = 0
    for path in binaries:
        with open(as_shipped(path, macho_folder) if macho_folder else path, "rb") as handle:
            data = handle.read()
        for text, pattern in needles:
            match = pattern.search(data)
            if match:
                start = max(0, match.start() - 8)
                context = data[start:match.end() + 60].replace(b"\0", b"")
                print(f"{os.path.basename(path)}: embeds '{text}': "
                      f"{ascii(context.decode('latin-1'))}")
                failures += 1
                break
    if failures:
        print(f"{failures} binaries embed build-machine paths")
        return 1
    print(f"{len(binaries)} binaries free of build-machine paths")
    return 0


if __name__ == "__main__":
    sys.exit(main())
