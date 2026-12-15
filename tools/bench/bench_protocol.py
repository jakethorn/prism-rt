"""Times GPU render variants of a fixed scene list with the same protocol on
every machine, so results from different platforms can be compared.

    python tools/bench/bench_protocol.py --prismrt <PrismRT> --compare <prism_compare_images>
        --materialx-resources <MaterialX resources> --out <dir> [--rounds 5]
        [--scenes cornell,udim] [--variants mk,mc,mc_pt] [--alt-prismrt <PrismRT>]

Two builds compare in one run: --alt-prismrt names the second, and a variant
named <variant>@alt renders with it (mc,mc@alt: the same settings on both).

Run it in the environment the renderer needs (prism_env.sh on Linux and
macOS, the build's environment on Windows); it changes only the variables a
variant sets and PRISM_CACHE_DIR.

Protocol:
- Every scene has a fixed resolution, sample count, seed and camera
  (SCENES); adaptive sampling and the denoiser are off.
- Every (scene, variant) gets a fresh cache directory, and one untimed
  warm-up render that compiles into it. The timed rounds reuse that cache.
- The timed renders alternate the variants within each round, so slow
  drifts (clocks, temperature, other load) affect every variant alike.
- Every render records the GPU time the renderer measures with timestamps
  (PRISM_GPU_VERBOSE), the dispatch count, the process wall time and the
  render time the renderer reports. It also records the GPU model, driver,
  clocks, temperature, power and utilisation before and after the render
  (nvidia-smi, when present), and the CPU load.
- Every image is compared with the warm-up image of the scene's reference
  variant (the first variant given), and with the same variant's warm-up
  image (`exact` is 1 when they are bit-identical).
- All rows go to <out>/bench.csv; logs and images stay beside it.

Close other GPU and CPU work before a run: the CSV keeps the load and clocks
so that a disturbed round can be recognised, not corrected.
"""
import argparse
import csv
import datetime
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# name: (scene arguments, width, height, samples). Paths starting with "@" are
# under --materialx-resources; "%" marks a scene generated into <out>/scenes.
SCENES = {
    "cornell": (["--scene", "assets/scenes/CornellBox.usda", "--camera", "/World/Camera"], 1024, 1024, 256),
    "udim": (["--scene", "tests/gpu/fixtures/udim/udim_tiles.usda", "--camera", "/World/Camera"], 1024, 1024, 256),
    "texcoord_sets": (["--scene", "tests/hydra/fixtures/texcoord_sets.usda", "--camera", "/World/Camera"],
                      1024, 1024, 256),
    "nested_glass": (["--scene", "tests/hydra/fixtures/nested_glass_in_water.usda", "--camera", "/World/Camera"],
                     1024, 1024, 256),
    "coverage": (["--scene", "tests/gpu/fixtures/material_coverage_gallery.usda", "--camera", "/World/Camera"],
                 1024, 1024, 256),
    "spheres": (["--scene", "tests/gltf/metal_rough_spheres.gltf", "--env", "tests/gltf/studio_env.hdr",
                 "--camera-position", "0,0,12", "--camera-target", "0,0,0", "--vfov", "30"], 960, 480, 256),
    "prune": (["--scene", "tests/gpu/fixtures/prune_gallery.usda", "--camera", "/World/Camera"],
              1024, 1024, 256),
    "chess": (["--scene", "@Geometry/chess_set.glb", "--camera-position", "0,0.0844979,1.52898",
               "--camera-target", "0,0.0844979,0", "--vfov", "40"], 1024, 1024, 256),
    "heavy": (["--scene", "%heavy.usda", "--camera", "/World/Camera"], 1024, 1024, 64),
}
# Material divergence scenes (divergence_scenes.py).
DIVERGENCE = [f"{pair}_{layout}" for pair in ("same", "cross") for layout in ("A", "B", "half", "check")]
for name in DIVERGENCE:
    SCENES[name] = (["--scene", f"%{name}.gltf", "--env", "tests/gltf/studio_env.hdr", "--camera-position", "0,0,12",
                     "--camera-target", "0,0,0", "--vfov", "30"], 960, 480, 256)

# name: environment. MDL programs: mk (compute megakernel), mc (callable
# shaders), with persistent threads forced on (_pt) or off (_npt), and callables
# with several samples per trace launch (_sb, as the megakernel; _sb16 with a
# 1 s dispatch target instead of 30 ms, so up to 16 samples per launch). Class
# compiled MDL in the megakernel: u (no parameter folded), f (bools, enums and
# floats 0 or 1 folded), fc (f and black or white colours), i (every parameter
# folded); fc_c and i_c are fc and i in callable shaders,
# s folds by the scene's plan (--plans, <scene>.plan of smart_fold_plan.py),
# o by the plan that keeps one program per class (<scene>.one.plan, --one-program). Builds without PRISM_MDL_FOLD, or without a value of it, render u
# (the CSV keeps the "Folded" counts the renderer prints).
VARIANTS = {
    "mk": {"PRISM_VULKAN_CALLABLES": "0"},
    "mk_npt": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_VULKAN_PERSISTENT_THREADS": "0"},
    "mc": {"PRISM_VULKAN_CALLABLES": "1"},
    "mc_pt": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_VULKAN_PERSISTENT_THREADS": "1"},
    "mc_sb": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_VULKAN_CALLABLE_SAMPLE_BATCHES": "1"},
    "mc_pt_sb": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_VULKAN_PERSISTENT_THREADS": "1",
                 "PRISM_VULKAN_CALLABLE_SAMPLE_BATCHES": "1"},
    "mc_sb16": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_VULKAN_CALLABLE_SAMPLE_BATCHES": "1",
                "PRISM_GPU_BATCH_TARGET_MS": "1000"},
    "u": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class"},
    "f": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "f"},
    "fc": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "fc"},
    "i": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "i"},
    "s": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "s"},
    "o": {"PRISM_VULKAN_CALLABLES": "0", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "s"},
    "fc_c": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "fc"},
    "i_c": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_MDL_COMPILE_MODE": "class", "PRISM_MDL_FOLD": "i"},
    "mc_rf0": {"PRISM_VULKAN_CALLABLES": "1", "PRISM_VULKAN_REORDER": "0"},
    "mc_1l": {"PRISM_VULKAN_CALLABLES": "1"},
}
# Render arguments of a variant beyond the scene's: mc_1l chooses one light per
# vertex (a different estimator: its images compare with another _1l variant).
VARIANT_ARGUMENTS = {"mc_1l": ["--light-selection", "spatial"]}
# A variant name with the suffix @alt runs the same variant with --alt-prismrt.
ALT = "@alt"


def base_variant(name):
    return name[:-len(ALT)] if name.endswith(ALT) else name
# Variables a variant may set: cleared from the inherited environment so that
# only the variant's own values apply.
CONTROLLED = sorted({k for v in VARIANTS.values() for k in v} | {"PRISM_CACHE_DIR", "PRISM_GPU_SAMPLE_BATCH"})

COMMON = ["--adaptive-threshold", "0", "--seed", "1", "--denoise", "none", "--device", "vulkan", "--no-progress"]

GPU_FIELDS = ["clocks.sm", "clocks.mem", "temperature.gpu", "power.draw", "utilization.gpu", "pstate"]

COLUMNS = ["time", "host", "os", "gpu", "driver", "commit", "scene", "variant", "round", "exit", "samples",
           "gpu_seconds", "dispatches", "render_seconds", "wall_seconds", "load_seconds", "kernel",
           "folded", "nrmse_ref", "mean_ref", "exact_self", "cpu_load_before", "cpu_load_after"] + \
          [f"{p}_{f.replace('.', '_')}" for p in ("before", "after") for f in GPU_FIELDS] + ["log"]


# Start and end of every nvidia-smi call (<out>/nvidia_smi.log), to match against
# messages in the kernel log.
SMI_LOG = None


def log_smi(event):
    if SMI_LOG:
        with SMI_LOG.open("a") as log:
            log.write(f"{datetime.datetime.now().isoformat(timespec='microseconds')} {event}\n")


def nvidia_smi(fields):
    tool = shutil.which("nvidia-smi")
    if not tool:
        return [""] * len(fields)
    log_smi("start")
    try:
        out = subprocess.run([tool, f"--query-gpu={','.join(fields)}", "--format=csv,noheader,nounits"],
                             capture_output=True, text=True, timeout=20).stdout.splitlines()
        values = [v.strip() for v in out[0].split(",")] if out else []
        return values + [""] * (len(fields) - len(values))
    except (OSError, subprocess.SubprocessError):
        return [""] * len(fields)
    finally:
        log_smi("end")


def cpu_load():
    """The 1-minute load average divided by the core count (Linux, macOS), or
    the processor time in use as a fraction (Windows, through typeperf)."""
    if hasattr(os, "getloadavg"):
        return f"{os.getloadavg()[0] / (os.cpu_count() or 1):.3f}"
    try:
        out = subprocess.run(["typeperf", r"\Processor(_Total)\% Processor Time", "-sc", "1"],
                             capture_output=True, text=True, timeout=20).stdout
        values = re.findall(r'"[^"]*","([0-9.]+)"', out)
        return f"{float(values[-1]) / 100:.3f}" if values else ""
    except (OSError, subprocess.SubprocessError, ValueError):
        return ""


def commit_of(prismrt):
    """The commit PrismRT reports (--version), else that of the checkout its build is in."""
    try:
        out = subprocess.run([str(prismrt), "--version"], capture_output=True, text=True, timeout=120).stdout
        found = re.search(r"^commit: (\S+)", out, re.M)
        if found:
            return found.group(1).rstrip(",")
    except (OSError, subprocess.SubprocessError):
        pass
    try:
        return "checkout " + subprocess.run(["git", "-C", str(Path(prismrt).resolve().parent), "rev-parse", "--short=8", "HEAD"],
                                            capture_output=True, text=True, timeout=60).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return ""


def scene_arguments(name, args):
    scene, width, height, samples = SCENES[name]
    resolved = []
    for value in scene:
        if value.startswith("@"):
            value = str(Path(args.materialx_resources) / value[1:])
        elif value.startswith("%"):
            value = str(Path(args.out) / "scenes" / value[1:])
        elif value.endswith((".usda", ".usd", ".gltf", ".glb", ".obj", ".hdr", ".exr")):
            value = str(ROOT / value)
        resolved.append(value)
    return resolved + ["--width", str(width), "--height", str(height), "--spp", str(args.spp or samples)]


def compare(tool, reference, image, exact=False):
    """(nrmse, relative mean luminance error) of `image` against `reference`,
    or the exactness (1 or 0) when `exact`."""
    if not tool or not reference.is_file() or not image.is_file():
        return ("", "") if not exact else ""
    command = [str(tool), str(reference), str(image)] + (["--exact"] if exact else ["--tolerance", "1"])
    out = subprocess.run(command, capture_output=True, text=True)
    if exact:
        return "1" if out.returncode == 0 else "0"
    found = re.search(r"Normalized RMSE: ([0-9.eE+-]+); relative mean luminance error: ([0-9.eE+-]+)",
                      out.stdout + out.stderr)
    return (found.group(1), found.group(2)) if found else ("", "")


def wrapped(command, args):
    """The render command, memory-capped where systemd is available (Linux)."""
    if args.memory_cap and sys.platform.startswith("linux") and shutil.which("systemd-run"):
        return ["systemd-run", "--user", "--scope", "-q", "-p", f"MemoryMax={args.memory_cap}",
                "-p", "MemorySwapMax=0"] + command
    return command


def render(args, scene, variant, label, out):
    tag = f"{scene}_{variant}"
    image = out / "images" / f"{tag}_{label}.exr"
    log = out / "logs" / f"{tag}_{label}.log"
    env = {k: v for k, v in os.environ.items() if k not in CONTROLLED}
    env.update(VARIANTS[base_variant(variant)])
    env["PRISM_CACHE_DIR"] = str(out / "caches" / tag)
    env["PRISM_GPU_VERBOSE"] = "1"
    if base_variant(variant) in ("s", "o"):
        suffix = ".one.plan" if base_variant(variant) == "o" else ".plan"
        env["PRISM_SMART_FOLD_PLAN"] = str((args.plans / f"{scene}{suffix}").resolve())
    prismrt = args.alt_prismrt if variant.endswith(ALT) else args.prismrt
    command = wrapped([str(prismrt)] + scene_arguments(scene, args) + COMMON +
                      VARIANT_ARGUMENTS.get(base_variant(variant), []) + ["--output", str(image)], args)
    row = {"scene": scene, "variant": variant, "round": label, "log": str(log.relative_to(out)),
           "commit": args.commits[prismrt]}
    row["cpu_load_before"] = cpu_load()
    for field, value in zip(GPU_FIELDS, nvidia_smi(GPU_FIELDS)):
        row[f"before_{field.replace('.', '_')}"] = value
    start = time.perf_counter()
    try:
        with open(log, "w", encoding="utf-8") as handle:
            code = subprocess.run(command, env=env, stdout=handle, stderr=subprocess.STDOUT,
                                  timeout=args.timeout).returncode
    except subprocess.TimeoutExpired:
        code = "timeout"
    row["wall_seconds"] = f"{time.perf_counter() - start:.3f}"
    for field, value in zip(GPU_FIELDS, nvidia_smi(GPU_FIELDS)):
        row[f"after_{field.replace('.', '_')}"] = value
    row["cpu_load_after"] = cpu_load()
    row["exit"] = str(code)
    text = log.read_text(encoding="utf-8", errors="replace")
    if found := re.findall(r"(\d+) samples, GPU ([0-9.]+) s(?:, (\d+) dispatches)?", text):
        row["samples"], row["gpu_seconds"], row["dispatches"] = found[-1]
    # A render the device could not do is finished by the CPU with exit code 0:
    # its image and times are not the variant's.
    if code == 0 and ("rendering it with the CPU device" in text or not row.get("gpu_seconds")):
        row["exit"] = "cpu-fallback"
    if found := re.findall(r'"loadSeconds":([0-9.eE+-]+),"renderSeconds":([0-9.eE+-]+)', text):
        row["load_seconds"], row["render_seconds"] = found[-1]
    kernel = re.findall(r"compiling the GPU kernel \(([^)]*)\)|(callable shaders[^\n]*)", text)
    row["kernel"] = next(("".join(k) for k in kernel), "")[:120]
    row["folded"] = ";".join(re.findall(r"Folded (\d+ of \d+)", text))
    return row, image


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--prismrt", required=True, type=Path, help="the PrismRT executable")
    parser.add_argument("--alt-prismrt", type=Path, help="a second PrismRT, for variants named <variant>@alt")
    parser.add_argument("--compare", type=Path, help="prism_compare_images (image checks skipped without it)")
    parser.add_argument("--materialx-resources", help="MaterialX's resources directory (chess, heavy)")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--plans", type=Path, help="directory of the s variant's fold plans")
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--scenes", default=",".join(n for n in SCENES if n not in DIVERGENCE))
    parser.add_argument("--variants", default="mk,mk_npt,mc,mc_pt,mc_sb,mc_pt_sb,mc_sb16,sk,sc,u,f,fc,i",
                        help=f"comma-separated, the first is the image reference; known: {','.join(VARIANTS)}")
    parser.add_argument("--spp", type=int, help="override every scene's sample count (not for comparisons)")
    parser.add_argument("--timeout", type=int, default=900, help="seconds per render")
    parser.add_argument("--memory-cap", default="8G", help="systemd-run MemoryMax on Linux ('' turns it off)")
    args = parser.parse_args()
    scenes, variants = args.scenes.split(","), args.variants.split(",")
    for name in scenes:
        if name not in SCENES:
            parser.error(f"unknown scene {name}")
    for name in variants:
        if base_variant(name) not in VARIANTS:
            parser.error(f"unknown variant {name}")
        if base_variant(name) in ("s", "o") and not args.plans:
            parser.error(f"{name} needs --plans")
        if name.endswith(ALT) and not args.alt_prismrt:
            parser.error(f"{name} needs --alt-prismrt")
    failures = []
    out = args.out.resolve()
    global SMI_LOG
    SMI_LOG = out / "nvidia_smi.log"
    for sub in ("images", "logs", "caches", "scenes"):
        (out / sub).mkdir(parents=True, exist_ok=True)
    if any(name in ("chess", "heavy") for name in scenes) and not args.materialx_resources:
        parser.error("chess and heavy need --materialx-resources")
    if any(name in DIVERGENCE for name in scenes):
        subprocess.run([sys.executable, str(ROOT / "tools/bench/divergence_scenes.py"),
                        str(ROOT / "tests/gltf/metal_rough_spheres.gltf"), str(out / "scenes")], check=True)
    if "heavy" in scenes:
        subprocess.run([sys.executable, str(ROOT / "tools/bench/material_route_scenes.py"),
                        str(Path(args.materialx_resources) / "Materials"), str(out / "scenes")], check=True)

    gpu, driver = nvidia_smi(["name", "driver_version"])
    common = {"host": platform.node(), "os": f"{platform.system()} {platform.release()}", "gpu": gpu,
              "driver": driver}
    args.commits = {args.prismrt: commit_of(args.prismrt)}
    if args.alt_prismrt:
        args.commits[args.alt_prismrt] = commit_of(args.alt_prismrt)
    csv_path = out / "bench.csv"
    new = not csv_path.exists()
    with open(csv_path, "a", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=COLUMNS)
        if new:
            writer.writeheader()

        def record(row, image, scene, variant):
            reference = out / "images" / f"{scene}_{variants[0]}_warm.exr"
            row["nrmse_ref"], row["mean_ref"] = compare(args.compare, reference, image)
            if row["round"] != "warm":
                row["exact_self"] = compare(args.compare, out / "images" / f"{scene}_{variant}_warm.exr", image,
                                            exact=True)
            row.update(common, time=datetime.datetime.now().isoformat(timespec="seconds"))
            writer.writerow(row)
            if row["exit"] != "0":
                failures.append(f"{scene} {variant} {row['round']}: {row['exit']}")
            handle.flush()
            print(f"{scene:14} {variant:7} {row['round']:5} exit {row['exit']:>3}  GPU {row.get('gpu_seconds', ''):>8} s"
                  f"  wall {row['wall_seconds']:>8} s  nrmse {row['nrmse_ref']}", flush=True)

        for scene in scenes:
            # Fresh caches: every (scene, variant) compiles once, untimed.
            for variant in variants:
                shutil.rmtree(out / "caches" / f"{scene}_{variant}", ignore_errors=True)
            for variant in variants:
                row, image = render(args, scene, variant, "warm", out)
                record(row, image, scene, variant)
            for r in range(1, args.rounds + 1):
                order = variants if r % 2 else list(reversed(variants))
                for variant in order:
                    row, image = render(args, scene, variant, str(r), out)
                    record(row, image, scene, variant)
    print(f"results: {csv_path}")
    if failures:
        sys.exit("failed renders: " + "; ".join(failures))


if __name__ == "__main__":
    main()
