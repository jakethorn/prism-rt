"""Find the direction of the sun from an image, by comparing renders with it.

    python fit_by_rendering.py --azimuth 130 --elevation 35
"""

import argparse
import math

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("--azimuth", type=float, default=130.0, help="the hidden sun azimuth, degrees")
parser.add_argument("--elevation", type=float, default=35.0, help="the hidden sun elevation, degrees")
parser.add_argument("--size", type=int, default=192)
parser.add_argument("--spp", type=int, default=16)
parser.add_argument("--output", default="fit.png")
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
quad = np.array([[-8, 0, -8], [8, 0, -8], [8, 0, 8], [-8, 0, 8]], np.float32)
scene.add_mesh(quad, indices=np.array([[0, 2, 1], [0, 3, 2]], np.int32), name="ground_mesh")
scene.add_material(diffuse=(0.7, 0.7, 0.7), name="chalk")
scene.add_instance("ground_mesh", materials=["chalk"], name="ground")
# A unit cube of six quads. The pillars are instances of it.
corners = np.array([[x, y, z] for x in (-1, 1) for y in (0, 1) for z in (-1, 1)], np.float32)
faces = np.array([[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]], np.int32)
scene.add_mesh(corners, indices=faces.ravel(), counts=np.full(6, 4, np.int32), name="box")
# Scale the cube, then move it.
for i, (x, z, height) in enumerate([(-2.0, -1.0, 2.5), (0.5, 0.5, 1.5), (2.5, -1.5, 3.0), (-0.5, 2.5, 1.0)]):
    scene.add_instance("box", transform=prism.scale(0.5, height, 0.5) @ prism.translate(x, 0, z),
                       materials=["chalk"], name=f"pillar{i}")
# A distant light has a direction and no position. With normalize, the intensity does not depend on
# the angular size.
scene.add_light("distant", angle=1.0, intensity=2.5, normalize=True, name="sun")
scene.add_environment(color=(0.2, 0.25, 0.35), name="sky")
scene.add_camera(prism.Camera.look_at((0, 11, 8), (0, 0.5, 0), vertical_fov=38), name="cam")
scene.commit()

# All renders use the same seed and number of samples. Two images then differ only because the sun
# moved.
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera="cam",
                                  samples=args.spp, seed=1, adaptive_threshold=0.0)
renders = 0


def picture(azimuth, elevation):
    """The scene with the sun at (azimuth, elevation)."""
    global renders
    a, e = math.radians(azimuth), math.radians(elevation)
    direction = (math.cos(e) * math.cos(a), math.sin(e), math.cos(e) * math.sin(a))
    # The sun is at `direction` and looks at the origin.
    scene.params["sun.transform"] = prism.look_at(direction, (0, 0, 0))
    scene.params.update()                        # only the light changes
    renders += 1
    # float64, for the squared error.
    return np.asarray(session.render().aovs["color"])[..., :3].astype(np.float64)  # RGB; alpha is coverage


# The target: a render with the hidden direction.
target = picture(args.azimuth, args.elevation)


def loss(guess):
    """Mean squared error against the target, in linear radiance."""
    return float(((picture(*guess) - target) ** 2).mean())


# Test 24 directions. From the best one, try a step each way on each axis, and halve the step when
# no step is better.
scan = [(azimuth, elevation) for azimuth in range(0, 360, 45) for elevation in (20, 45, 70)]
guess = np.array(min(scan, key=loss), np.float64)
first = picture(*guess)
best, step = loss(guess), 16.0
print(f"scan: best of {len(scan)} is azimuth {guess[0]:.0f}, elevation {guess[1]:.0f} (loss {best:.2e})")
while step > 0.2:
    improved = False
    for axis in (0, 1):
        for sign in (1, -1):
            trial = guess.copy()
            trial[axis] += sign * step
            trial[1] = min(max(trial[1], 2.0), 88.0)
            value = loss(trial)
            if value < best:
                guess, best, improved = trial, value, True
                break
    if not improved:
        step /= 2
    print(f"  step {step:5.2f}: azimuth {guess[0] % 360:7.2f}, elevation {guess[1]:6.2f}, loss {best:.2e}")

print(f"hidden: azimuth {args.azimuth:.2f}, elevation {args.elevation:.2f}")
print(f"found:  azimuth {guess[0] % 360:.2f}, elevation {guess[1]:.2f} in {renders} renders "
      f"of {args.size}x{args.size} at {args.spp} spp")
strip = np.concatenate([target, first, picture(*guess)], axis=1).astype(np.float32)
prism.io.write(args.output, prism.Image(strip), renderer)
print(f"wrote {args.output}: target | best of the scan | fitted")
