"""build_wheel.py and the macOS/Linux package scripts refuse a build configured with
PRISM_EMBED_BUILD_PATHS on (the default), on every platform, before they check their tools or read
anything else; build_wheel.py --allow-build-paths (the development-build test wheels) skips the check."""

import subprocess
import sys
import tempfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[3] / "tools"
MESSAGE = "configure with -DPRISM_EMBED_BUILD_PATHS=OFF"


def run(script: str, build: Path, *extra: str) -> subprocess.CompletedProcess:
    command = [sys.executable, str(TOOLS / script), "--build-dir", str(build), *extra]
    if script == "package_macos.py":
        command += ["--site-packages", str(build)]
    return subprocess.run(command, capture_output=True, text=True)


def main() -> int:
    # The guard runs before the platform and tool checks, so each script is checked on every host.
    scripts = ["build_wheel.py", "package_macos.py", "package_linux.py"]
    failures = []
    with tempfile.TemporaryDirectory() as folder:
        for value in (None, "ON", "OFF"):
            build = Path(folder) / f"build-{value}"
            build.mkdir()
            line = "" if value is None else f"PRISM_EMBED_BUILD_PATHS:BOOL={value}\n"
            (build / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Release\n" + line, encoding="utf-8")
            for script in scripts:
                result = run(script, build)
                refused = result.returncode != 0 and MESSAGE in result.stderr + result.stdout
                if refused != (value != "OFF"):
                    failures.append(f"{script} with PRISM_EMBED_BUILD_PATHS={value}: rc {result.returncode}, "
                                    f"{(result.stderr or result.stdout).strip().splitlines()[-1:]}")
            if value != "OFF":
                result = run("build_wheel.py", build, "--allow-build-paths")
                if MESSAGE in result.stderr + result.stdout:
                    failures.append(f"build_wheel.py --allow-build-paths with PRISM_EMBED_BUILD_PATHS={value}: refused")
    for failure in failures:
        print("FAIL:", failure)
    if not failures:
        print("embed build paths guard: ok")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
