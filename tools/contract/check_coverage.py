"""Checks the settings coverage table (tests/contract/setting_coverage.json)
against the build: every `prism:` key, every field of the settings structures
of include/prism/, every Python attribute of their classes and every CLI flag
is in the table, with its counterparts in the other front ends or the reason
it has none; and docs/settings_reference.md is the page the table generates.

    python tools/contract/check_coverage.py [--build DIR] [--config CONFIG] [--dump EXE] [--cli EXE]
        [--package DIR] [--pxr DIR] [--write-docs]

Without a built tool a name list comes from the baselines of tests/contract/
(the dump and the CLI need a build; the Python package needs PRISM_BUILD_PYTHON).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import contract
import coverage
from check import locate

TABLE = contract.BASELINES / "setting_coverage.json"
PAGE = contract.SOURCE / "docs" / "settings_reference.md"


def live_names(tools: dict, baseline_python: bool = False) -> tuple[dict, list[str]]:
    notes = []
    headers = "\n".join(p.read_text(encoding="utf-8", errors="replace") for p in sorted((contract.SOURCE / "include" / "prism").glob("*.h")))
    cpp = contract.live_cpp()
    if tools["dump"]:
        keys = {d["key"] for d in contract.dump_settings(tools["dump"])}
    else:
        notes.append("settings: the baseline (no prism_hydra_scene_bridge_test in the build)")
        keys = set(contract.load_baseline("settings"))
    if tools["cli"]:
        flags = set(contract.help_flags(tools["cli"])[0])
    else:
        notes.append("CLI flags: the baseline (no PrismRT in the build)")
        flags = {e["flag"] for e in contract.load_baseline("cli").values() if e["flag"]} | contract.COMMANDS
    if tools["package"]:
        python = contract.live_python(tools["python"], tools["package"], tools["pxr"])
    elif baseline_python:
        notes.append("Python: the baseline (--baseline-python)")
        python = contract.load_baseline("python")
    else:
        notes.append("Python: not checked (no prismrt package in the build)")
        python = None
    return {"cli": flags | contract.COMMANDS, "keys": keys, "cpp": cpp, "python": python, "headers": headers}, notes


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default=str(contract.SOURCE / "build"))
    parser.add_argument("--config", default="RelWithDebInfo")
    parser.add_argument("--dump")
    parser.add_argument("--cli")
    parser.add_argument("--package")
    parser.add_argument("--pxr")
    parser.add_argument("--baseline-python", action="store_true",
                        help="check the Python names against tests/contract/python_api.json when no package is built")
    parser.add_argument("--write-docs", action="store_true", help="write docs/settings_reference.md from the table")
    args = parser.parse_args()
    table = coverage.load(TABLE)
    page = coverage.render_markdown(table)
    if args.write_docs:
        PAGE.write_text(page, encoding="utf-8", newline="\n")
        print(f"wrote {PAGE}")
    tools = locate(Path(args.build), args.config, args.dump, args.cli, args.package, args.pxr)
    live, notes = live_names(tools, args.baseline_python)
    problems = coverage.check(table, live)
    current = PAGE.read_text(encoding="utf-8").replace("\r\n", "\n") if PAGE.exists() else ""
    if current != page:
        problems.append("docs/settings_reference.md is not the page the table generates "
                        "(python tools/contract/check_coverage.py --write-docs)")
    for note in notes:
        print(f"note: {note}")
    if problems:
        print(f"{len(problems)} problems in the settings coverage table:")
        for line in problems:
            print(f"  - {line}")
        return 1
    rows = table["settings"]
    gaps = sum(len(r.get("gap") or {}) for r in rows)
    print(f"settings coverage: ok ({len(rows)} settings, {gaps} gaps)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as error:  # noqa: BLE001 - a failed check, with the reason
        print(f"settings coverage check failed: {error}")
        sys.exit(1)
