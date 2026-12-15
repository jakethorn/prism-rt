"""Images from NumPy arrays (Scene.set_image / remove_image, docs/python.md):
an unlit emissive quad seen one texel per pixel renders the registered array,
for float32, float16 and uint8 arrays, replaced and removed images. CPU only."""

from __future__ import annotations

import numpy as np
import pytest

import prismrt as prism

from conftest import cpu_session

SIZE = 8

DOCUMENT = """<?xml version="1.0"?>
<materialx version="1.39" colorspace="lin_rec709">
  <image name="tex" type="color3">
    <input name="file" type="filename" value="{file}" />
    <input name="filtertype" type="string" value="closest" />
  </image>
  <standard_surface name="surface" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="specular" type="float" value="0" />
    <input name="emission" type="float" value="1" />
    <input name="emission_color" type="color3" nodename="tex" />
  </standard_surface>
  <surfacematerial name="mat" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>"""


def texel_scene(renderer, file="pixels.exr"):
    scene = renderer.create_scene()
    points = np.array([[-4, -4, 0], [4, -4, 0], [4, 4, 0], [-4, 4, 0]], np.float32)
    uvs = np.array([[0, 0], [1, 0], [1, 1], [0, 1]], np.float32)
    scene.add_mesh(points, indices=np.array([0, 1, 2, 3], np.int32), counts=np.array([4], np.int32), uvs=uvs,
                   name="quad")
    scene.add_material(mtlx_string=DOCUMENT.format(file=file), name="emitter")
    scene.add_instance("quad", materials=["emitter"], name="quad_instance")
    scene.add_camera(camera_to_world=prism.translate(0, 0, 5), projection="orthographic", horizontal_aperture=80,
                     vertical_aperture=80, near_clip=0.1, far_clip=100, name="camera")
    return scene


def render(renderer, scene):
    scene.commit()
    session = cpu_session(renderer, scene, width=SIZE, height=SIZE, samples=4, pixel_sampling="center",
                          texture_filtering="bilinear")
    return np.array(session.render().aovs["color"])[..., :3]


def pattern(seed):
    rng = np.random.default_rng(seed)
    return (rng.random((SIZE, SIZE, 3)) * 3).astype(np.float32)  # above 1: nothing clamps


def test_float32_replace_and_remove(renderer):
    scene = texel_scene(renderer)
    a, b = pattern(1), pattern(2)
    scene.set_image("pixels.exr", a)
    assert np.allclose(render(renderer, scene), a, rtol=2e-3, atol=1e-4)
    scene.set_image("pixels.exr", b)
    assert np.allclose(render(renderer, scene), b, rtol=2e-3, atol=1e-4)
    # The same name in a second scene reads that scene's array.
    other = texel_scene(renderer)
    other.set_image("pixels.exr", a)
    assert np.allclose(render(renderer, other), a, rtol=2e-3, atol=1e-4)
    assert np.allclose(render(renderer, scene), b, rtol=2e-3, atol=1e-4)
    # Removed: the name is a missing file again.
    scene.remove_image("pixels.exr")
    scene.remove_image("pixels.exr")
    scene.commit()
    assert any("pixels.exr" in d.message and d.level == prism.DiagnosticLevel.Error for d in scene.diagnostics())


def test_half_and_bytes(renderer):
    values = pattern(3) / 3
    scene = texel_scene(renderer)
    scene.set_image("pixels.exr", values.astype(np.float16))
    assert np.allclose(render(renderer, scene), values.astype(np.float16).astype(np.float32), rtol=2e-3, atol=1e-4)
    bytes_ = (values * 255).astype(np.uint8)
    scene.set_image("pixels.exr", bytes_)
    assert np.allclose(render(renderer, scene), bytes_ / 255.0, atol=1e-3)


def test_invalid_images(renderer):
    scene = texel_scene(renderer)
    with pytest.raises(prism.InvalidArgumentError):
        scene.set_image("pixels.exr", np.zeros((SIZE, SIZE, 3), np.float64))
    with pytest.raises(prism.InvalidArgumentError):
        scene.set_image("pixels.exr", np.zeros((SIZE, SIZE, 5), np.float32))
    with pytest.raises(prism.InvalidArgumentError):
        scene.set_image("", np.zeros((SIZE, SIZE, 3), np.float32))
