"""Simulate balls that bounce in a box and render them with motion blur.

    python simulation_motion_blur.py --frames 24 --out bounce
"""

import argparse
import pathlib

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("--frames", type=int, default=12)
parser.add_argument("--balls", type=int, default=14)
parser.add_argument("--width", type=int, default=480)
parser.add_argument("--height", type=int, default=320)
parser.add_argument("--spp", type=int, default=96)
parser.add_argument("--shutter", type=float, default=0.5, help="open fraction of a frame (0.5 = 180 degrees)")
parser.add_argument("--out", default="bounce")
parser.add_argument("--device", default="cpu", help="cpu, vulkan, metal or auto")
args = parser.parse_args()

out = pathlib.Path(args.out)
out.mkdir(parents=True, exist_ok=True)
rng = np.random.default_rng(11)
# Simulation steps per frame, frames per second, and half the width of the box.
SUBSTEPS, FPS, HALF = 4, 24.0, 3.0                     # the box is [-HALF, HALF] in x and z

radius = rng.uniform(0.18, 0.4, args.balls)
position = np.stack([rng.uniform(-2.5, 2.5, args.balls), rng.uniform(1.0, 4.0, args.balls),
                     rng.uniform(-2.5, 2.5, args.balls)], axis=-1)
velocity = rng.normal(0, 10.0, (args.balls, 3))


def step(dt):
    """Gravity, then reflection off the floor and the four walls, with a small energy loss."""
    velocity[:, 1] -= 9.81 * dt
    position[:] += velocity * dt
    below = position[:, 1] < radius
    position[below, 1] = 2 * radius[below] - position[below, 1]
    velocity[below, 1] *= -0.9
    for axis in (0, 2):
        for sign in (-1, 1):
            outside = sign * position[:, axis] > HALF - radius
            position[outside, axis] = sign * 2 * (HALF - radius[outside]) - position[outside, axis]
            velocity[outside, axis] *= -0.9


renderer = prism.Renderer()
scene = renderer.create_scene()
quad = np.array([[-HALF, 0, -HALF], [HALF, 0, -HALF], [HALF, 0, HALF], [-HALF, 0, HALF]], np.float32)
scene.add_mesh(quad, indices=np.array([[0, 2, 1], [0, 3, 2]], np.int32), name="floor_mesh")
scene.add_material(diffuse=(0.5, 0.5, 0.5), name="floor_mat")
scene.add_instance("floor_mesh", materials=["floor_mat"], name="floor")
# One sphere, and one instance per ball. Only the transforms move.
scene.add_spheres(np.zeros((1, 3), np.float32), np.ones(1, np.float32), name="ball")
for i in range(args.balls):
    scene.add_material(diffuse=tuple(rng.uniform(0.1, 0.9, 3)), name=f"paint{i}")
    scene.add_instance("ball", materials=[f"paint{i}"], name=f"ball{i}")
scene.add_light("rect", width=5, height=5, intensity=12, transform=prism.look_at((2, 8, 3), (0, 0, 0)), name="key")
scene.add_environment(color=(0.3, 0.35, 0.45), name="sky")
scene.add_camera(prism.Camera.look_at((0, 4.5, 10.5), (0, 1.5, 0), vertical_fov=34,
                                      aspect=args.width / args.height), name="cam")
scene.commit()

# The shutter is open from time 0 to `--shutter`, in frames. With the default closed shutter there
# is no blur.
session = renderer.create_session(scene, device=args.device, width=args.width, height=args.height, camera="cam",
                                  samples=args.spp, adaptive_threshold=0.0,
                                  shutter=prism.Shutter(open=0.0, close=args.shutter))
if not session.device.motion_blur:
    print(f"note: the {session.device.name} device does not blur; frames will be sharp")

for frame in range(args.frames):
    # The positions at each step, from the start of the frame (time 0) to its end (time 1).
    samples = [position.copy()]
    for _ in range(SUBSTEPS):
        step(1.0 / (FPS * SUBSTEPS))
        samples.append(position.copy())
    for i in range(args.balls):
        # A list of (time, matrix) pairs makes a moving transform.
        scene.set_transform(f"ball{i}", [(s / SUBSTEPS, prism.scale(radius[i]) @ prism.translate(*samples[s][i]))
                                         for s in range(SUBSTEPS + 1)])
    scene.commit()                                     # only transforms changed
    # A different seed for each frame, so that the noise does not stand still in a video.
    result = session.render(seed=frame + 1)
    prism.io.write(out / f"frame_{frame:04d}.png", result.aovs["color"])
    fastest = np.linalg.norm(velocity, axis=1).max()
    print(f"frame {frame + 1}/{args.frames}: fastest ball {fastest:.1f} units/s, {result.render_seconds:.2f} s")

print(f"wrote {args.frames} frames to {out}/ (ffmpeg -framerate 24 -i {out}/frame_%04d.png bounce.mp4)")
