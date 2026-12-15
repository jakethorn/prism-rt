#!/usr/bin/env python3
"""Writes tools/licenses/Qt-third-party-notices.txt and the Qt LGPL/GPL texts.

    python3 tools/qt_third_party_notices.py [--version 6.7.2]

The packages with usdview ship Qt and Qt for Python (the PySide6 wheels) of
the version tools/deps.json names. Each Qt repository describes the
third-party code in its sources in qt_attribution.json files; this script
reads those of the repositories whose libraries and plug-ins the packages
keep (qtbase, qtsvg, qtimageformats, qtwayland, pyside-setup) at the
release tag from code.qt.io, and writes one plain-text notice: every
component (name, version, licence, copyright, where Qt uses it) followed by
the licence texts the attribution files name. It also copies qtbase's
LGPL-3.0 and GPL-3.0 texts. Only licence and attribution files are fetched.

The packagers check that the notice's first line names the PySide6 version
they ship, so a PySide6 update needs this script run again.
"""

from __future__ import annotations

import argparse
import json
import posixpath
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LICENSES = ROOT / "tools/licenses"
# (Qt repository on code.qt.io, its GitHub mirror for the file list, the
# source folders whose attribution files apply to the shipped binaries).
REPOSITORIES = (
    ("qt/qtbase", "qt/qtbase", ("src/",)),
    ("qt/qtsvg", "qt/qtsvg", ("src/",)),
    ("qt/qtimageformats", "qt/qtimageformats", ("src/",)),
    ("qt/qtwayland", "qt/qtwayland", ("src/",)),
    ("pyside/pyside-setup", "qtproject/pyside-pyside-setup", ("sources/shiboken6/", "sources/pyside6/")),
)


def fetch(url: str) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": "qt-third-party-notices"})
    with urllib.request.urlopen(request, timeout=120) as response:
        return response.read()


def plain(repository: str, path: str, tag: str) -> bytes:
    return fetch(f"https://code.qt.io/cgit/{repository}.git/plain/{path}?h={tag}")


def text_of(data: bytes) -> str:
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        text = data.decode("latin-1")
    # Trailing blanks dropped; the words are the source's.
    return "\n".join(line.rstrip() for line in text.replace("\r\n", "\n").rstrip().split("\n")) + "\n"


def as_list(value) -> list[str]:
    if not value:
        return []
    return [value] if isinstance(value, str) else list(value)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    deps = json.loads((ROOT / "tools/deps.json").read_text(encoding="utf-8"))
    parser.add_argument("--version", default=deps["python"]["packages"]["PySide6"],
                        help="the Qt and PySide6 version (default: tools/deps.json's PySide6)")
    args = parser.parse_args()
    tag = f"v{args.version}"

    components: list[tuple[str, dict, list[str]]] = []
    texts: dict[str, str] = {}  # "<repository>/<path>" -> licence text
    for repository, mirror, folders in REPOSITORIES:
        tree = json.loads(fetch(f"https://api.github.com/repos/{mirror}/git/trees/{tag}?recursive=1"))
        if tree.get("truncated"):
            raise SystemExit(f"the file list of {mirror} at {tag} is truncated")
        paths = {entry["path"] for entry in tree["tree"]}
        for path in sorted(p for p in paths if p.endswith("qt_attribution.json") and p.startswith(folders)):
            document = json.loads(plain(repository, path, tag).decode("utf-8"), strict=False)
            for entry in document if isinstance(document, list) else [document]:
                keys = []
                files = [posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
                         for name in as_list(entry.get("LicenseFiles")) + as_list(entry.get("LicenseFile"))]
                if not files:
                    # Entries without a licence file: the repository's
                    # LICENSES/<SPDX id>.txt of each id in the expression.
                    expression = entry.get("LicenseId", "").replace("(", " ").replace(")", " ")
                    files = [f"LICENSES/{token}.txt" for token in expression.split()
                             if token not in ("AND", "OR", "WITH") and f"LICENSES/{token}.txt" in paths]
                for file in files:
                    if file not in paths:
                        raise SystemExit(f"{repository} {path} names a missing licence file {file}")
                    key = f"{repository.split('/')[-1]}/{file}"
                    if key not in texts:
                        texts[key] = text_of(plain(repository, file, tag))
                    keys.append(key)
                where = f"{repository.split('/')[-1]}/{posixpath.dirname(path)}"
                components.append((where, entry, keys))
        if repository == "qt/qtbase":
            for spdx, name in (("LGPL-3.0-only", "Qt-LGPL-3.0.txt"), ("GPL-3.0-only", "Qt-GPL-3.0.txt")):
                (LICENSES / name).write_text(text_of(plain(repository, f"LICENSES/{spdx}.txt", tag)),
                                             encoding="utf-8", newline="\n")

    # Identical texts (the same licence in several repositories) are printed once.
    numbers: dict[str, int] = {}
    unique: list[str] = []
    for key in sorted(texts):
        if texts[key] in unique:
            numbers[key] = unique.index(texts[key]) + 1
        else:
            unique.append(texts[key])
            numbers[key] = len(unique)
    sources = {}
    for key in sorted(texts):
        sources.setdefault(numbers[key], []).append(key)

    out = [f"Third-party code in Qt {args.version} and Qt for Python {args.version}", "=" * 72, "",
           "Qt and Qt for Python incorporate code from other projects under their own",
           "licences. This file lists the components that the attribution files",
           "(qt_attribution.json) of the Qt sources tagged v" + args.version + " name for the",
           "repositories whose libraries and plug-ins this package ships: qtbase, qtsvg,",
           "qtimageformats, qtwayland (Linux) and pyside-setup. Some apply only to",
           "other platforms or to Qt libraries and plug-ins the package leaves out, or",
           "only when Qt is configured to use them; they are all listed. The licence",
           "texts follow the list, numbered.", ""]
    for where, entry, keys in components:
        out.append("-" * 72)
        out.append(entry.get("Name", "(unnamed)") + (f" {entry['Version']}" if entry.get("Version") else ""))
        out.append(f"  Source: {where}")
        if entry.get("QtUsage"):
            out.append(f"  Usage: {' '.join(entry['QtUsage'].split())}")
        if entry.get("Homepage"):
            out.append(f"  Homepage: {entry['Homepage']}")
        out.append(f"  Licence: {entry.get('License', '')} ({entry.get('LicenseId', '')})")
        for line in as_list(entry.get("Copyright")):
            for part in line.splitlines():
                out.append(f"  {part.rstrip()}")
        if keys:
            out.append("  Licence text: " + ", ".join(f"[{numbers[k]}]" for k in keys))
        out.append("")
    out += ["=" * 72, "Licence texts", "=" * 72, ""]
    for number, text in enumerate(unique, start=1):
        out.append(f"[{number}] " + ", ".join(sources[number]))
        out.append("-" * 72)
        out.append(text)
    (LICENSES / "Qt-third-party-notices.txt").write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"{len(components)} components, {len(unique)} licence texts")
    return 0


if __name__ == "__main__":
    sys.exit(main())
