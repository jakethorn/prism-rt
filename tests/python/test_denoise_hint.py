"""A session that asks for denoising where OIDN's library is missing: the
Python package adds the pip hint to the renderer's generic message."""

from __future__ import annotations

import pytest

import prismrt as prism
from conftest import quad_scene
from prismrt import errors

MISSING = "denoising was asked for but cannot load OpenImageDenoise.dll"


def test_hint_is_added_to_the_missing_library_error():
    with pytest.raises(prism.UnsupportedError) as caught:
        with errors.denoiser_hint():
            raise prism.UnsupportedError(MISSING)
    assert MISSING in str(caught.value)
    assert "pip install --force-reinstall prismrt-denoiser" in str(caught.value)


def test_other_errors_are_unchanged():
    with pytest.raises(prism.UnsupportedError) as caught:
        with errors.denoiser_hint():
            raise prism.UnsupportedError("this build has no Vulkan")
    assert str(caught.value) == "this build has no Vulkan"
    with pytest.raises(prism.InvalidArgumentError):
        with errors.denoiser_hint():
            raise prism.InvalidArgumentError("OpenImageDenoise")


def test_create_session_adds_the_hint(renderer, monkeypatch):
    scene = quad_scene(renderer)

    class Native:
        def create_session(self, scene, options):
            raise prism.UnsupportedError(MISSING)

    monkeypatch.setattr(renderer, "_native", Native())
    with pytest.raises(prism.UnsupportedError, match=r"pip install --force-reinstall prismrt-denoiser"):
        renderer.create_session(scene, device="cpu", width=8, height=8, camera="camera", denoise=True)


def test_render_adds_the_hint(renderer, monkeypatch):
    session = renderer.create_session(quad_scene(renderer), device="cpu", width=8, height=8, camera="camera",
                                      samples=1, aovs=["color"])

    class Native:
        def render(self, progress):
            raise prism.UnsupportedError(MISSING)

    monkeypatch.setattr(session, "_native", Native())
    with pytest.raises(prism.UnsupportedError, match=r"pip install --force-reinstall prismrt-denoiser"):
        session.render(allow_uncommitted=True)
