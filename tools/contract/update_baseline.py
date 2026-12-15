"""Adds what the build has and the compatibility baselines lack
(tests/contract/*.json) and regenerates tests/contract/api_usage.cpp.

    python tools/contract/update_baseline.py --build build [--config RelWithDebInfo] [--kind cli ...]

New flags, settings, Python names and C++ declarations are added, and
compatible extensions (a new defaulted parameter, a new effect of a flag)
replace their entries. An entry that was removed or changed incompatibly is
refused: within 1.x that is a break (docs/site/versioning.md). For a major
version, --allow-break accepts every break, --allow-break KEY... only those.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import contract
import cpp_usage
from check import live_entries, locate


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default=str(contract.SOURCE / "build"), help="the CMake build directory")
    parser.add_argument("--config", default="RelWithDebInfo")
    parser.add_argument("--kind", action="append", choices=contract.KINDS, help="only these baselines")
    parser.add_argument("--allow-break", nargs="*", metavar="KEY",
                        help="accept removed or incompatible entries (all, or these keys): a major version only")
    args = parser.parse_args()
    tools = locate(Path(args.build), args.config)
    allowed = args.allow_break
    breaks_allowed = (lambda key: True) if allowed == [] else (lambda key: allowed is not None and key in allowed)
    status = 0
    for kind in args.kind or contract.KINDS:
        baseline = contract.load_baseline(kind)
        live, notes = live_entries(kind, tools, baseline)
        breaks, additions = contract.compare(kind, baseline, live)
        if kind == "cpp":
            breaks += contract.cpp_field_order(baseline, live)
        refused = [b for b in breaks if not breaks_allowed(b.split(": ", 1)[0])]
        for note in notes:
            print(f"{kind}: note: {note}")
        if refused:
            print(f"{kind}: refused, these are breaks of the 1.x contract (a major version only, --allow-break):")
            for line in refused:
                print(f"  {line}")
            status = 1
            continue
        merged = contract.merge(baseline, live, breaks_allowed)
        if kind == "cli":
            merged = {k: {f: v for f, v in e.items() if f not in ("ok", "error")} for k, e in merged.items()
                      if e.get("ok", True)}  # an accepted break drops its flag
        contract.write_baseline(kind, merged)
        for line in additions:
            print(f"{kind}: {line}")
        for line in breaks:
            print(f"{kind}: accepted break: {line}")
        print(f"{kind}: {len(merged)} entries ({len(additions)} added or extended)")
        if kind == "cpp":
            path = contract.BASELINES / "api_usage.cpp"
            path.write_text(cpp_usage.generate(merged), encoding="utf-8", newline="\n")
            print(f"cpp: wrote {path.relative_to(contract.SOURCE).as_posix()}")
    return status


if __name__ == "__main__":
    sys.exit(main())
