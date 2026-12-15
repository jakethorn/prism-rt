"""Render with depth of field, and focus on the object under a pixel.

    python click_to_focus.py --f-stop 1.4
"""

import argparse

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("--width", type=int, default=480)
parser.add_argument("--height", type=int, default=270)
parser.add_argument("--spp", type=int, default=128)
parser.add_argument("--f-stop", type=float, default=1.4)
parser.add_argument("--output", default="rack_focus.png")
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
quad = np.array([[-30, 0, -60], [30, 0, -60], [30, 0, 10], [-30, 0, 10]], np.float32)
scene.add_mesh(quad, indices=np.array([[0, 2, 1], [0, 3, 2]], np.int32), name="floor_mesh")
scene.add_material(diffuse=(0.45, 0.45, 0.45), name="floor_mat")
scene.add_instance("floor_mesh", materials=["floor_mat"], name="floor")
scene.add_spheres(np.zeros((1, 3), np.float32), np.ones(1, np.float32), name="ball")
rng = np.random.default_rng(5)
# Nine balls in a diagonal row.
for i in range(9):
    scene.add_material(diffuse=tuple(rng.uniform(0.15, 0.9, 3)), name=f"paint{i}")
    scene.add_instance("ball", transform=prism.scale(0.5) @ prism.translate(-2.4 + 0.9 * i, 0.5, 2.0 - 2.6 * i),
                       materials=[f"paint{i}"], name=f"ball{i}")
# With normalize, the intensity does not depend on the angular size.
scene.add_light("distant", angle=2.0, intensity=2.5, normalize=True, transform=prism.look_at((2, 4, 3), (0, 0, 0)), name="sun")
scene.add_environment(color=(0.5, 0.6, 0.8), name="sky")
eye, target = np.array([0.0, 1.4, 6.0]), np.array([1.2, 0.5, -8.0])
# A long lens and a small f-stop give a strong blur. Lens values are in tenths of a scene unit.
# vertical_fov keeps the view the same for any focal length.
lens = prism.Camera.look_at(eye, target, focal_length=4.0, vertical_fov=20, aspect=args.width / args.height)
scene.add_camera(lens, name="cam")
scene.commit()

# Depth of field needs many samples.
session = renderer.create_session(scene, device="cpu", width=args.width, height=args.height, camera="cam",
                                  samples=args.spp, seed=1, adaptive_threshold=0.0)
forward = (target - eye) / np.linalg.norm(target - eye)

# pick() works only in a session started with start(). One sample is enough for it.
picker = renderer.create_session(scene, device="cpu", width=args.width, height=args.height, camera="cam", samples=1)
picker.start()
picker.wait(5.0)
panels = []
for x_fraction, y_fraction in ((0.25, 0.6), (0.5, 0.5), (0.655, 0.44)):
    x, y = int(x_fraction * args.width), int(y_fraction * args.height)
    hit = picker.pick(x, y)
    if not hit.hit:
        print(f"pixel ({x}, {y}): nothing there")
        continue
    # The focus distance is measured along the view axis.
    distance = float(np.dot(np.array(hit.position) - eye, forward))
    scene.update_camera("cam", f_stop=args.f_stop, focus_distance=distance)     # no commit needed
    image = np.asarray(session.render().aovs["color"]).copy()
    # Mark the pixel with a red cross.
    image[max(y - 6, 0):y + 7, x] = image[y, max(x - 6, 0):x + 7] = (4.0, 0.2, 0.2, 1.0)
    panels.append(image)
    print(f"pixel ({x}, {y}): {scene.name_of(hit.instance)}, focus distance {distance:.2f} at f/{args.f_stop:g}")

picker.cancel()
picker.wait()
prism.io.write(args.output, prism.Image(np.concatenate(panels, axis=0)), renderer)
print(f"wrote {args.output}")
