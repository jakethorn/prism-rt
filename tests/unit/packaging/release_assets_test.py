#!/usr/bin/env python3
"""Tests tools/ci/release_assets.py on made-up packages and wheels: the release
assets carry the version first, the wheel zips hold their platform's four
wheels in a folder of the zip's name, SHA256SUMS covers every other asset, and
a missing, extra or misnamed file fails.

usage: release_assets_test.py
"""
import hashlib
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/ci"))
import release_assets  # noqa: E402

VERSION = "1.2.3"


def populate(base: Path) -> tuple[Path, Path]:
    packages, wheels = base / "packages", base / "wheels"
    packages.mkdir()
    wheels.mkdir()
    for name in release_assets.PACKAGES:
        (packages / f"prismrt-{VERSION}-{name}").write_bytes(name.encode())
    for platform in release_assets.WHEEL_PLATFORMS.values():
        for distribution in release_assets.DISTRIBUTIONS:
            tag = "cp312-abi3" if distribution == "prismrt" else "py3-none"
            (wheels / f"{distribution}-{VERSION}-{tag}-{platform}.whl").write_bytes(platform.encode())
    return packages, wheels


def main() -> int:
    failures = []
    with tempfile.TemporaryDirectory() as directory:
        base = Path(directory)
        packages, wheels = populate(base)
        out = base / "assets"
        errors = release_assets.make(VERSION, packages, wheels, out)
        if errors:
            failures.append(f"valid input: {errors}")
        else:
            names = sorted(p.name for p in out.iterdir())
            expected = sorted([f"prismrt-{VERSION}-{n}" for n in release_assets.PACKAGES]
                              + [f"prismrt-{VERSION}-python-{n}.zip" for n in release_assets.WHEEL_PLATFORMS]
                              + [f"prismrt-{VERSION}-SHA256SUMS.txt"])
            if names != expected:
                failures.append(f"asset names {names}")
            bundle = out / f"prismrt-{VERSION}-python-linux-x86_64.zip"
            members = zipfile.ZipFile(bundle).namelist()
            if len(members) != 4 or any(not m.startswith(f"prismrt-{VERSION}-python-linux-x86_64/")
                                        or m.count("/") != 1 for m in members):
                failures.append(f"bundle members {members}")
            sums = (out / f"prismrt-{VERSION}-SHA256SUMS.txt").read_text().splitlines()
            listed = {line.split("  ")[1]: line.split("  ")[0] for line in sums}
            if sorted(listed) != [n for n in expected if not n.endswith("SHA256SUMS.txt")]:
                failures.append(f"SHA256SUMS lists {sorted(listed)}")
            for name, digest in listed.items():
                if hashlib.sha256((out / name).read_bytes()).hexdigest() != digest:
                    failures.append(f"SHA256SUMS: wrong digest for {name}")

        for case, change in (
                ("dev package", lambda p, w: (p / f"prismrt-{VERSION}-macos-arm64.tar.gz").rename(
                    p / f"prismrt-{VERSION}-dev-g1234567-macos-arm64.tar.gz")),
                ("missing wheel", lambda p, w: next(w.glob("prismrt_mdl-*win_amd64.whl")).unlink()),
                ("extra wheel", lambda p, w: (w / f"prismrt-{VERSION}-cp312-abi3-linux_x86_64.whl").write_bytes(b"")),
                ("old package name", lambda p, w: (p / f"prismrt-{VERSION}-windows-x86_64.zip").rename(
                    p / f"PrismRT-windows-x64-{VERSION}.zip"))):
            case_dir = base / case.replace(" ", "_")
            case_dir.mkdir()
            packages, wheels = populate(case_dir)
            change(packages, wheels)
            if not release_assets.make(VERSION, packages, wheels, case_dir / "assets"):
                failures.append(f"{case}: accepted")

    for failure in failures:
        print(f"FAIL: {failure}")
    if failures:
        return 1
    print("release assets: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
