"""What the command line does that the package offers too (docs/python.md):
glTF cameras (--camera), the --env / --env-color environments and the
render product writer (prismrt.usd.write_product)."""

from __future__ import annotations

import pytest

import prismrt as prism


def gltf_file(source_dir, name):
    return str(source_dir / "tests" / "gltf" / name)


def test_gltf_cameras(renderer, source_dir):
    scene = renderer.create_scene()
    loaded = prism.gltf.load(scene, gltf_file(source_dir, "loader_floor.gltf"))
    assert [(c.name, c.index) for c in loaded.cameras] == [("top", 0), ("ortho", 1)]
    top = loaded.cameras[0].desc
    assert top.projection == prism.Projection.Perspective
    assert top.horizontal_aperture == pytest.approx(top.vertical_aperture, rel=1e-5)
    assert loaded.cameras[1].desc.projection == prism.Projection.Orthographic
    # By name or index, with the image's aspect ratio.
    wide = prism.gltf.camera(loaded, "top", 200, 100)
    assert wide.horizontal_aperture == pytest.approx(2 * wide.vertical_aperture, rel=1e-6)
    assert prism.gltf.camera(loaded, "1", 64, 64).projection == prism.Projection.Orthographic
    assert prism.gltf.camera(loaded, 1, 64, 64).projection == prism.Projection.Orthographic
    with pytest.raises(prism.NotFoundError, match=r"no camera 'nope' \(cameras: 0 'top', 1 'ortho'\)"):
        prism.gltf.camera(loaded, "nope", 64, 64)
    # The cameras render.
    scene.commit()
    session = renderer.create_session(scene, device="cpu", allow_fallback=False, width=16, height=8,
                                      camera=prism.gltf.camera(loaded, "top", 16, 8), samples=2,
                                      adaptive_threshold=0.0)
    assert session.render().aov("color").shape == (8, 16, 4)


def test_gltf_load_options(renderer, source_dir):
    # light_scale multiplies the lights (--gltf-light-scale): a darker floor.
    def mean(scale):
        scene = renderer.create_scene()
        loaded = prism.gltf.load(scene, gltf_file(source_dir, "loader_light_point.gltf"), light_scale=scale)
        assert len(loaded.lights) == 1 and loaded.meshes and loaded.instances
        scene.commit()
        session = renderer.create_session(scene, device="cpu", allow_fallback=False, width=8, height=8,
                                          camera=prism.gltf.camera(loaded, "top", 8, 8), samples=4,
                                          adaptive_threshold=0.0)
        return float(session.render().aov("color").numpy()[..., :3].mean())

    assert mean(0.5) == pytest.approx(0.5 * mean(1.0), rel=1e-3)
    # An unknown KHR_materials_variants variant (--gltf-variant) lists the file's.
    with pytest.raises(prism.InvalidArgumentError):
        prism.gltf.load(renderer.create_scene(), gltf_file(source_dir, "loader_floor.gltf"), variant="nope")


def test_environment_overrides(source_dir, tmp_path):
    path = str(source_dir / "tests" / "gltf" / "studio_env.hdr")
    env = prism.environment_from_file(path, exposure=0.5)
    assert env.kind == prism.EnvironmentKind.LatLong and env.texture == path
    assert env.texture_color_space == "lin_rec709" and env.color_space == ""
    assert env.exposure == 0.5 and env.intensity == 1
    constant = prism.constant_environment((0.2, 0.3, 0.4), exposure=-1)
    assert constant.kind == prism.EnvironmentKind.Constant and constant.exposure == -1
    assert tuple(constant.color) == pytest.approx((0.2, 0.3, 0.4))
    with pytest.raises(prism.NotFoundError, match="Environment does not exist"):
        prism.environment_from_file(str(tmp_path / "missing.hdr"))


def test_write_product(renderer, source_dir, output_dir):
    usd = pytest.importorskip("prismrt.usd")
    folder = output_dir / "cli_equivalents_products"
    folder.mkdir(parents=True, exist_ok=True)
    path = str(source_dir / "tests" / "hydra" / "fixtures" / "light_aovs.usda")
    resolved = usd.resolve_render_settings(path, output_directory=str(folder))
    layers, parts = resolved.products
    assert not layers.multi_part and parts.multi_part and layers.oiio_attributes == {}
    scene = renderer.create_scene()
    usd.load(scene, path, included_purposes=resolved.included_purposes)
    scene.commit()
    options = prism.SessionOptions.from_environment()
    resolved.apply_to(options)
    options.device = prism.DevicePreference.Cpu
    options.allow_fallback = False
    options.camera_desc = usd.load_camera(path, layers.camera)
    options.aovs = [prism.Aov.Color, prism.Aov.Albedo]
    settings = options.settings
    settings.samples = 1
    settings.adaptive_threshold = 0.0
    options.settings = settings
    result = renderer.create_session(scene, options).render()
    # The vars the render lacks are warnings; the others are written.
    for product in (layers, parts):
        warnings = usd.write_product(product, result, renderer)
        assert len(warnings) == 4 and all("was not rendered" in w for w in warnings), warnings
        assert (folder / product.output.split("\\")[-1].split("/")[-1]).exists()
    # The renderer that rendered the result is the default.
    assert len(usd.write_product(layers, result)) == 4
    # Nothing rendered: an error, and no file.
    options.aovs = [prism.Aov.Depth]
    depth = renderer.create_session(scene, options).render()
    with pytest.raises(prism.InvalidArgumentError, match="nothing to write"):
        usd.write_product(layers, depth, renderer)
