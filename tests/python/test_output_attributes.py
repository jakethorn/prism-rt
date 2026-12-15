"""prism.io.write(oiio_attributes=...): OpenImageIO attributes of the file, and
the dither of 8-bit colour outputs (on by default, oiio:dither=0 turns it off).
The same defaults as the command line (tests/hydra/render_settings_test.cpp)."""

from __future__ import annotations

import numpy as np
import pytest

import prismrt as prism


def ramp() -> prism.Image:
    """A smooth ramp across about three 8-bit display levels."""
    row = 0.20 + 0.004 * np.arange(512, dtype=np.float32) / 512
    return prism.Image(np.ascontiguousarray(np.broadcast_to(row[None, :, None], (16, 512, 3)), dtype=np.float32))


def jpeg_luma_sampling(path) -> int:
    """The sampling factors byte of the first component of a baseline JPEG."""
    data = path.read_bytes()
    position = 2
    while position < len(data):
        marker = data[position + 1]
        length = int.from_bytes(data[position + 2:position + 4], "big")
        if marker in (0xC0, 0xC1, 0xC2):
            return data[position + 11]  # precision, height, width, count, then id and sampling
        position += 2 + length
    raise AssertionError("no frame header")


def test_dither_default_and_off(renderer, output_dir):
    image = ramp()
    first, second, off = (output_dir / name for name in ("dither_a.png", "dither_b.png", "dither_off.png"))
    assert prism.io.write(first, image, renderer) == []
    assert prism.io.write(second, image, renderer) == []
    assert prism.io.write(off, image, renderer, oiio_attributes={"oiio:dither": 0}) == []
    assert first.read_bytes() == second.read_bytes()  # deterministic
    assert first.read_bytes() != off.read_bytes()     # the default dithers
    # Image.write takes the same dictionary.
    again = output_dir / "dither_off_method.png"
    image.write(str(again), renderer, oiio_attributes={"oiio:dither": 0})
    assert again.read_bytes() == off.read_bytes()


def test_jpeg_settings(renderer, output_dir):
    image = ramp()
    full = output_dir / "q98.jpg"
    small = output_dir / "q30.jpg"
    prism.io.write(full, image, renderer, oiio_attributes={"compression": "jpeg:98", "jpeg:subsampling": "4:4:4"})
    prism.io.write(small, image, renderer, oiio_attributes={"compression": "jpeg:30", "jpeg:subsampling": "4:2:0"})
    assert jpeg_luma_sampling(full) == 0x11
    assert jpeg_luma_sampling(small) == 0x22
    assert full.stat().st_size > small.stat().st_size


def test_exr_compression_and_types(renderer, output_dir):
    image = ramp()
    path = output_dir / "piz.exr"
    prism.io.write(path, image, renderer, oiio_attributes={"compression": "piz", "unused": 1.5, "flag": True})
    assert b"compression\0compression\0\x01\0\0\0\x04" in path.read_bytes()  # PIZ_COMPRESSION


def test_invalid_attributes(renderer, output_dir):
    image = ramp()
    with pytest.raises(Exception):
        prism.io.write(output_dir / "bad.png", image, renderer, oiio_attributes={"a": [1, 2]})
    with pytest.raises(Exception):
        prism.io.write(output_dir / "bad.png", image, renderer, oiio_attributes={"": 1})
    with pytest.raises(Exception):
        prism.io.write(output_dir / "bad.png", image, renderer, oiio_attributes=[("a", 1)])
