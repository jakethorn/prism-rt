"""Image files of render results (prism_io; docs/color_management.md, "Outputs").

EXR files hold every layer as linear floats in the renderer's working space;
other formats (PNG, JPEG, ...) the colour, display-encoded through the
renderer's display and view.
"""

from __future__ import annotations

import os

from . import _prism

__all__ = ["write", "to_display", "is_multi_channel_format"]

is_multi_channel_format = _prism.is_multi_channel_format


def write(path, value, renderer=None, *, layers=None, multi_part: bool = False, aov=None,
          oiio_attributes=None) -> list[str]:
    """Writes a RenderResult (every AOV, or ``layers``) or one Image (as
    ``aov``) to ``path``; returns the warnings. ``renderer``: the Renderer
    whose colour management applies (default: the one that rendered it).

    ``oiio_attributes``: a dict of OpenImageIO attributes of the file (int,
    float or str values), e.g. ``{"compression": "dwaa:45"}`` (EXR),
    ``{"compression": "jpeg:90", "jpeg:subsampling": "4:4:4"}`` (JPEG) or
    ``{"png:compressionLevel": 6}``. 8-bit colour outputs are dithered by
    default; ``{"oiio:dither": 0}`` turns it off. Formats ignore the
    attributes they do not use; the colour space tags are PrismRT's own."""
    native = getattr(renderer, "_native", renderer)
    if native is None:
        native = getattr(value, "_renderer", None)
    if isinstance(value, _prism.RenderResult):
        return value.write(os.fspath(path), native, layers=layers, multi_part=multi_part,
                           oiio_attributes=oiio_attributes)
    return value.write(os.fspath(path), native, aov=aov, oiio_attributes=oiio_attributes)


def to_display(value, renderer=None):
    """The colour of a RenderResult (color, else denoised) or of an Image,
    display-encoded as 8-bit files are: through the renderer's display and
    view, clamped to [0, 1], RGBA keeping its alpha. Returns a float32 Image
    (``np.asarray(image)``; times 255 for 8-bit values). ``renderer``: the
    Renderer whose colour management applies (default: the one that
    rendered it)."""
    native = getattr(renderer, "_native", renderer)
    if native is None:
        native = getattr(value, "_renderer", None)
    return value.to_display(native)
