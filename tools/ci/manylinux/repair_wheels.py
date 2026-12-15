"""auditwheel for the split prismrt wheels in the manylinux image.

    python3 repair_wheels.py <dist> <wheelhouse> [<abi3audit>]

The four wheels of one build (tools/build_wheel.py --split) already carry
every library they need, relinked with $ORIGIN run paths, and reach each
other's libraries through run paths across site-packages (prismrt/bin ->
prismrt_core/bin, ...). auditwheel looks at one wheel at a time, so each
wheel is repaired with the libraries its companions hold excluded
(--exclude): nothing is grafted twice, and the policy check (glibc,
libstdc++ and the other symbol versions manylinux_2_28 allows) covers every
library in the wheel. A split wheel alone is "linux_x86_64" to `auditwheel
show` (its companions' libraries are external to it), so the proof is the
installed closure: the four repaired wheels unpacked into one tree, as pip
installs them into site-packages, packed as one wheel and shown; it must be
manylinux_2_28 by itself. Each repaired wheel is shown too, for the log.
Fails when a wheel cannot get the manylinux_2_28 tag, when the repair grafted
a library (everything should already be in the wheels), when the closure is
not manylinux_2_28, or when the tags are not the stable ABI's: prismrt
cp312-abi3 and its companions, which hold no extension module, py3-none.
With <abi3audit> (the command), prismrt's extension modules are audited
against the stable ABI of CPython 3.12 (the tag's): any symbol outside it,
or added in a later version, fails.
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

PLATFORM = "manylinux_2_28_x86_64"
ABI_TAG = "cp312-abi3"
COMPANION_TAG = "py3-none"
ELF = b"\x7fELF"


def elf_files(wheel: Path, unpacked: Path) -> list[Path]:
    with zipfile.ZipFile(wheel) as archive:
        archive.extractall(unpacked)
    found = []
    for path in sorted(unpacked.rglob("*")):
        if path.is_file() and not path.is_symlink():
            with open(path, "rb") as f:
                if f.read(4) == ELF:
                    found.append(path)
    return found


def run(command: list[str], env: dict[str, str]) -> str:
    print("$ " + " ".join(command), flush=True)
    completed = subprocess.run(command, env=env, capture_output=True, text=True)
    output = completed.stdout + completed.stderr
    print(output, flush=True)
    if completed.returncode != 0:
        raise SystemExit(f"failed ({completed.returncode}): {' '.join(command)}")
    return output


def main() -> int:
    dist, wheelhouse = Path(sys.argv[1]), Path(sys.argv[2])
    abi3audit = sys.argv[3] if len(sys.argv) > 3 else None
    wheels = sorted(dist.glob("prismrt*.whl"))
    if len(wheels) != 4:
        raise SystemExit(f"expected the four split wheels in {dist}, found {[w.name for w in wheels]}")
    wheelhouse.mkdir(parents=True, exist_ok=True)
    env = {k: v for k, v in os.environ.items() if k != "LD_LIBRARY_PATH"}
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        files = {wheel: elf_files(wheel, root / wheel.stem) for wheel in wheels}
        repaired = {}
        for wheel in wheels:
            others = sorted({f.name for other, names in files.items() if other != wheel for f in names})
            excludes = [argument for name in others for argument in ("--exclude", name)]
            before = set(wheelhouse.glob("*.whl"))
            run(["auditwheel", "repair", "--plat", PLATFORM, "--only-plat", "-w", str(wheelhouse),
                 *excludes, str(wheel)], env)
            new = sorted(set(wheelhouse.glob("*.whl")) - before)
            if len(new) != 1 or PLATFORM not in new[0].name:
                raise SystemExit(f"no {PLATFORM} wheel from {wheel.name}: {[n.name for n in new]}")
            with zipfile.ZipFile(new[0]) as archive:
                grafted = sorted({n.split("/")[0] for n in archive.namelist() if n.split("/")[0].endswith(".libs")})
            if grafted:
                raise SystemExit(f"auditwheel grafted libraries into {new[0].name} ({grafted}): "
                                 "they belong in the wheels")
            repaired[wheel] = new[0]
        # The closure: prismrt's metadata with every package's files (the
        # companions' dist-info left out), packed by `wheel pack`.
        closure = root / "closure"
        for result in sorted(repaired.values()):
            with zipfile.ZipFile(result) as archive:
                for name in archive.namelist():
                    top = name.split("/")[0]
                    if top.endswith(".dist-info") and not top.startswith("prismrt-"):
                        continue
                    archive.extract(name, closure)
        packed = root / "packed"
        packed.mkdir()
        run(["wheel", "pack", "-d", str(packed), str(closure)], env)
        merged = next(packed.glob("*.whl"))
        output = run(["auditwheel", "show", str(merged)], env)
        if f'platform tag: "{PLATFORM}"' not in " ".join(output.split()):
            raise SystemExit(f"the four wheels installed together are not {PLATFORM}")
    for result in sorted(repaired.values()):
        tag = ABI_TAG if result.name.startswith("prismrt-") else COMPANION_TAG
        if not result.name.endswith(f"-{tag}-{PLATFORM}.whl"):
            raise SystemExit(f"{result.name}: expected the tag {tag}-{PLATFORM}")
        run(["auditwheel", "show", str(result)], env)
    # The extension modules belong in the package itself, where import finds them.
    prismrt = next(r for r in repaired.values() if r.name.startswith("prismrt-"))
    with zipfile.ZipFile(prismrt) as archive:
        modules = sorted(n for n in archive.namelist() if n.endswith(".abi3.so"))
    if modules != ["prismrt/_prism.abi3.so", "prismrt/_prism_usd.abi3.so"]:
        raise SystemExit(f"{prismrt.name}: expected prismrt/_prism.abi3.so and _prism_usd.abi3.so, found {modules}")
    if abi3audit:
        run([abi3audit, "--strict", "--verbose", str(prismrt)], env)
    for result in sorted(repaired.values()):
        print(f"{result.name}: {result.stat().st_size / 2**20:.1f} MiB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
