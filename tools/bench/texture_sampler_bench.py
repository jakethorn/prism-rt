#!/usr/bin/env python3
"""Times the CPU texture samplers against each other on a list of scenes.

    python tools/bench/texture_sampler_bench.py --prismrt <PrismRT>
        --scene <scene> [--camera <camera path>] [--scene <scene> ...]
        [--compare <prism_compare_images>] [--rounds 3] [--spp 16]
        [--width 512] [--height 512] [--out <dir>]

Every scene is rendered on the CPU with PRISM_TEXTURE_SAMPLER=oiio and
PRISM_TEXTURE_SAMPLER=native at a fixed sample count and seed, without
adaptive sampling or denoising. Each sampler has its own cache directory and
one untimed warm-up render, so the timed renders read prepared textures. The
timed renders alternate in ABBA order (oiio, native, native, oiio, ...) so a
slow drift in clocks or load affects both samplers alike.

It prints, per scene, the median render time of each sampler, the median
ratio native/oiio (below 1: the native sampler is faster) and whether the
last images of the two samplers are bit-identical (prism_compare_images
--exact when --compare is given, a byte comparison of the files otherwise).

Run it in the environment the renderer needs (prism_env.ps1, prism_env.sh).
Close other CPU work first. Run it whenever OpenImageIO's version changes in
tools/deps.json; if OpenImageIO is faster, or the images differ, revisit the
default sampler.

--camera applies to every scene; a scene argument may carry its own as
<scene>@<camera path>.
"""
import argparse
import filecmp
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SAMPLERS = ("oiio", "native")


def render(prismrt, scene, camera, sampler, args, cache, output):
    command = [str(prismrt), "--scene", scene, "--device", "cpu",
               "--width", str(args.width), "--height", str(args.height),
               "--spp", str(args.spp), "--seed", "1",
               "--adaptive-threshold", "0", "--denoise", "none",
               "--output", str(output)]
    if camera:
        command += ["--camera", camera]
    env = dict(os.environ, PRISM_TEXTURE_SAMPLER=sampler, PRISM_CACHE_DIR=str(cache))
    started = time.perf_counter()
    result = subprocess.run(command, env=env, capture_output=True, text=True)
    elapsed = time.perf_counter() - started
    if result.returncode:
        raise RuntimeError(f"{sampler} render of {scene} failed ({result.returncode}):\n"
                           f"{result.stdout[-2000:]}{result.stderr[-2000:]}")
    return elapsed


def identical(compare, first, second):
    if compare:
        return subprocess.run([str(compare), str(first), str(second), "--exact"],
                              capture_output=True).returncode == 0
    return filecmp.cmp(first, second, shallow=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--prismrt", type=Path, required=True)
    parser.add_argument("--scene", action="append", required=True,
                        help="scene file, or <scene>@<camera path>; repeatable")
    parser.add_argument("--camera", default="", help="USD camera path for scenes without their own")
    parser.add_argument("--compare", type=Path, help="prism_compare_images, for the identity check")
    parser.add_argument("--rounds", type=int, default=3, help="ABBA rounds per scene (4 renders each)")
    parser.add_argument("--spp", type=int, default=16)
    parser.add_argument("--width", type=int, default=512)
    parser.add_argument("--height", type=int, default=512)
    parser.add_argument("--out", type=Path, help="working directory (default: a temporary one)")
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be at least 1")

    work = args.out or Path(tempfile.mkdtemp(prefix="texture_sampler_bench_"))
    work.mkdir(parents=True, exist_ok=True)
    print(f"{'scene':40} {'oiio s':>8} {'native s':>9} {'native/oiio':>12}  images")
    exit_code = 0
    for index, entry in enumerate(args.scene):
        scene, _, camera = entry.partition("@")
        camera = camera or args.camera
        caches = {s: work / f"cache_{index}_{s}" for s in SAMPLERS}
        images = {s: work / f"scene{index}_{s}.exr" for s in SAMPLERS}
        for sampler in SAMPLERS:  # untimed: prepares the textures into this sampler's cache
            render(args.prismrt, scene, camera, sampler, args, caches[sampler], images[sampler])
        times = {s: [] for s in SAMPLERS}
        for _ in range(args.rounds):
            for sampler in ("oiio", "native", "native", "oiio"):
                times[sampler].append(render(args.prismrt, scene, camera, sampler, args,
                                             caches[sampler], images[sampler]))
        oiio, native = statistics.median(times["oiio"]), statistics.median(times["native"])
        same = identical(args.compare, images["oiio"], images["native"])
        if not same:
            exit_code = 1
        print(f"{Path(scene).name[:40]:40} {oiio:8.2f} {native:9.2f} {native / oiio:12.3f}  "
              f"{'identical' if same else 'DIFFER'}")
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
