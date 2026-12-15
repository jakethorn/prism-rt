"""Render each light alone, then mix the images to get new lighting without another render.

    python light_mixer.py --size 256 --spp 64
"""

import argparse
import time

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("--size", type=int, default=256)
parser.add_argument("--spp", type=int, default=64)
parser.add_argument("--output", default="light_mixer.png")
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
quad = np.array([[-6, 0, -6], [6, 0, -6], [6, 0, 6], [-6, 0, 6]], np.float32)
scene.add_mesh(quad, indices=np.array([[0, 2, 1], [0, 3, 2]], np.int32), name="floor_mesh")
scene.add_material(diffuse=(0.6, 0.6, 0.6), name="grey")     # used by every object
scene.add_instance("floor_mesh", materials=["grey"], name="floor")
scene.add_spheres(np.array([[-1.3, 0.7, 0], [0.2, 1.0, -0.4], [1.5, 0.5, 0.6]], np.float32),
                  np.array([0.7, 1.0, 0.5], np.float32), name="balls_shape")
scene.add_instance("balls_shape", materials=["grey"], name="balls")

# The order of the dictionary is the order of the basis images.
LIGHTS = {"key": (4, 5, 4), "fill": (-5, 3, 3), "rim": (0, 4, -5)}
for name, position in LIGHTS.items():
    scene.add_light("rect", width=2, height=2, intensity=1, color=(1, 1, 1),
                    transform=prism.look_at(position, (0, 0.5, 0)), name=name)
scene.add_environment(color=(1, 1, 1), intensity=1.0, name="sky")
scene.add_camera(prism.Camera.look_at((0, 3, 8), (0, 0.6, 0), vertical_fov=32), name="cam")
scene.commit()

# The same seed and sample count for every image, and no clamp, so that the images add up exactly.
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera="cam",
                                  samples=args.spp, seed=1, adaptive_threshold=0.0, indirect_clamp=0.0)
params = scene.params


def render(setup):
    """setup: {light: (r, g, b)} and "sky": a number. Other lights are off."""
    # Only the lights change, so the commit is fast.
    for name in LIGHTS:
        color = setup.get(name, (0, 0, 0))
        params[f"{name}.color"] = tuple(float(c) for c in color)
        params[f"{name}.intensity"] = 1.0 if any(color) else 0.0
    params["sky.intensity"] = float(setup.get("sky", 0.0))
    params.update()
    # float64, for exact sums.
    return np.asarray(session.render().aovs["color"])[..., :3].astype(np.float64)  # RGB; alpha is coverage


# One image per light and colour channel. Light is additive, so a new setup is a weighted sum of
# these images. One render per channel keeps the sum exact in every working space.
start = time.perf_counter()
basis, labels = [], []
for name in LIGHTS:
    for channel in range(3):
        basis.append(render({name: np.eye(3)[channel]}))
        labels.append(f"{name}.{'rgb'[channel]}")
basis.append(render({"sky": 1.0}))
labels.append("sky")
basis = np.stack(basis)                                    # (10, H, W, 3)
print(f"basis: {len(basis)} renders in {time.perf_counter() - start:.1f} s")


def mix(setup):
    """The image of `setup` as a weighted sum of the basis images."""
    weights = [setup.get(name, (0, 0, 0))[channel] for name in LIGHTS for channel in range(3)] + [setup.get("sky", 0.0)]
    return np.tensordot(np.array(weights, np.float64), basis, axes=1)


LOOKS = {
    "studio": {"key": (40, 38, 35), "fill": (8, 9, 12), "rim": (15, 15, 15), "sky": 0.05},
    "sunset": {"key": (60, 22, 6), "fill": (2, 3, 9), "rim": (25, 8, 2), "sky": 0.02},
    "neon": {"key": (2, 30, 45), "fill": (45, 2, 30), "rim": (5, 5, 40), "sky": 0.0},
    "overcast": {"sky": 0.9},
}
start = time.perf_counter()
mixed = {name: mix(setup) for name, setup in LOOKS.items()}
print(f"{len(LOOKS)} looks mixed in {1000 * (time.perf_counter() - start):.1f} ms")

# A real render, to compare with the mix. They differ only by noise.
truth = render(LOOKS["sunset"])
error = np.abs(mixed["sunset"] - truth).mean() / truth.mean()
print(f"sunset: mixed against rendered, mean difference {100 * error:.2f}% (noise of two {args.spp}-spp renders)")

# The inverse problem: find the weights that give this image, by least squares.
A = basis.reshape(len(basis), -1).T
solution, *_ = np.linalg.lstsq(A, truth.ravel(), rcond=None)
print("light settings recovered from the rendered sunset:")
wanted = [LOOKS["sunset"].get(name, (0, 0, 0))[c] for name in LIGHTS for c in range(3)] + [LOOKS["sunset"]["sky"]]
for label, value, target in zip(labels, solution, wanted):
    print(f"  {label:7} {value:7.2f}   (set: {target:g})")

sheet = np.concatenate([mixed[name] for name in LOOKS], axis=1).astype(np.float32)
prism.io.write(args.output, prism.Image(sheet), renderer)
print(f"wrote {args.output}: " + ", ".join(LOOKS))
