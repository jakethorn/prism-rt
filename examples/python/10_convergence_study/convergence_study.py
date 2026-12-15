"""Measure how the noise decreases as the number of samples increases.

    python convergence_study.py assets/scenes/CornellBox.usda --camera /World/Camera
"""

import argparse

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("scene")
parser.add_argument("--camera", required=True)
parser.add_argument("--size", type=int, default=128)
parser.add_argument("--reference-spp", type=int, default=2048)
parser.add_argument("--device", default="cpu")
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
prism.usd.load(scene, args.scene)
scene.commit()
# adaptive_threshold=0 gives every pixel the exact number of samples.
session = renderer.create_session(scene, device=args.device, width=args.size, height=args.size,
                                  camera=args.camera, adaptive_threshold=0.0)

# render(samples=, seed=) changes both values for one call. The reference has its own seed. copy()
# keeps it, because the images are views.
reference = np.asarray(session.render(samples=args.reference_spp, seed=12345).aovs["color"])[..., :3].copy()
print(f"reference: {args.reference_spp} spp")

spps, errors = [], []
for spp in (1, 2, 4, 8, 16, 32, 64, 128):
    rmse = []
    for seed in range(3):                                         # different noise each time
        image = np.asarray(session.render(samples=spp, seed=seed).aovs["color"])[..., :3]
        # RMSE of linear values.
        rmse.append(float(np.sqrt(np.mean((image - reference) ** 2))))
    spps.append(spp)
    errors.append(np.mean(rmse))
    print(f"{spp:4} spp: RMSE {errors[-1]:.5f}")

# The error of random samples has a slope of -0.5 on logarithmic axes. The low-discrepancy samples
# of PrismRT can be steeper. Noise in the reference makes the curve flatter.
slope = np.polyfit(np.log(spps), np.log(errors), 1)[0]
print(f"error slope {slope:.2f} (plain Monte Carlo: -0.50; steeper means the low-discrepancy samples beat "
      "random ones, flatter means bias, fireflies or a noisy reference dominate)")
