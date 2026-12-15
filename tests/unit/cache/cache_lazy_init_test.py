"""The persistent caches start on first use (docs/cache_internals.md).

Importing the Python package, loading the Hydra plugin, PrismRT --version,
--help and --list-devices, and constructing a Renderer and a Scene touch
no cache folder: no folder or file is made, no lock taken, nothing trimmed
and the older layout stays. The first render then removes the older layout
as before.

Every process runs with the platform's default cache in a scratch folder
(XDG_CACHE_HOME, HOME, LOCALAPPDATA and TMPDIR point into it;
PRISM_CACHE_DIR is unset), seeded with files of the older flat layout and a
file of the user's own.

    cache_lazy_init_test.py <PrismRT> <python package dir> <pxr python dir>
                            <prism_hydra_render or "-"> <scene.usda> <work dir>
"""

import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

PRISMRT, PACKAGE, PXR_PYTHON, HYDRA_RENDER, SCENE, WORK = sys.argv[1:7]
WORK = Path(WORK)
failures = []


def prism_base(scratch):
    """The platform's per-user PrismRT folder inside `scratch`."""
    if sys.platform == "win32":
        return scratch / "localappdata" / "PrismRT"
    if sys.platform == "darwin":
        return scratch / "home" / "Library" / "Caches" / "PrismRT"
    return scratch / "xdg" / "PrismRT"


# The temporary folder a crashed run with the caches off left behind
# (<pid>-<start ticks>, a process id nothing uses): the first use removes it.
DEAD_TEMPORARY = Path("tmp") / "PrismRT-nocache" / "2147483000-1"


def seed(scratch):
    if scratch.exists():
        shutil.rmtree(scratch)
    for folder in ("xdg", "home", "localappdata", "tmp"):
        (scratch / folder).mkdir(parents=True)
    base = prism_base(scratch)
    files = {
        scratch / DEAD_TEMPORARY / "left.bin": b"left over",
        base / "cache" / "materials" / "a.mdl": b"mdl 1.0;\n",
        base / "vulkan" / "p.bin": b"pipeline",
        base / "cache" / "k.tx.exr": b"texture",
        base / "cache" / "materials" / "user" / "notes.txt": b"the user's own file\n",
    }
    for path, data in files.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def manifest(scratch):
    """Every folder (with its modification time, which a file made and
    removed again changes) and every file (with its digest and modification
    time) below `scratch`."""
    entries = []
    for root, folders, files in os.walk(scratch):
        root = Path(root)
        for name in folders:
            path = root / name
            entries.append(("d", path.relative_to(scratch).as_posix(), "", path.stat().st_mtime_ns))
        for name in files:
            path = root / name
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            entries.append(("f", path.relative_to(scratch).as_posix(), digest, path.stat().st_mtime_ns))
    return sorted(entries)


def environment(scratch):
    env = dict(os.environ)
    for name in ("PRISM_CACHE_DIR", "PRISM_CACHE"):
        env.pop(name, None)
    env["XDG_CACHE_HOME"] = str(scratch / "xdg")
    env["HOME"] = str(scratch / "home")
    env["LOCALAPPDATA"] = str(scratch / "localappdata")
    env["TMPDIR"] = env["TMP"] = env["TEMP"] = str(scratch / "tmp")
    env["PYTHONPATH"] = os.pathsep.join(p for p in (PACKAGE, PXR_PYTHON, env.get("PYTHONPATH", "")) if p)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env["PRISM_DISABLE_VULKAN"] = "1"
    return env


def run(name, command, scratch, expect_success=True):
    result = subprocess.run(command, env=environment(scratch), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace", timeout=300)
    if expect_success and result.returncode != 0:
        failures.append(f"{name}: exit code {result.returncode}\n{result.stdout[-2000:]}")
    return result


def python(code):
    return [sys.executable, "-c", code]


def check_untouched(name, command, expect_success=True):
    scratch = WORK / name
    seed(scratch)
    before = manifest(scratch)
    run(name, command, scratch, expect_success)
    after = manifest(scratch)
    if before != after:
        added = sorted(set(after) - set(before))
        removed = sorted(set(before) - set(after))
        failures.append(f"{name}: the scratch cache tree changed\n  added: {added}\n  removed: {removed}")
    else:
        print(f"{name}: untouched")


check_untouched("import", python("import prismrt, prismrt._prism, prismrt._prism_usd"))
check_untouched("version", [PRISMRT, "--version"])
check_untouched("help", [PRISMRT, "--help"])
check_untouched("list_devices", [PRISMRT, "--list-devices"])
check_untouched("renderer_scene", python(
    "import prismrt\n"
    "renderer = prismrt.Renderer(disable_vulkan=True)\n"
    "scene = renderer.create_scene()\n"
    "session = renderer.create_session(scene)\n"
    "del session, scene, renderer\n"))
check_untouched("hydra_plugin", python(
    "from pxr import Plug, Tf\n"
    "plugin = Plug.Registry().GetPluginWithName('hdPrism')\n"
    "assert plugin, 'hdPrism is not registered'\n"
    "plugin.Load()\n"
    "assert plugin.isLoaded\n"
    "assert Plug.Registry().GetPluginForType(Tf.Type.FindByName('HdPrismRendererPlugin'))\n"))
if HYDRA_RENDER != "-":
    # The usage message: no scene, no render.
    check_untouched("hydra_render_usage", [HYDRA_RENDER], expect_success=False)

# The first render removes the older layout and starts the stores.
scratch = WORK / "first_render"
seed(scratch)
base = prism_base(scratch)
run("first_render", [PRISMRT, "--scene", SCENE, "--camera", "/World/Camera", "--output",
                     str(WORK / "first_render.exr"), "--device", "cpu", "--width", "32", "--height", "24",
                     "--spp", "1", "--adaptive-threshold", "0"], scratch)
for gone in (base / "cache" / "materials", base / "vulkan", scratch / DEAD_TEMPORARY):
    if gone.exists():
        failures.append(f"first_render: {gone.relative_to(scratch)} was not removed")
for made in (base / "cache" / "v2", base / "v2"):
    if not (made / ".lock").is_file():
        failures.append(f"first_render: no store at {made.relative_to(scratch)}")

if failures:
    for failure in failures:
        print("FAILED " + failure)
    sys.exit(1)
shutil.rmtree(WORK, ignore_errors=True)
print("cache lazy init: ok")
