"""Session, the atexit hook that stops running sessions, and render()
(prismrt._api re-exports them)."""

from __future__ import annotations

import atexit
import threading
import weakref
from typing import TYPE_CHECKING, Callable

from . import _prism
from ._buffers import _set_fields, _copy
from .errors import InvalidArgumentError, denoiser_hint

if TYPE_CHECKING:
    from ._renderer import Renderer
    from ._scene import Scene


# ── Session ─────────────────────────────────────────────────────────────

_sessions: "weakref.WeakSet[Session]" = weakref.WeakSet()
_sessions_lock = threading.Lock()


@atexit.register
def _stop_sessions() -> None:
    """Cancels and joins every running session before the interpreter
    finalizes (docs/python.md)."""
    with _sessions_lock:
        sessions = list(_sessions)
    for session in sessions:
        try:
            session._native.cancel()
            session._native.wait()
        except BaseException:  # noqa: BLE001 - shutting down
            pass
    # GPU devices dropped earlier may still be destroyed on their own threads;
    # those destroyed from now on (at finalization) are destroyed in place.
    try:
        _prism._finish_device_teardowns()
    except BaseException:  # noqa: BLE001 - shutting down
        pass


class Session:
    """A device, render settings and a camera that render a scene's committed
    revisions: ``render()`` (batch, blocking) or ``start()`` (progressive, on
    the session's thread) with ``wait``, ``status``, ``aov``, ``pause``,
    ``resume``, ``restart`` and ``cancel``."""

    def __init__(self, renderer: Renderer, scene: Scene, native: _prism.Session):
        self._renderer = renderer
        self._scene = scene
        self._native = native
        with _sessions_lock:
            _sessions.add(self)

    @property
    def device(self) -> _prism.DeviceInfo:
        return self._native.device

    @property
    def device_note(self) -> str:
        """Why the device is not the preferred one (empty when it is)."""
        return self._native.device_note

    @property
    def options(self) -> _prism.SessionOptions:
        return self._native.options

    @property
    def settings(self) -> _prism.RenderSettings:
        """A copy of the current render settings (change them with set_settings)."""
        return self._native.options.settings

    @property
    def scene(self) -> Scene:
        return self._scene

    def set_settings(self, settings: _prism.RenderSettings | None = None, **fields) -> None:
        """Replaces the render settings, or changes some fields (``samples=...``)."""
        base = settings if settings is not None else self.settings
        self._native.set_settings(_set_fields(_copy(base), fields, "set_settings"))

    def set_camera(self, camera) -> None:
        """A CameraId, a camera's name or a CameraDesc."""
        self._native.set_camera(camera if isinstance(camera, _prism.CameraDesc)
                                else self._scene._handle(camera, _prism.CameraId))

    def resize(self, width: int, height: int, *, data_window=None, pixel_aspect_ratio: float = 1.0,
               conform_policy="expand_aperture") -> None:
        if data_window is not None and not isinstance(data_window, _prism.Window):
            data_window = _prism.Window(**dict(zip(("x", "y", "width", "height"), data_window)))
        self._native.resize(width, height, data_window=data_window, pixel_aspect_ratio=pixel_aspect_ratio,
                            conform_policy=conform_policy)

    def set_aovs(self, aovs) -> None:
        self._native.set_aovs(aovs)

    def set_material_aovs(self, names) -> None:
        """Material AOVs by output name (``render()``; a progressive render restarts)."""
        self._native.set_material_aovs(list(names))

    def set_uv_layout(self, layout) -> None:
        """Renders a UvLayout instead of the camera (None: the camera again)."""
        self._native.set_uv_layout(layout)

    def set_denoise(self, denoise=True, denoised_color: bool = False) -> None:
        with denoiser_hint():
            self._native.set_denoise(_prism.DenoiseSettings() if denoise is True else (denoise or None),
                                     denoised_color)

    def prepare(self) -> None:
        with denoiser_hint():
            self._native.prepare()

    def _tag(self, value):
        value._renderer = self._renderer._native
        return value

    def render(self, progress: Callable | None = None, *, samples: int | None = None, seed: int | None = None,
               allow_uncommitted: bool = False) -> _prism.RenderResult:
        """Renders the scene's last committed revision to completion (blocking,
        the GIL released). ``progress(info)`` runs on a C++ thread about ten
        times a second; returning False cancels (CancelledError), as does
        Ctrl-C (KeyboardInterrupt). ``samples``/``seed`` override the settings
        for this call. A scene with edits since its last commit raises
        InvalidArgumentError unless ``allow_uncommitted``."""
        if not allow_uncommitted and self._scene.pending_edits:
            raise InvalidArgumentError(
                "the scene has edits since its last commit: call scene.commit() (or scene.params.update()) "
                "first, or pass allow_uncommitted=True to render the last committed revision")
        previous = None
        if samples is not None or seed is not None:
            previous = self.settings
            overridden = _copy(previous)
            if samples is not None:
                overridden.samples = samples
            if seed is not None:
                overridden.seed = seed
            self._native.set_settings(overridden)
        try:
            with denoiser_hint():
                return self._tag(self._native.render(progress))
        finally:
            if previous is not None:
                self._native.set_settings(previous)

    def cancel(self) -> None:
        """Stops the running render (batch or progressive) at its next sample boundary."""
        self._native.cancel()

    def start(self, progress: Callable | None = None) -> None:
        """Starts progressive rendering on the session's thread and returns.
        ``progress(info)`` runs at pass boundaries; False cancels (an
        exception too, re-raised by wait())."""
        with denoiser_hint():
            self._native.start(progress)

    def pause(self) -> None:
        self._native.pause()

    def resume(self) -> None:
        self._native.resume()

    def restart(self) -> None:
        self._native.restart()

    def wait(self, timeout: float | None = None) -> _prism.SessionStatus:
        """Waits until the progressive render is not running (or ``timeout``
        seconds passed) and returns its status. Re-raises a failed render's
        error and an exception its progress callback raised; Ctrl-C raises
        KeyboardInterrupt (the render keeps running: cancel() stops it)."""
        status = self._native.wait(-1.0 if timeout is None else float(timeout))
        if status.state == _prism.SessionState.Cancelled:
            self._native._take_callback_error()
        return status

    def status(self) -> _prism.SessionStatus:
        return self._native.status()

    def aov(self, aov="color") -> _prism.Image:
        """A snapshot of the progressive render's last published pass."""
        return self._tag(self._native.aov(aov))

    def material_aov(self, name: str) -> _prism.Image:
        """The progressive render's material AOV, evaluated once per accumulation (empty before)."""
        return self._tag(self._native.material_aov(name))

    def pick(self, x: int, y: int) -> _prism.Pick:
        return self._native.pick(x, y)

    def __enter__(self) -> "Session":
        return self

    def __exit__(self, *exc) -> None:
        self._native.cancel()
        self._native.wait()

    def __repr__(self) -> str:
        device = self.device
        return f"Session(device={device.kind.name}:{device.name!r}, state={self.status().state.name})"


def render(scene: Scene, camera=None, *, width: int | None = None, height: int | None = None, device=None,
           aovs=("color",), progress: Callable | None = None, **kwargs) -> _prism.RenderResult:
    """One render of ``scene`` (committed first if it has pending edits) from
    ``camera``: creates a session, renders and returns the RenderResult.
    Keywords are create_session's (``samples=64, seed=1, adaptive_threshold=0``);
    the size, device and settings default as create_session's (1280x720, ``PRISM_DEVICE``)."""
    if scene.pending_edits or scene.revision == 0:
        scene.commit()
    if camera is None:
        cameras = [entry.handle for entry in scene._entries.values() if entry.kind == "camera"]
        if not cameras:
            raise InvalidArgumentError("render: the scene has no camera (pass camera=...)")
        camera = cameras[0]
    session = scene.renderer.create_session(scene, device=device, width=width, height=height, camera=camera,
                                            aovs=aovs, **kwargs)
    return session.render(progress)
