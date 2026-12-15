"""The caustic pass (prism:paths:causticPass) under other render settings, on
the CPU: with each next-event and depth setting, with adaptive sampling,
through a thin lens and on non-square images and pixels, the pass renders
the image the path tracer alone renders with the same settings (block means
over several seeds, against path tracing at many more samples)."""

from __future__ import annotations

import numpy as np
import pytest

import prismrt as prism

from conftest import cpu_session
from test_caustic import assert_consistent, block_stats

usd = pytest.importorskip("prismrt.usd")


def load(renderer, source_dir, name, environment=False):
    scene = renderer.create_scene()
    usd.load(scene, source_dir / "tests" / "hydra" / "fixtures" / f"{name}.usda")
    if environment:
        scene.add_environment(color=(0.05, 0.08, 0.1), name="sky")
    scene.commit()
    return scene


@pytest.fixture(scope="module")
def tumbler(renderer, source_dir):
    return load(renderer, source_dir, "caustic_tumbler")


def render(renderer, scene, caustic, nee=None, **options):
    settings = prism.NeeSettings()
    settings.caustic_pass = caustic
    for key, value in (nee or {}).items():
        setattr(settings, key, value)
    values = dict(width=32, height=32, camera="/World/Camera", nee=settings, indirect_clamp=0.0)
    values.update(options)
    return np.array(cpu_session(renderer, scene, **values).render().aovs["color"])[..., :3].astype(np.float64)


def check(renderer, scene, label, part=lambda image: image, nee=None, test_options=None, **options):
    reference = block_stats([render(renderer, scene, "off", nee, samples=1024, seed=s, **options)
                             for s in range(1, 13)], part)
    passed = dict(options, samples=64)
    passed.update(test_options or {})
    images = [render(renderer, scene, "on", nee, seed=s, **passed) for s in range(1, 9)]
    # The pass runs: its image is not the path tracer's of the same seed.
    assert not np.array_equal(images[0], render(renderer, scene, "off", nee, seed=1, **passed)), label
    assert_consistent(reference, block_stats(images, part), label)


@pytest.mark.parametrize("label,nee,options", [
    ("all lights off", dict(all_lights=False), {}),
    ("spatial lights off", dict(spatial_lights=False), {}),
    ("max depth 3", None, dict(max_depth=3)),
    ("max depth 4", None, dict(max_depth=4)),
])
def test_settings(renderer, tumbler, label, nee, options):
    check(renderer, tumbler, label, nee=nee, **options)


def test_max_depth_2(renderer, tumbler):
    # A caustic path (camera, z, a smooth vertex, the light) has three
    # segments: with two at most the pass has nothing to trace.
    assert np.array_equal(render(renderer, tumbler, "on", max_depth=2, samples=16, seed=1),
                          render(renderer, tumbler, "off", max_depth=2, samples=16, seed=1))


@pytest.mark.parametrize("separate", [True, False])
def test_dome(renderer, source_dir, separate):
    # A dome beside the rect light: the pass traces from the rect light only.
    scene = load(renderer, source_dir, "caustic_tumbler", environment=True)
    check(renderer, scene, f"separate dome {separate}", nee=dict(separate_dome=separate))


def test_adaptive(renderer, tumbler):
    # Over the glass ball and the floor around it (where the light paths
    # land), not the image mean.
    crop = lambda image: image[12:22, 6:16]  # noqa: E731
    check(renderer, tumbler, "adaptive", crop, test_options=dict(adaptive_threshold=0.01, samples=1024))


def test_thin_lens(renderer, source_dir):
    check(renderer, load(renderer, source_dir, "caustic_tumbler_lens"), "thin lens")


@pytest.mark.parametrize("label,options", [
    ("non-square image", dict(width=48, height=24)),
    ("non-square pixels", dict(width=32, height=24, pixel_aspect_ratio=2.0)),
])
def test_image_shape(renderer, tumbler, label, options):
    check(renderer, tumbler, label, **options)
