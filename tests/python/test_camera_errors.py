"""The clipping range repair and the strict default through the Python API:
the same rules as the C++ SDK (tests/unit/session/session_camera_errors_test.cpp)
and the command line."""

from __future__ import annotations

import numpy as np
import pytest

import prismrt as prism
from conftest import cpu_session, quad_scene

BROKEN = (
    '<?xml version="1.0"?><materialx version="1.39"><surfacematerial name="M" type="material">'
    '<input name="surfaceshader" type="surfaceshader" nodename="s"/></surfacematerial>'
    '<no_such_shader_node name="s" type="surfaceshader"/></materialx>'
)


def color(session) -> np.ndarray:
    return np.asarray(session.render().aovs["color"]).copy()


@pytest.mark.parametrize("far", [float("inf"), 0.05, 0.1])
def test_unusable_far_clip_is_repaired(renderer, far):
    scene = quad_scene(renderer)
    scene.commit()
    scene.update_camera("camera", far_clip=1e30)
    reference = color(cpu_session(renderer, scene, seed=0))
    assert np.isfinite(reference).all() and reference.sum() > 0
    scene.update_camera("camera", far_clip=far)
    assert np.array_equal(reference, color(cpu_session(renderer, scene, seed=0)))


def test_strict_is_off_by_default(renderer):
    assert prism.SceneOptions().strict is False
    assert prism.SceneOptions.built_in().strict is False
    scene = quad_scene(renderer)
    scene.add_material(mtlx_string=BROKEN, name="broken")
    scene.commit()  # no exception
    assert any(d.level == prism.DiagnosticLevel.Error for d in scene.diagnostics())
    assert color(cpu_session(renderer, scene)).sum() > 0
    strict = quad_scene(renderer, strict=True)
    strict.add_material(mtlx_string=BROKEN, name="broken")
    with pytest.raises(prism.InvalidArgumentError):
        strict.commit()
