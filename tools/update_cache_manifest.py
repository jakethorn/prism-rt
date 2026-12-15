#!/usr/bin/env python3
"""Refreshes tests/unit/cache/cache_formats.manifest (docs/cache_internals.md, "Format versions").

The manifest records, for every `// PRISM_CACHE_FORMAT(<id>) begin/end`
region in src/, the hash of its code and the version (src/cache/cache_formats.h)
it was reviewed with. tests/unit/cache/cache_format.cpp fails when a region's code no
longer matches. This script writes the new hashes, but accepts a changed
region only when the version of its cache was raised since the manifest was
written, or with --unchanged-format when the change leaves every stored
entry as it was (a refactoring, a comment-free reformat).

    python tools/update_cache_manifest.py [--unchanged-format] [--check]
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "tests" / "unit" / "cache" / "cache_formats.manifest"
HEADER = ROOT / "src" / "cache" / "cache_formats.h"
MARKER = re.compile(r"^// PRISM_CACHE_FORMAT\(([^)]*)\)\s*(begin|end)\s*$")


def versions():
    text = HEADER.read_text(encoding="utf-8")
    return {m.group(1): int(m.group(2)) for m in re.finditer(r"X\((k\w+),\s*(\d+),", text)}


def regions():
    """id -> (hash, [files]) in the order the test reads them: sorted paths."""
    found = {}
    files = sorted((p for p in (ROOT / "src").rglob("*") if p.suffix in (".h", ".cpp", ".mm")),
                   key=lambda p: p.relative_to(ROOT).as_posix())
    for path in files:
        name = path.relative_to(ROOT).as_posix()
        open_id = None
        for number, line in enumerate(path.read_bytes().decode("utf-8").replace("\r\n", "\n").split("\n"), 1):
            text = line.strip(" \t\r")
            m = MARKER.match(text)
            if m:
                if m.group(2) == "begin":
                    if open_id:
                        sys.exit(f"{name}:{number}: region {open_id} is not closed")
                    open_id = m.group(1)
                    entry = found.setdefault(open_id, [14695981039346656037, []])
                    entry[1].append(name)
                else:
                    if open_id != m.group(1):
                        sys.exit(f"{name}:{number}: end of {m.group(1)} without its begin")
                    open_id = None
                continue
            if not open_id or not text or text.startswith("//"):
                continue
            h = found[open_id][0]
            for byte in text.encode("utf-8") + b"\n":
                h = ((h ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
            found[open_id][0] = h
        if open_id:
            sys.exit(f"{name}: region {open_id} is not closed")
    return {k: (f"{v[0]:016x}", v[1]) for k, v in found.items()}


# Which format constant numbers which region.
CONSTANTS = {
    "textures.content-key": "kTextures",
    "materials.shared-document": "kMaterials",
    "materials.hydra-document": "kMaterials",
    "materials.resource-record": "kMaterials",
    "materials.udim-record": "kMaterials",
    "materials.generated-file": "kGeneratedMdlFile",
    "materials.generated-key": "kGeneratedMdlKey",
    "shaders.spirv": "kShaders",
    "shaders.gpu-programs": "kGpuPrograms",
    "shaders.gpu-structure": "kGpuStructure",
    "shaders.gpu-link-units": "kGpuLinkUnits",
    "cache.layout": "kCacheLayout",
    "cache.session-manifest": "kSessionManifest",
    "cache.usage-index": "kUsageIndex",
}


def read_manifest():
    entries = {}
    if MANIFEST.exists():
        for line in MANIFEST.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if line and not line.startswith("#"):
                id_, constant, version, digest = line.split()
                entries[id_] = (constant, int(version), digest)
    return entries


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--unchanged-format", action="store_true",
                        help="accept changed regions without a raised version")
    parser.add_argument("--check", action="store_true", help="only report")
    args = parser.parse_args()

    current = versions()
    found = regions()
    old = read_manifest()
    problems = []
    new = {}
    for id_, (digest, files) in sorted(found.items()):
        constant = CONSTANTS.get(id_)
        if not constant:
            problems.append(f"{id_}: add it to CONSTANTS in this script (which version numbers it?)")
            continue
        if constant not in current:
            problems.append(f"{id_}: {constant} is not defined in cache_formats.h")
            continue
        version = current[constant]
        before = old.get(id_)
        if before and before[2] != digest and version <= before[1] and not args.unchanged_format:
            problems.append(f"{id_} ({', '.join(files)}) changed but {constant} is still {version}: raise it in "
                            f"src/cache/cache_formats.h, or pass --unchanged-format if every stored entry stays valid")
            continue
        new[id_] = (constant, version, digest)
    for id_ in old:
        if id_ not in found:
            print(f"removing {id_} (no source marks it)")
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    if args.check:
        print("manifest is current" if new == old else "manifest differs")
        return 0 if new == old else 1
    lines = ["# Generated by tools/update_cache_manifest.py; tests/unit/cache/cache_format.cpp checks it.",
             "# id  version-constant  version  hash-of-the-region's-code"]
    lines += [f"{id_} {c} {v} {d}" for id_, (c, v, d) in sorted(new.items())]
    # LF, as the repository stores text (.gitattributes): the same bytes on every OS.
    MANIFEST.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
    print(f"wrote {MANIFEST.relative_to(ROOT)} ({len(new)} regions)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
