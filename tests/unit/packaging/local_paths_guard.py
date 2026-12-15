"""build_wheel.check_no_local_paths refuses a staged package that names the staging or the build
folder, and matches a folder only as a whole path component: a short build folder such as /build
must not match the relative tools/build_wheel.py or a toolchain's /builddir/build/BUILD."""

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from build_wheel import check_no_local_paths  # noqa: E402

CASES = [
    # (file contents, should the check refuse it)
    (b"Written by tools/build_wheel.py for the package.\n", False),
    (b"\0GCC: (GNU) /builddir/build/BUILD/gcc-14.2.1/libgcc/crtstuff.c\0", False),
    (b"see /build-tools and /build.log and /builds/x\n", False),
    (b"\0/build/src/prism/scene.cpp\0", True),
    (b'BUILD_DIR = "/build"\n', True),
    (b"/build\n", True),
    (b"STAGE/lib/libprism.so\0", True),
]


def refused(root: Path, folders) -> bool:
    try:
        check_no_local_paths(root, folders, "package")
    except SystemExit:
        return True
    return False


def main() -> int:
    failures = []
    with tempfile.TemporaryDirectory() as folder:
        stage = Path(folder) / "package"
        for index, (contents, expected) in enumerate(CASES):
            if stage.exists():
                for path in stage.iterdir():
                    path.unlink()
            else:
                stage.mkdir()
            (stage / "file.bin").write_bytes(contents.replace(b"STAGE", str(stage).encode()))
            if refused(stage, (stage, Path("/build"))) != expected:
                failures.append(f"case {index} {contents!r}: expected {'refused' if expected else 'accepted'}")
    for failure in failures:
        print(failure)
    if failures:
        return 1
    print("local paths guard: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
