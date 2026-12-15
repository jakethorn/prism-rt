"""Find how many samples a scene needs to reach a given quality, with and without denoising.

    python denoise_budget.py assets/scenes/CornellBox.usda --camera /World/Camera --target 45
"""

import argparse

import numpy as np
import prismrt as prism
import prismrt.usd      # optional: prism.usd also loads on first use

parser = argparse.ArgumentParser()
parser.add_argument("scene", help="a USD file")
parser.add_argument("--camera", required=True, help="the camera's prim path")
parser.add_argument("--size", type=int, default=256)
parser.add_argument("--reference-spp", type=int, default=2048)
parser.add_argument("--target", type=float, default=45.0, help="PSNR in dB to reach")
parser.add_argument("--output", default="denoise_budget.png")
args = parser.parse_args()

renderer = prism.Renderer()
# Stop early if this build has no denoiser.
capabilities = renderer.capabilities()
if not capabilities.denoising:
    print(f"{capabilities.denoising_note}: nothing to measure")
    raise SystemExit(0)
# default_dome lights a scene that has no light.
scene = renderer.create_scene(default_dome=True, default_dome_texture=prism.usd.default_dome_texture())
prism.usd.load(scene, args.scene)
scene.commit()


def psnr(image, reference):
    """PSNR of x / (1 + x), so that very bright pixels do not dominate."""
    a, b = image / (1 + image), reference / (1 + reference)
    return float(-10 * np.log10(((a - b) ** 2).mean() + 1e-12))


# The reference has its own seed.
reference = np.asarray(prism.render(scene, args.camera, width=args.size, height=args.size, device="cpu",
                                    samples=args.reference_spp, seed=99, adaptive_threshold=0.0)
                       .aovs["color"])[..., :3].astype(np.float64)
# denoise=True adds the "denoised" AOV; "color" stays raw. The denoiser uses "albedo" and "normal"
# to keep detail. Adaptive sampling is off, so that each sample count is exact.
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera=args.camera,
                                  seed=1, adaptive_threshold=0.0, denoise=True,
                                  aovs=["color", "denoised", "albedo", "normal"])
print(f"denoiser: {session.render(samples=1).denoiser or 'none in this build'}")

counts = [1, 2, 4, 8, 16, 32, 64, 128, 256]
rows, panels = [], []
print(f"{'spp':>5} {'raw dB':>8} {'denoised dB':>12} {'render s':>9} {'denoise ms':>11}")
for spp in counts:
    result = session.render(samples=spp)
    raw = np.asarray(result.aovs["color"])[..., :3].astype(np.float64)
    clean = np.asarray(result.aovs["denoised"])[..., :3].astype(np.float64)
    rows.append((spp, psnr(raw, reference), psnr(clean, reference)))
    print(f"{spp:5d} {rows[-1][1]:8.2f} {rows[-1][2]:12.2f} {result.render_seconds:9.2f} {result.denoise_milliseconds:11.1f}")
    if spp in (1, 16, 256):
        panels.append(np.concatenate([raw, clean], axis=0))


def samples_for(target, column):
    """The sample count that reaches `target` dB, interpolated in log2(spp)."""
    values = [row[column] for row in rows]
    if values[0] >= target:
        return f"{counts[0]} or fewer"
    if max(values) < target:
        return f"more than {counts[-1]}"
    return f"about {2 ** np.interp(target, values, np.log2(counts)):.0f}"


print(f"to reach {args.target:g} dB: raw {samples_for(args.target, 1)} spp, denoised {samples_for(args.target, 2)} spp")
panels.append(np.concatenate([reference, reference], axis=0))
prism.io.write(args.output, prism.Image(np.concatenate(panels, axis=1).astype(np.float32)), renderer)
print(f"wrote {args.output}: 1, 16, 256 spp and the reference; raw above, denoised below")
