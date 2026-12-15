"""Material AOVs from Python (docs/python.md): outputs declared with
add_material(outputs=...), rendered by a batch render into
result.material_aovs, introspected with Scene.material_outputs and written
to a multi-part EXR. CPU only."""

from __future__ import annotations

import numpy as np

import prismrt as prism

from conftest import cpu_session

DOCUMENT = """<?xml version="1.0"?>
<materialx version="1.39" colorspace="lin_rec709">
  <nodegraph name="NG">
    <ramplr name="ramp" type="color3">
      <input name="valuel" type="color3" value="0, 0, 0" />
      <input name="valuer" type="color3" value="1, 0.5, 0.25" />
    </ramplr>
    <output name="out_ramp" type="color3" nodename="ramp" />
  </nodegraph>
  <standard_surface name="surface" type="surfaceshader">
    <input name="base_color" type="color3" nodegraph="NG" output="out_ramp" />
    <input name="specular_roughness" type="float" value="0.3" />
  </standard_surface>
  <surfacematerial name="mat" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>"""


def scene_with_outputs(renderer):
    scene = renderer.create_scene()
    points = np.array([[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0]], np.float32)
    uvs = np.array([[0, 0], [1, 0], [1, 1], [0, 1]], np.float32)
    scene.add_mesh(points, indices=np.array([0, 1, 2, 3], np.int32), counts=np.array([4], np.int32), uvs=uvs,
                   name="quad")
    scene.add_material(mtlx_string=DOCUMENT, name="bake",
                       outputs={"base": "base_color", "roughness": "specular_roughness"})
    scene.add_instance("quad", materials=["bake"], name="quad_instance")
    # 16 x 16 pixels over 2.5 units: two rows and columns on each border miss the quad.
    scene.add_camera(camera_to_world=prism.translate(0, 0, 5), projection="orthographic", horizontal_aperture=25,
                     vertical_aperture=25, near_clip=0.1, far_clip=100, name="camera")
    return scene


def test_material_aovs(renderer, output_dir):
    scene = scene_with_outputs(renderer)
    scene.commit()
    infos = scene.material_outputs("bake")
    assert [(i.name, i.source, i.type, i.channels, i.valid) for i in infos] == [
        ("base", "base_color", "color3", 3, True), ("roughness", "specular_roughness", "float", 1, True)]
    assert infos[1].constant == [np.float32(0.3)]

    session = cpu_session(renderer, scene, width=16, height=16, samples=1, aovs=[],
                          material_aovs=["base", "roughness"])
    result = session.render()
    assert set(result.material_aovs) == {"base", "roughness"}
    assert result.material_aov_types == {"base": "color3", "roughness": "float"}
    roughness = np.asarray(result.material_aovs["roughness"])
    base = np.asarray(result.material_aovs["base"])
    assert roughness.shape == (16, 16, 1) and base.shape == (16, 16, 3)
    # The two border rows and columns miss the quad: 0.
    assert roughness[8, 1, 0] == 0 and roughness[8, 14, 0] == 0 and roughness[1, 8, 0] == 0
    assert np.all(roughness[2:14, 2:14, 0] == np.float32(0.3))
    # The ramp's red is u at the pixel centre.
    assert abs(base[8, 8, 0] - (8.5 / 16 * 2.5 - 1.25 + 1) / 2) < 1e-5

    path = output_dir / "material_aovs.exr"
    assert result.write(str(path), renderer._native, multi_part=True) == []
    assert path.stat().st_size > 0
    named = output_dir / "material_aovs_roughness.exr"
    assert result.write(str(named), renderer._native, layers=["roughness"]) == []


def test_scene_material_outputs_and_progressive(renderer):
    """Outputs declared on the scene (create_scene(material_outputs=...)) apply to
    every material with the source; a progressive session evaluates them once."""
    scene = renderer.create_scene(material_outputs={"rough": "specular_roughness", "absent": "NG/none"})
    points = np.array([[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0]], np.float32)
    scene.add_mesh(points, indices=np.array([0, 1, 2, 3], np.int32), counts=np.array([4], np.int32), name="quad")
    scene.add_material(mtlx_string=DOCUMENT, name="plain")
    scene.add_instance("quad", materials=["plain"], name="quad_instance")
    scene.add_camera(camera_to_world=prism.translate(0, 0, 5), projection="orthographic", horizontal_aperture=25,
                     vertical_aperture=25, near_clip=0.1, far_clip=100, name="camera")
    scene.commit()
    assert [i.name for i in scene.material_outputs("plain")] == ["rough"]
    assert any("'absent'" in d.message for d in scene.diagnostics())
    session = cpu_session(renderer, scene, width=16, height=16, samples=8, aovs=["color"],
                          material_aovs=["rough", "absent"])
    session.start()
    assert session.wait(60).state == prism.SessionState.Converged
    rough = np.asarray(session.material_aov("rough"))
    assert rough.shape == (16, 16, 1) and np.all(rough[2:14, 2:14, 0] == np.float32(0.3))
    assert np.all(np.asarray(session.material_aov("absent")) == 0)
