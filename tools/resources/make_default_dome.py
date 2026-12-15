"""Writes resources/default_dome/default_dome.hdr: PrismRT's own default dome
texture, a procedural sky (a blue gradient over a white horizon, a soft sun
and a grey ground), used when USD's default dome texture is not available.

    python tools/resources/make_default_dome.py [output.hdr]

A latitude-longitude image (the top row looks up, +Y), linear Rec.709,
written as an uncompressed Radiance RGBE file. Only NumPy is needed.
The output is deterministic, so running it again rewrites the same file.
"""

from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

WIDTH, HEIGHT = 512, 256
SUN_ELEVATION_DEGREES = 40.0
SUN_AZIMUTH_DEGREES = 60.0
SUN_RADIUS_DEGREES = 2.0
SUN_RADIANCE = 40.0


def sky() -> np.ndarray:
    v = (np.arange(HEIGHT) + 0.5) / HEIGHT
    u = (np.arange(WIDTH) + 0.5) / WIDTH
    theta = v[:, None] * np.pi                # 0 up, pi down
    phi = u[None, :] * 2.0 * np.pi
    direction = np.stack([np.sin(theta) * np.cos(phi) * np.ones_like(phi),
                          np.cos(theta) * np.ones_like(phi),
                          np.sin(theta) * np.sin(phi)], axis=-1)
    up = direction[..., 1]

    zenith = 1.5 * np.array([0.22, 0.38, 0.85])
    horizon = 1.5 * np.array([0.95, 0.95, 0.92])
    ground = 1.5 * np.array([0.22, 0.20, 0.17])
    t = np.clip(up, 0.0, 1.0) ** 0.45
    color = horizon * (1.0 - t[..., None]) + zenith * t[..., None]
    # The ground darkens a little away from the horizon.
    below = up < 0.0
    shade = 0.85 + 0.15 * np.exp(up * 6.0)
    color[below] = (ground * shade[..., None])[below]

    elevation = np.radians(SUN_ELEVATION_DEGREES)
    azimuth = np.radians(SUN_AZIMUTH_DEGREES)
    sun = np.array([np.cos(elevation) * np.cos(azimuth), np.sin(elevation), np.cos(elevation) * np.sin(azimuth)])
    angle = np.degrees(np.arccos(np.clip(direction @ sun, -1.0, 1.0)))
    # A disc with a soft edge, and a glow around it over the sky.
    disc = np.clip((SUN_RADIUS_DEGREES + 0.5 - angle) / 1.0, 0.0, 1.0)
    glow = 0.6 * np.exp(-angle / 6.0) + 0.15 * np.exp(-angle / 30.0)
    color = color + np.where(up[..., None] >= 0.0, glow[..., None] * np.array([1.0, 0.92, 0.8]), 0.0)
    color = color + disc[..., None] * SUN_RADIANCE * np.array([1.0, 0.95, 0.88])
    return color.astype(np.float32)


def rgbe(color: np.ndarray) -> np.ndarray:
    brightest = color.max(axis=-1)
    mantissa, exponent = np.frexp(brightest)
    scale = np.where(brightest > 1e-32, mantissa * 256.0 / np.maximum(brightest, 1e-32), 0.0)
    out = np.zeros(color.shape[:-1] + (4,), np.uint8)
    out[..., :3] = np.clip(color * scale[..., None], 0, 255).astype(np.uint8)
    out[..., 3] = np.where(brightest > 1e-32, exponent + 128, 0).astype(np.uint8)
    return out


def main() -> int:
    root = Path(__file__).resolve().parents[2]
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "resources/default_dome/default_dome.hdr"
    output.parent.mkdir(parents=True, exist_ok=True)
    header = f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {HEIGHT} +X {WIDTH}\n".encode("ascii")
    output.write_bytes(header + rgbe(sky()).tobytes())
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
