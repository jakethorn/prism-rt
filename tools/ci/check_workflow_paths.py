#!/usr/bin/env python3
"""Fails on hard-coded drive letters and user-home paths in the CI files.

    python3 tools/ci/check_workflow_paths.py [--root DIR]

Scans .github/ and tools/ci/ for a Windows drive letter followed by a slash
and for the user-home roots of macOS and Linux. CI locations come from the runner instead
(runner.temp, github.workspace, RUNNER_TEMP, GITHUB_WORKSPACE) and reach the
scripts as arguments. An exception goes in ALLOWED below with its reason.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

# A drive letter not part of a longer word or URL scheme ("https://").
PATTERNS = [
    ("drive path", re.compile(r"(?<![A-Za-z0-9])[A-Za-z]:[\\/]")),
    ("user home path", re.compile(r"/(?:Users|home)/")),
]

# (file suffix, text that must be on the line, reason). Keep this short.
ALLOWED: list[tuple[str, str, str]] = []

SCANNED = (".github", "tools/ci")
SELF = "tools/ci/check_workflow_paths.py"
TEXT_SUFFIXES = {".yml", ".yaml", ".ps1", ".sh", ".py", ".md", ".json", ".txt", ""}


def allowed(rel: str, line: str) -> bool:
    return any(rel.endswith(f) and text in line for f, text, _ in ALLOWED)


def scan(root: Path) -> list[str]:
    hits = []
    for top in SCANNED:
        for path in sorted((root / top).rglob("*")):
            rel = path.relative_to(root).as_posix()
            if not path.is_file() or rel == SELF:
                continue
            if path.suffix.lower() not in TEXT_SUFFIXES and path.name != "Containerfile":
                continue
            try:
                text = path.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                continue
            for number, line in enumerate(text.splitlines(), 1):
                for what, pattern in PATTERNS:
                    if pattern.search(line) and not allowed(rel, line):
                        hits.append(f"{rel}:{number}: {what}: {line.strip()}")
    return hits


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    hits = scan(parser.parse_args().root)
    for hit in hits:
        print(hit, file=sys.stderr)
    if hits:
        print(f"error: {len(hits)} hard-coded path(s); derive them from the runner", file=sys.stderr)
        return 1
    print("no hard-coded paths in the CI files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
