#!/usr/bin/env python3
"""Metal kernel baseline: pipeline figures and GPU time per sample.

    . ./prism_env.sh
    python3 tools/diagnostics/metal_kernel_baseline.py [--build-dir build-mac] [--out <dir>]
        [--spp 64] [--size 512] [--repeats 3] [--scene <file>[=<camera>]]...

For each scene (default: CornellBox, InOneWeekend and the nested glass
fixture), renders on the Metal device with a cache directory of its own, so
the kernels the scene compiles are the metallibs in that directory, then:

- builds each metallib's compute pipeline (metal_pipeline_stats.mm, compiled
  on the fly) and records what Metal reports: the library size,
  maxTotalThreadsPerThreadgroup, threadExecutionWidth and
  staticThreadgroupMemoryLength. Metal reports no register or spill counts,
  and maxTotalThreadsPerThreadgroup is capped by the kernel's declared
  numthreads (shaders/gpu/kernel.hlsl), so it drops only when register use
  limits a threadgroup below that size. Register spills show mainly as a
  slower sample; the shader profiler of an Xcode GPU capture shows the
  register count;
- renders the scene again --repeats times with the warm cache and records the
  GPU time per sample (the command buffers' GPU time, PRISM_GPU_VERBOSE=1),
  reporting the median.

The machine throttles under sustained load: compare a baseline and a
candidate measured back to back (alternating), not against older numbers.
Writes <out>/baseline.json and prints a table.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HELPER = Path(__file__).resolve().parent / "metal_pipeline_stats.mm"
SCENES = (f"{ROOT}/assets/scenes/CornellBox.usda=/World/Camera",
          f"{ROOT}/assets/scenes/InOneWeekend.usda=/World/Camera",
          f"{ROOT}/tests/hydra/fixtures/nested_glass_in_water.usda=/World/Camera")
GPU_LINE = re.compile(r"(\d+) samples, GPU ([0-9.]+) s, (\d+) dispatches")


def compile_helper(directory: Path) -> Path:
    tool = directory / "metal_pipeline_stats"
    subprocess.run(["clang++", "-std=c++17", "-fobjc-arc", "-O1", str(HELPER), "-framework", "Metal",
                    "-framework", "Foundation", "-o", str(tool)], check=True)
    return tool


def render(prismrt: Path, scene: str, camera: str, args, cache: Path, output: Path) -> tuple[float, int]:
    """Renders once; returns (GPU seconds, samples) from the device's report."""
    environment = dict(os.environ, PRISM_CACHE_DIR=str(cache), PRISM_GPU_VERBOSE="1")
    command = [str(prismrt), "--scene", scene, "--camera", camera, "--device", "metal",
               "--width", str(args.size), "--height", str(args.size), "--spp", str(args.spp),
               "--adaptive-threshold", "0", "--seed", "1", "--denoise", "none", "--no-progress",
               "--output", str(output)]
    result = subprocess.run(command, env=environment, capture_output=True, text=True, timeout=args.timeout)
    log = result.stdout + result.stderr
    if result.returncode != 0:
        raise SystemExit(f"{Path(scene).name}: PrismRT exited {result.returncode}:\n{log}")
    if "metal device" not in log.lower() and "(Metal)" not in log:
        raise SystemExit(f"{Path(scene).name}: the render did not run on the Metal device:\n{log}")
    matches = GPU_LINE.findall(log)
    if len(matches) != 1:
        raise SystemExit(f"{Path(scene).name}: expected one GPU time line, found {len(matches)}:\n{log}")
    samples, seconds, _ = matches[0]
    return float(seconds), int(samples)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build-mac")
    parser.add_argument("--out", type=Path, help="output directory (default: a temporary one)")
    parser.add_argument("--spp", type=int, default=64)
    parser.add_argument("--size", type=int, default=512)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=600, help="seconds per render")
    parser.add_argument("--scene", action="append", help="<file>=<camera> (repeatable; default: the three above)")
    args = parser.parse_args()
    if sys.platform != "darwin":
        raise SystemExit("metal_kernel_baseline.py measures the Metal device")
    prismrt = args.build_dir.resolve() / "PrismRT"
    if not prismrt.is_file():
        raise SystemExit(f"no PrismRT in {args.build_dir}")
    out = (args.out or Path(tempfile.mkdtemp(prefix="metal-baseline-"))).resolve()
    out.mkdir(parents=True, exist_ok=True)
    tool = compile_helper(out)

    report = {"spp": args.spp, "size": args.size, "repeats": args.repeats, "scenes": []}
    for entry in args.scene or SCENES:
        scene, _, camera = entry.partition("=")
        name = Path(scene).stem
        cache = out / f"cache-{name}"
        shutil.rmtree(cache, ignore_errors=True)
        # The first render compiles the scene's kernels (and is not timed).
        render(prismrt, scene, camera or "/World/Camera", args, cache, out / f"{name}.exr")
        times = []
        for _ in range(args.repeats):
            seconds, samples = render(prismrt, scene, camera or "/World/Camera", args, cache, out / f"{name}.exr")
            times.append(1e3 * seconds / samples)
        libraries = sorted((cache / "metal").glob("*.metallib"))
        stats = subprocess.run([str(tool), *map(str, libraries)], check=True, capture_output=True, text=True)
        pipelines = [json.loads(line) for line in stats.stdout.splitlines() if line.strip()]
        report["scenes"].append({"scene": name, "gpu_ms_per_sample": times,
                                 "gpu_ms_per_sample_median": statistics.median(times), "pipelines": pipelines})

    (out / "baseline.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"{'scene':<24} {'GPU ms/sample':>14}  pipelines (bytes, max threads/threadgroup, "
          "execution width, threadgroup memory)")
    for scene in report["scenes"]:
        figures = "; ".join(f"{p['bytes']} B, {p['maxTotalThreadsPerThreadgroup']}, {p['threadExecutionWidth']}, "
                            f"{p['staticThreadgroupMemoryLength']} B" for p in scene["pipelines"])
        print(f"{scene['scene']:<24} {scene['gpu_ms_per_sample_median']:>14.3f}  {figures}")
    print(f"wrote {out / 'baseline.json'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
