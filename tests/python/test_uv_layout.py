"""UV layouts from Python (docs/python.md, "Baking: the data mode"): the UV plane
and an instance's UV layout render material and geometric AOVs at the texel
centres; colour is rejected. CPU only."""

from __future__ import annotations

import numpy as np
import pytest

import prismrt as prism

DOCUMENT = """<?xml version="1.0"?>
<materialx version="1.39" colorspace="lin_rec709">
  <nodegraph name="NG">
    <texcoord name="tc" type="vector2" />
    <output name="out_uv" type="vector2" nodename="tc" />
  </nodegraph>
  <standard_surface name="surface" type="surfaceshader">
    <input name="specular_roughness" type="float" value="0.3" />
  </standard_surface>
  <surfacematerial name="mat" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>"""


def centres(n):
    return ((np.arange(n, dtype=np.float64) + 0.5) / n).astype(np.float32)


def bake(renderer, scene, layout, size, aovs, material_aovs):
    return renderer.create_session(scene, device="cpu", allow_fallback=False, width=size, height=size,
                                   aovs=aovs, material_aovs=material_aovs, uv_layout=layout, samples=1,
                                   adaptive_threshold=0.0).render()


def test_uv_plane_and_layout(renderer):
    scene = renderer.create_scene()
    material = scene.add_material(mtlx_string=DOCUMENT, name="bake",
                                  outputs={"uv": "NG/out_uv", "roughness": "specular_roughness"})
    # A quad over the lower half of the UV square.
    points = np.array([[0, 0, 0], [2, 0, 0], [2, 1, 0], [0, 1, 0]], np.float32)
    uvs = np.array([[0, 0], [1, 0], [1, 0.5], [0, 0.5]], np.float32)
    scene.add_mesh(points, indices=np.array([0, 1, 2, 3], np.int32), counts=np.array([4], np.int32), uvs=uvs,
                   name="quad")
    instance = scene.add_instance("quad", materials=["bake"], name="quad_instance")
    scene.commit()

    plane = bake(renderer, scene, prism.UvLayout(material=material), 16, ["primvars:st"], ["uv", "roughness"])
    uv = np.asarray(plane.material_aovs["uv"])
    st = np.asarray(plane.aov(prism.Aov.St))
    c = centres(16)
    assert np.array_equal(uv[:, :, 0], np.broadcast_to(c, (16, 16)))
    assert np.array_equal(uv[:, :, 1], np.broadcast_to(c[::-1, None], (16, 16)))  # row 0 is the top
    assert np.array_equal(st, uv)
    assert np.all(np.asarray(plane.material_aovs["roughness"]) == np.float32(0.3))
    assert plane.covered_texels == 256 and plane.overlapped_texels == 0

    layout = prism.UvLayout(instance=instance)
    result = bake(renderer, scene, layout, 16, ["elementId", "P"], ["uv"])
    mask = np.asarray(result.aov(prism.Aov.ElementId))[:, :, 0] >= 0
    assert result.covered_texels == 128 and mask[8:, :].all() and not mask[:8, :].any()
    p = np.asarray(result.aov(prism.Aov.Pworld))
    assert np.allclose(p[15, :, 0], 2 * c, atol=1e-6) and np.allclose(p[8:, 0, 1][::-1], 2 * c[:8], atol=1e-6)
    assert np.array_equal(np.asarray(result.material_aovs["uv"])[8:], uv[8:])

    with pytest.raises(prism.InvalidArgumentError, match="lighting bakes"):
        bake(renderer, scene, layout, 8, ["color"], [])
    with pytest.raises(prism.InvalidArgumentError, match="camera"):
        bake(renderer, scene, layout, 8, ["cameraDepth"], [])
