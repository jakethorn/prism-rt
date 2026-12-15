#!/usr/bin/env python3
"""Checks that PE binaries name their PDB by file name only.

Usage: check_pdb_names.py <binary>...

Reads the CodeView record of each binary's debug directory. The PDB name must
not contain a directory, a drive or a percent sign (an unexpanded linker macro).
"""
import struct
import sys


def pdb_name(path):
    with open(path, "rb") as f:
        data = f.read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    optsize = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    dd = opt + (112 if magic == 0x20B else 96)
    rva, size = struct.unpack_from("<II", data, dd + 6 * 8)
    sections = []
    sec = opt + optsize
    for i in range(nsec):
        vsize, vaddr, rsize, raddr = struct.unpack_from("<IIII", data, sec + i * 40 + 8)
        sections.append((vaddr, max(vsize, rsize), raddr))

    def to_offset(r):
        for vaddr, n, raddr in sections:
            if vaddr <= r < vaddr + n:
                return r - vaddr + raddr
        raise ValueError("RVA outside the sections")

    base = to_offset(rva)
    names = []
    for i in range(size // 28):
        e = base + i * 28
        kind, data_size, _, ptr = struct.unpack_from("<IIII", data, e + 12)
        if kind != 2:
            continue
        if data[ptr:ptr + 4] != b"RSDS":
            continue
        raw = data[ptr + 24:ptr + data_size]
        names.append(raw.split(b"\0", 1)[0].decode("utf-8", "replace"))
    return names


def main(paths):
    bad = 0
    for path in paths:
        names = pdb_name(path)
        if not names:
            print(f"{path}: no PDB reference")
            bad += 1
            continue
        for name in names:
            ok = not any(c in name for c in "%:\/")
            print(f"{path}: {name}" + ("" if ok else "  <-- not a plain file name"))
            bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
