"""Checks the build against the compatibility baselines (tests/contract/):
every baseline entry must still exist and be compatible; new entries are
reported, not failures. CTest runs it per surface (label contract).

    python tools/contract/check.py --kind cli|settings|python|cpp|usage
        [--build DIR] [--config CONFIG] [--dump EXE] [--cli EXE] [--package DIR] [--pxr DIR]

--kind usage checks that tests/contract/api_usage.cpp is the one the C++
baseline generates (the build compiles it).
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

import contract
import cpp_usage


def locate(build: Path, config: str, dump: str | None = None, cli: str | None = None,
           package: str | None = None, pxr: str | None = None) -> dict:
    exe = ".exe" if os.name == "nt" else ""
    candidates = [build / config, build, build / "bin" / config, build / "bin"]

    def find(name, sub=None):
        for base in ([build / sub / config, build / sub] if sub else []) + candidates:
            if (base / (name + exe)).exists():
                return str(base / (name + exe))
        return None

    return {
        "dump": dump or find("prism_hydra_scene_bridge_test", "hydra/plugin"),
        "cli": cli or find("PrismRT"),
        "package": package or (str(build / "python") if (build / "python" / "prismrt").exists() else None),
        "pxr": pxr or os.environ.get("PRISM_TEST_PXR"),
        "python": sys.executable,
    }


def live_entries(kind: str, tools: dict, baseline: dict) -> tuple[dict, list[str]]:
    if kind == "cpp":
        return contract.live_cpp(), []
    if kind == "python":
        if not tools["package"]:
            raise RuntimeError("no prismrt package in the build (configure with PRISM_BUILD_PYTHON=ON)")
        return contract.live_python(tools["python"], tools["package"], tools["pxr"]), []
    if not tools["dump"]:
        raise RuntimeError("prism_hydra_scene_bridge_test not found in the build (PRISM_BUILD_HYDRA=ON)")
    if kind == "settings":
        return contract.live_settings(tools["dump"], baseline), []
    if not tools["cli"]:
        raise RuntimeError("PrismRT not found in the build")
    return contract.live_cli(tools["dump"], baseline, *contract.help_flags(tools["cli"]))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--kind", required=True, choices=contract.KINDS + ("usage",))
    parser.add_argument("--build", default=str(contract.SOURCE / "build"))
    parser.add_argument("--config", default="RelWithDebInfo")
    parser.add_argument("--dump", help="prism_hydra_scene_bridge_test (contract-dump)")
    parser.add_argument("--cli", help="PrismRT")
    parser.add_argument("--package", help="the directory holding the prismrt package")
    parser.add_argument("--pxr", help="USD's Python bindings")
    args = parser.parse_args()
    baseline = contract.load_baseline("cpp" if args.kind == "usage" else args.kind)
    if not baseline:
        print(f"no baseline for {args.kind} in tests/contract/ (tools/contract/update_baseline.py writes it)")
        return 1
    if args.kind == "usage":
        expected = cpp_usage.generate(baseline)
        actual = (contract.BASELINES / "api_usage.cpp").read_text(encoding="utf-8").replace("\r\n", "\n")
        if actual != expected:
            print("tests/contract/api_usage.cpp is not the one cpp_api.json generates: "
                  "run tools/contract/update_baseline.py --kind cpp")
            return 1
        print("contract usage: ok")
        return 0
    tools = locate(Path(args.build), args.config, args.dump, args.cli, args.package, args.pxr)
    live, notes = live_entries(args.kind, tools, baseline)
    breaks, additions = contract.compare(args.kind, baseline, live)
    if args.kind == "cpp":
        breaks += contract.cpp_field_order(baseline, live)
    for note in notes:
        print(f"note: {note}")
    if additions:
        print(f"{len(additions)} additions not in the baseline yet (allowed; "
              "tools/contract/update_baseline.py records them):")
        for line in additions:
            print(f"  + {line}")
    if breaks:
        print(f"{len(breaks)} breaks of the 1.x compatibility contract (docs/site/versioning.md):")
        for line in breaks:
            print(f"  - {line}")
        return 1
    print(f"contract {args.kind}: ok ({len(baseline)} entries)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as error:  # noqa: BLE001 - a failed check, with the reason
        print(f"contract check failed: {error}")
        sys.exit(1)
