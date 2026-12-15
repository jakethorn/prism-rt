"""Wavefront OBJ files into a prismrt scene (prism_obj; docs/obj.md)."""

from __future__ import annotations

import os

from . import _prism
from .gltf import _register

__all__ = ["load", "load_material"]


def load(scene, path, *, name: str | None = None) -> _prism.ObjLoadResult:
    """Adds an OBJ file: one mesh of its triangles (``name``, default
    ``obj<N>``), an instance of it (``<name>.instance``) and its MTL
    materials (compiled at commit; faces their MTL disp displaces are
    displaced at commit). Raises NotFoundError or InvalidArgumentError."""
    result = _prism.load_obj(scene._native, os.fspath(path))
    _register(scene, "obj", result, name)
    return result


def load_material(scene, path, *, name: str | None = None, search_path=None, export_mtlx=None) -> _prism.MtlMaterial:
    """One material of a Wavefront .mtl file (``name``, default the first),
    converted to MaterialX as load() does: ``result.desc`` is its
    MaterialDesc, ``result.names`` the file's materials. Maps resolve beside
    the file, then in ``search_path``; ``export_mtlx`` is a file the converted
    document is also written to. Adds nothing to the scene. Raises
    NotFoundError or InvalidArgumentError."""
    return _prism.load_mtl_material(scene._native, os.fspath(path), name or "",
                                    os.fspath(search_path) if search_path is not None else "",
                                    os.fspath(export_mtlx) if export_mtlx is not None else "")
