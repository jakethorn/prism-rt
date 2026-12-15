"""EXR headers of every front end (CLI, prism_hydra_render, Python): only the
attributes that describe the image, and the same header bytes on every run.

The image writer (src/io/image_writer.cpp) is shared, so each front end must
write the same attribute set: the ones OpenEXR requires, the colour space
tags and, for multi-part files, the part attributes. No write time, host,
user or path. Two runs of the same render give byte-identical headers and
pixels.
"""

from __future__ import annotations

import os
import struct
import subprocess
from pathlib import Path

import numpy as np
import pytest

import prismrt as prism

CLI = os.environ.get("PRISM_TEST_CLI")
HYDRA_RENDER = os.environ.get("PRISM_TEST_HYDRA_RENDER")
COMPARE = os.environ.get("PRISM_TEST_COMPARE")

# Required by OpenEXR, the colour space tags, and the multi-part attributes.
ALLOWED = {"channels", "compression", "dataWindow", "displayWindow", "lineOrder", "pixelAspectRatio",
           "screenWindowCenter", "screenWindowWidth", "chromaticities", "colorInteropID", "name", "type",
           "chunkCount", "version"}


def exr_headers(path: Path) -> tuple[list[list[tuple[str, str, bytes]]], bytes]:
    """The attributes (name, type, value) of each part of an EXR file, and the
    bytes of its headers."""
    data = path.read_bytes()
    assert data[:4] == b"\x76\x2f\x31\x01", f"{path} is not an OpenEXR file"
    multi_part = bool(data[5] & 0x10)
    position = 8

    def text(start: int) -> tuple[str, int]:
        end = data.index(b"\0", start)
        return data[start:end].decode("latin-1"), end + 1

    parts = []
    while True:
        attributes = []
        while True:
            name, position = text(position)
            if not name:
                break
            kind, position = text(position)
            (size,) = struct.unpack_from("<i", data, position)
            position += 4
            attributes.append((name, kind, data[position:position + size]))
            position += size
        parts.append(attributes)
        if not multi_part:
            break
        if data[position] == 0:
            position += 1
            break
    return parts, data[:position]


def run(command: list[str]) -> None:
    completed = subprocess.run(command, capture_output=True, text=True, timeout=600)
    assert completed.returncode == 0, " ".join(command) + "\n" + completed.stdout + completed.stderr


def write_all(source_dir: Path, directory: Path) -> list[Path]:
    """EXRs of each front end into `directory`."""
    directory.mkdir(parents=True, exist_ok=True)
    cornell = str(source_dir / "assets/scenes/CornellBox.usda")
    products = str(source_dir / "tests/hydra/fixtures/render_products.usda")
    fixed = ["--spp", "4", "--seed", "1", "--adaptive-threshold", "0"]
    run([CLI, "--scene", cornell, "--camera", "/World/Camera", "--width", "32", "--height", "32", *fixed,
         "--denoise", "none", "--device", "cpu", "--output", str(directory / "cli.exr")])
    run([CLI, "--scene", products, "--render-settings", "/Render/Settings", "--output-dir", str(directory / "cli"),
         *fixed, "--denoise", "none", "--device", "cpu"])
    run([HYDRA_RENDER, cornell, "/World/Camera", str(directory / "hydra.exr"), "32", "32", "4", "--seed", "1",
         "--adaptive-threshold", "0"])
    run([HYDRA_RENDER, products, "--render-settings", "/Render/Settings", str(directory / "hydra"), *fixed])

    renderer = prism.Renderer(working_space="lin_rec709", disable_vulkan=True)
    scene = renderer.create_scene()
    points = np.array([[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0]], np.float32)
    scene.add_material(diffuse=(0.8, 0.1, 0.1), name="red")
    scene.add_mesh(points, indices=np.array([0, 1, 2, 3], np.int32), counts=np.array([4], np.int32), name="quad")
    scene.add_instance("quad", materials=["red"], name="quad_instance")
    scene.add_environment(color=(0.25, 0.5, 0.75), name="sky")
    scene.add_camera(camera_to_world=prism.translate(0, 0, 4), focal_length=20, near_clip=0.1, far_clip=100,
                     name="camera")
    scene.commit()
    session = renderer.create_session(scene, device="cpu", allow_fallback=False, width=16, height=12,
                                      camera="camera", samples=2, adaptive_threshold=0.0, seed=1,
                                      aovs=["color", "normal"])
    result = session.render()
    assert prism.io.write(directory / "python.exr", result, renderer) == []
    assert prism.io.write(directory / "python_parts.exr", result, renderer, multi_part=True) == []
    return sorted(path.relative_to(directory) for path in directory.rglob("*.exr"))


@pytest.mark.skipif(not (CLI and HYDRA_RENDER and COMPARE), reason="needs PrismRT, prism_hydra_render, compare")
def test_exr_metadata(source_dir, output_dir):
    first = output_dir / "exr_metadata" / "first"
    second = output_dir / "exr_metadata" / "second"
    files = write_all(source_dir, first)
    assert write_all(source_dir, second) == files
    # CLI and Hydra: a beauty and two products each; Python: one file and a multi-part one.
    assert len(files) == 8, files
    home = str(Path.home())
    multi_part_seen = False
    for relative in files:
        parts, header = exr_headers(first / relative)
        multi_part_seen = multi_part_seen or len(parts) > 1
        for attributes in parts:
            names = {name for name, _, _ in attributes}
            assert names <= ALLOWED, f"{relative}: unexpected attributes {sorted(names - ALLOWED)}"
            for name, kind, value in attributes:
                if kind == "string":
                    assert home not in value.decode("latin-1"), f"{relative}: {name} holds a path"
        _, again = exr_headers(second / relative)
        assert header == again, f"{relative}: the headers of two runs differ"
        compared = subprocess.run([COMPARE, str(first / relative), str(second / relative), "--exact"],
                                  capture_output=True, text=True, timeout=120)
        assert compared.returncode == 0, f"{relative}: " + compared.stdout + compared.stderr
    assert multi_part_seen, "no multi-part file was written"
