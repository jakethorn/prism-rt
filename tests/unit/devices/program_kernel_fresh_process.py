"""The compute kernel's MDL code of a scene is the same in every process.

Runs prism_gpu_codegen_dump --program-kernel on one scene in several fresh
processes sharing a cache directory (the first fills it, the others read it)
and compares the code byte for byte: code that differs between processes
misses the shader and pipeline caches and compiles the kernel again.

usage: program_kernel_fresh_process.py <prism_gpu_codegen_dump> <scene.usda> [runs]
"""
import os
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()
scene = pathlib.Path(sys.argv[2]).resolve()
runs = int(sys.argv[3]) if len(sys.argv) > 3 else 3
with tempfile.TemporaryDirectory(prefix="prism-program-kernel-") as work:
    env = os.environ.copy()
    env["PRISM_CACHE_DIR"] = os.path.join(work, "cache")
    codes = []
    for run in range(runs):
        output = pathlib.Path(work) / f"run{run}"
        result = subprocess.run([str(exe), "--program-kernel", str(scene), str(output)], env=env,
                                text=True, capture_output=True)
        if result.returncode:
            raise RuntimeError(f"run {run} failed ({result.returncode}):\n" + result.stdout + result.stderr)
        codes.append((output / "program_kernel.hlsl").read_bytes())
        print(f"run {run}: {len(codes[-1])} bytes; " + result.stdout.strip().splitlines()[-1])
    if not codes[0]:
        raise RuntimeError("no kernel code")
    for run in range(1, runs):
        if codes[run] != codes[0]:
            at = next((i for i, (a, b) in enumerate(zip(codes[0], codes[run])) if a != b),
                      min(len(codes[0]), len(codes[run])))
            line = codes[0][:at].count(b"\n") + 1
            raise SystemExit(f"run {run}'s kernel code differs from run 0's from line {line}")
    print(f"{runs} runs: identical kernel code")
