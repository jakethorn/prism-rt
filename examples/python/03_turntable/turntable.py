"""Move the camera around a USD scene and write one image per step.

    python turntable.py assets/scenes/InOneWeekend.usda --frames 24
"""

import argparse
import math

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("scene")
parser.add_argument("--frames", type=int, default=36)
parser.add_argument("--width", type=int, default=480)
parser.add_argument("--height", type=int, default=480)
parser.add_argument("--spp", type=int, default=32)
parser.add_argument("--device", default="cpu", help="cpu, vulkan, metal or auto")
parser.add_argument("--radius", type=float, default=None,
                    help="distance from the camera to the orbit centre (default: what the centre pixel hits)")
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
loaded = prism.usd.load(scene, args.scene)
scene.commit()           # the only commit: camera edits need none

# A small render of cameraDepth gives the distance to the object in the centre of the view. That
# point is the orbit centre.
start_id = next(iter(loaded.cameras))
start = scene.camera(start_id)
camera_to_world = prism.Camera.transform(start)
# Row 3 is the position and row 2 the local +Z axis. Cameras look along -Z.
eye = camera_to_world[3, :3]
forward = -camera_to_world[2, :3] / np.linalg.norm(camera_to_world[2, :3])
probe = renderer.create_session(scene, device=args.device, width=33, height=33, camera=start_id, samples=1,
                                aovs=["color", "cameraDepth", "primId"]).render()
hit = np.asarray(probe.aovs["primId"])[16, 16, 0] >= 0          # the centre pixel of a 33x33 image
distance = float(np.asarray(probe.aov("cameraDepth"))[16, 16, 0]) if hit else 10.0
target = eye + forward * (args.radius or distance)
height = eye[1]                                  # keep the height of the original camera

# A camera with the lens of the one in the file.
camera = scene.add_camera(prism.Camera.from_matrix(camera_to_world, focal_length=start.focal_length,
                                                   vertical_aperture=start.vertical_aperture,
                                                   horizontal_aperture=start.horizontal_aperture),
                          name="orbit")
# One session renders every frame.
session = renderer.create_session(scene, device=args.device, width=args.width, height=args.height, camera=camera,
                                  samples=args.spp, seed=1)

for frame in range(args.frames):
    angle = 2 * math.pi * frame / args.frames
    offset = (eye - target)
    rotated = (offset[0] * math.cos(angle) - offset[2] * math.sin(angle), 0.0,
               offset[0] * math.sin(angle) + offset[2] * math.cos(angle))
    position = (target[0] + rotated[0], height, target[2] + rotated[2])
    # Camera edits need no commit().
    scene.update_camera("orbit", camera_to_world=prism.look_at(position, target))
    session.set_camera("orbit")                  # use this camera for the next render
    result = session.render()
    prism.io.write(f"turntable_{frame:03d}.png", result.aovs["color"])
    print(f"frame {frame + 1}/{args.frames}: {result.render_seconds:.2f} s")
