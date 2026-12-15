"""Writes the material divergence scenes of bench_protocol.py: a 120x60 grid of
small spheres whose two materials are laid out with more or less divergence.

    python tools/bench/divergence_scenes.py <tests/gltf/metal_rough_spheres.gltf> <output dir>

Scenes are <pair>_<layout>.gltf. Pairs: same (two materials of one MDL class)
and cross (two classes: metallic factor 0 and 1). Layouts:
A (first material everywhere), B (second everywhere), half (left half and right
half) and check (checkerboard). A renderer that pays nothing for mixing
materials renders half and check in the mean of A and B.

Render them with --env tests/gltf/studio_env.hdr --camera-position 0,0,12
--camera-target 0,0,0 --vfov 30, 960x480.
"""
import copy
import json
import sys
from pathlib import Path

WIDTH, HEIGHT = 120, 60
PAIRS = {"same": ("m0_r1", "m0_r3"), "cross": ("m0_r1", "m1_r3")}
LAYOUTS = {
    "A": lambda i, j: 0,
    "B": lambda i, j: 1,
    "half": lambda i, j: int(i >= WIDTH // 2),
    "check": lambda i, j: (i + j) % 2,
}


def main():
    source = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    names = [material["name"] for material in source["materials"]]
    primitive = source["meshes"][0]["primitives"][0]
    position = source["accessors"][primitive["attributes"]["POSITION"]]
    radius = max(abs(x) for x in position["max"] + position["min"])
    cell = 6.43 / HEIGHT
    scale = cell / 2 * 0.95 / radius
    for pair, materials in PAIRS.items():
        for layout, material_of in LAYOUTS.items():
            scene = copy.deepcopy(source)
            scene["materials"] = [source["materials"][names.index(name)] for name in materials]
            scene["meshes"] = []
            for index in range(2):
                part = copy.deepcopy(primitive)
                part["material"] = index
                scene["meshes"].append({"primitives": [part]})
            scene["nodes"] = [{"mesh": material_of(i, j),
                               "translation": [(i - (WIDTH - 1) / 2) * cell, (j - (HEIGHT - 1) / 2) * cell, 0],
                               "scale": [scale] * 3} for j in range(HEIGHT) for i in range(WIDTH)]
            scene["scenes"] = [{"nodes": list(range(len(scene["nodes"])))}]
            scene["scene"] = 0
            (out / f"{pair}_{layout}.gltf").write_text(json.dumps(scene), encoding="utf-8")


if __name__ == "__main__":
    main()
