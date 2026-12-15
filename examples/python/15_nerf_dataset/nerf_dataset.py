"""Render a model from many positions and write the exact cameras, masks, depth and a point cloud, for
NeRF and Gaussian splatting tools.

    python nerf_dataset.py [model.gltf] --views 40 --out pawn_nerf
"""

import argparse
import json
import math
import pathlib

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("model", nargs="?", default=str(pathlib.Path(__file__).resolve().parents[1] / "assets" / "pawn.gltf"),
                    help="a .gltf / .glb file (default: the pawn)")
parser.add_argument("--views", type=int, default=24)
parser.add_argument("--size", type=int, default=400)
parser.add_argument("--spp", type=int, default=64)
parser.add_argument("--fov", type=float, default=35.0)
parser.add_argument("--out", default="nerf_dataset")
args = parser.parse_args()

out = pathlib.Path(args.out)
(out / "images").mkdir(parents=True, exist_ok=True)

renderer = prism.Renderer()
scene = renderer.create_scene()
prism.gltf.load(scene, args.model, name="model")        # +Y is up in glTF too
scene.add_environment(color=(0.9, 0.9, 0.9), name="sky")                 # soft light and a plain background
scene.add_light("distant", angle=5.0, intensity=1.5, normalize=True, transform=prism.look_at((1, 2, 1.5), (0, 0, 0)), name="sun")
# One camera for every view. Camera edits need no commit.
camera = scene.add_camera(prism.Camera.look_at((0, 0, 1), (0, 0, 0), vertical_fov=90), name="cam")
scene.commit()

# Find the bounds of the model. Small renders from six sides and several distances give points on
# its surface (Pworld).
probe = renderer.create_session(scene, device="cpu", width=32, height=32, camera="cam", samples=1,
                                aovs=["Pworld", "cameraDepth"])
hits = []
for distance in (1.0, 8.0, 64.0, 512.0, 4096.0):
    for axis in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
        eye = distance * np.array(axis, np.float64)
        up = (0, 0, 1) if axis[1] else (0, 1, 0)
        scene.update_camera("cam", camera_to_world=prism.look_at(eye, (0, 0, 0), up=up))
        result = probe.render()
        # cameraDepth is infinity where the ray hit nothing, so isfinite is the mask of the model.
        mask = np.isfinite(np.asarray(result.aovs["cameraDepth"])[..., 0])
        hits.append(np.asarray(result.aovs["Pworld"])[mask])
hits = np.concatenate(hits)
low, high = hits.min(axis=0), hits.max(axis=0)
center, radius = (low + high) / 2, float(np.linalg.norm(high - low)) / 2
print(f"bounds from {len(hits)} probe hits: centre {np.round(center, 3)}, radius {radius:.3f}")

# Cameras on a sphere around the model. At this distance the model fits the view, with a 10% margin.
distance = 1.1 * radius / math.sin(math.radians(args.fov) / 2)
# Used only for its lens values: look_at converts the field of view.
lens = prism.Camera.look_at((0, 0, 1), (0, 0, 0), vertical_fov=args.fov, aspect=1.0)
# adaptive_threshold=0: the same number of samples in every pixel.
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera="cam",
                                  samples=args.spp, adaptive_threshold=0.0,
                                  aovs=["color", "cameraDepth", "Pworld"])
# Focal length in pixels.
focal_pixels = 0.5 * args.size / math.tan(math.radians(args.fov) / 2)
frames, cloud = [], []
for i in range(args.views):
    y = 1.0 - 1.5 * (i + 0.5) / args.views                               # 1 .. -0.5
    ring, angle = math.sqrt(1 - y * y), i * math.pi * (3 - math.sqrt(5))
    eye = center + distance * np.array([ring * math.cos(angle), y, ring * math.sin(angle)])
    camera_to_world = prism.look_at(eye, center)
    scene.update_camera("cam", camera_to_world=camera_to_world, focal_length=lens.focal_length,
                        horizontal_aperture=lens.horizontal_aperture, vertical_aperture=lens.vertical_aperture)
    result = session.render(seed=i + 1)                  # different noise in each view

    color = np.asarray(result.aovs["color"])[..., :3]   # RGB; alpha is coverage
    depth = np.asarray(result.aovs["cameraDepth"])[..., 0]
    mask = np.isfinite(depth)
    prism.io.write(out / "images" / f"{i:04d}.png", result.aovs["color"])
    np.save(out / "images" / f"{i:04d}_mask.npy", mask)
    np.save(out / "images" / f"{i:04d}_depth.npy", np.where(mask, depth, 0))
    # NeRF tools use column vectors, so they need the transpose of the PrismRT matrix.
    frames.append({"file_path": f"images/{i:04d}.png", "transform_matrix": camera_to_world.T.tolist()})
    # The visible surface of this view, for the point cloud.
    pick = np.flatnonzero(mask.ravel())[:: max(1, mask.sum() // 4000)]   # about 4000 points per view
    cloud.append(np.concatenate([np.asarray(result.aovs["Pworld"]).reshape(-1, 3)[pick],
                                 color.reshape(-1, 3)[pick]], axis=1))
    print(f"view {i + 1}/{args.views}: {mask.mean():5.1%} of the pixels on the model, {result.render_seconds:.2f} s")

(out / "transforms.json").write_text(json.dumps({
    "camera_model": "OPENCV", "w": args.size, "h": args.size,
    "fl_x": focal_pixels, "fl_y": focal_pixels, "cx": args.size / 2, "cy": args.size / 2,
    "camera_angle_x": math.radians(args.fov), "aabb_scale": 1,
    "scene_center": center.tolist(), "scene_radius": radius, "frames": frames}, indent=1))

cloud = np.concatenate(cloud)
# The colours are linear. A gamma of 2.2 is close enough to sRGB for a viewer.
rgb = (255 * np.clip(cloud[:, 3:], 0, 1) ** (1 / 2.2)).astype(np.uint8)
with open(out / "points.ply", "wb") as ply:
    ply.write(("ply\nformat binary_little_endian 1.0\n" f"element vertex {len(cloud)}\n"
               "property float x\nproperty float y\nproperty float z\n"
               "property uchar red\nproperty uchar green\nproperty uchar blue\nend_header\n").encode())
    vertices = np.empty(len(cloud), dtype=[("p", "<f4", 3), ("c", "u1", 3)])
    vertices["p"], vertices["c"] = cloud[:, :3], rgb
    ply.write(vertices.tobytes())
print(f"wrote {out}/transforms.json ({len(frames)} views), images/, points.ply ({len(cloud)} points)")
