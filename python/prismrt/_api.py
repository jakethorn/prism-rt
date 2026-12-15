"""The Pythonic layer over prismrt._prism: Renderer, Scene, Session.

Keyword arguments for the C++ ``*Desc`` structs, names for scene objects
(``name=``), a traverse-like parameter mapping (``scene.params``), progress
callbacks, the Python ``logging`` bridge and the ``atexit`` hook that stops
running sessions. No rendering logic of its own: every call maps onto the
C++ API (include/prism/*.h).

The code lives in _renderer, _scene, _session and _buffers; this module
re-exports it under the names it always had.
"""

from __future__ import annotations

# The imports below keep this module's namespace as it was.
import atexit  # noqa: F401
import logging  # noqa: F401
import os  # noqa: F401
import threading  # noqa: F401
import weakref  # noqa: F401
from typing import Any, Callable, Iterable, Mapping  # noqa: F401

import numpy as np  # noqa: F401

from . import _dll, _prism  # noqa: F401
from .errors import InvalidArgumentError, NotFoundError  # noqa: F401

__all__ = ["Renderer", "Scene", "Session", "render", "devices", "buffer", "clear_cache", "trim_cache", "cache_info"]

from ._buffers import (  # noqa: F401
    _FLOATS, _INDICES, _buffer_or_empty, _copy, _is_samples, _matrix, _output_descs, _samples, _set_fields, buffer)
from ._renderer import _LOG_LEVELS, Renderer, _log_to_logging, cache_info, clear_cache, devices, logger, trim_cache  # noqa: F401
from ._scene import _KIND_SUFFIX, _KINDS, Scene, SceneParameters, _Entry, _primvar  # noqa: F401
from ._session import Session, _sessions, _sessions_lock, _stop_sessions, render  # noqa: F401


def _adopt(obj) -> None:
    """Names this module as the __module__ of a re-exported class or function
    and of the methods, properties and nested classes it defines, so reprs,
    pickling and documentation keep the public path prismrt._api."""
    obj.__module__ = __name__
    if isinstance(obj, type):
        for member in vars(obj).values():
            if isinstance(member, property):
                functions = (member.fget, member.fset, member.fdel)
            else:
                functions = (getattr(member, "__func__", member),)
            for function in functions:
                if hasattr(function, "__code__") or isinstance(function, type):
                    _adopt(function)


for _obj in list(globals().values()):
    if (hasattr(_obj, "__code__") or isinstance(_obj, type)) and getattr(_obj, "__module__", None) in ("prismrt._buffers", "prismrt._renderer", "prismrt._scene",
                                             "prismrt._session"):
        _adopt(_obj)
del _adopt, _obj
