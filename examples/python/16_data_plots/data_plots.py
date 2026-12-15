"""Render a scatter plot and a surface plot from NumPy data.

    python data_plots.py
    python data_plots.py --csv points.csv
"""

import argparse

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("--csv", help="rows of x,y,z,label (label: an integer class)")
parser.add_argument("--width", type=int, default=640)
parser.add_argument("--height", type=int, default=480)
parser.add_argument("--spp", type=int, default=96)
args = parser.parse_args()

# MaterialX as text. {0}, {1} and {2} become the colour of the class.
PALETTE = [(0.9, 0.25, 0.2), (0.15, 0.45, 0.85), (0.95, 0.7, 0.1), (0.2, 0.7, 0.4), (0.6, 0.3, 0.75)]
PLASTIC = """<?xml version="1.0"?>
<materialx version="1.39">
  <standard_surface name="surface" type="surfaceshader">
    <input name="base_color" type="color3" value="{0}, {1}, {2}" />
    <input name="specular_roughness" type="float" value="0.25" />
    <input name="coat" type="float" value="0.5" />
  </standard_surface>
  <surfacematerial name="plastic" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>"""

corners = np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], np.float32)
faces = np.array([[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]], np.int32)


def stage(renderer):
    """A scene with a floor, three axis bars, a light and a sky."""
    scene = renderer.create_scene()
    # The floor and the axes are one cube with different scales.
    scene.add_mesh(corners, indices=faces.ravel(), counts=np.full(6, 4, np.int32), name="box")
    scene.add_material(diffuse=(0.8, 0.8, 0.8), name="paper")
    scene.add_material(diffuse=(0.05, 0.05, 0.05), name="ink")
    scene.add_instance("box", transform=prism.scale(4, 0.02, 4) @ prism.translate(0, -1.04, 0),
                       materials=["paper"], name="floor")
    for axis, size in (("x", (1.05, 0.012, 0.012)), ("y", (0.012, 1.05, 0.012)), ("z", (0.012, 0.012, 1.05))):
        offset = [-1.0, -1.0, -1.0]
        offset["xyz".index(axis)] = 0.05
        scene.add_instance("box", transform=prism.scale(*size) @ prism.translate(*offset),
                           materials=["ink"], name=f"axis_{axis}")
    scene.add_light("rect", width=3, height=3, intensity=18, transform=prism.look_at((3, 5, 4), (0, 0, 0)), name="key")
    scene.add_environment(color=(0.55, 0.6, 0.7), name="sky")
    scene.add_camera(prism.Camera.look_at((3.2, 2.2, 4.6), (0, -0.25, 0), vertical_fov=30,
                                          aspect=args.width / args.height), name="cam")
    return scene


def unit(values):
    """Each column scaled to [-1, 1]."""
    low, high = values.min(axis=0), values.max(axis=0)
    return (2 * (values - low) / np.maximum(high - low, 1e-9) - 1).astype(np.float32)


renderer = prism.Renderer()

# 1. Scatter plot. One spheres object holds all points of a class.
if args.csv:
    table = np.loadtxt(args.csv, delimiter=",", ndmin=2)
    xyz, labels = table[:, :3], table[:, 3].astype(int)
else:
    rng = np.random.default_rng(3)
    centers = np.array([[0, 0, 0], [3, 1, 1], [1, 3, -2]], np.float64)
    labels = rng.integers(0, 3, 900)
    xyz = centers[labels] + rng.normal(0, [0.9, 0.5, 0.7], (900, 3))
scene = stage(renderer)
points = unit(xyz)
for label in np.unique(labels):
    # A contiguous float32 array is read without a copy.
    members = np.ascontiguousarray(points[labels == label])
    scene.add_spheres(members, np.full(len(members), 0.035, np.float32), name=f"class{label}_points")
    scene.add_material(mtlx_string=PLASTIC.format(*PALETTE[label % len(PALETTE)]), name=f"class{label}_mat")
    scene.add_instance(f"class{label}_points", materials=[f"class{label}_mat"], name=f"class{label}")
result = prism.render(scene, "cam", width=args.width, height=args.height, device="cpu", samples=args.spp, seed=1)
prism.io.write("scatter.png", result.aovs["color"])
print(f"wrote scatter.png: {len(points)} points in {len(np.unique(labels))} classes, {result.render_seconds:.2f} s")

# 2. Surface plot: a grid with one colour per vertex.
n = 160
x, z = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-1, 1, n))
r = 9 * np.hypot(x, z) + 1e-9
y = np.sin(r) / r                                                         # sin(r) / r
height = (y - y.min()) / (y.max() - y.min())
grid = np.stack([x, 1.6 * height - 1.0, z], axis=-1).reshape(-1, 3).astype(np.float32)
stops = np.array([[0.27, 0.0, 0.33], [0.23, 0.32, 0.55], [0.13, 0.57, 0.55], [0.37, 0.79, 0.38], [0.99, 0.91, 0.14]])
colors = np.stack([np.interp(height.ravel(), np.linspace(0, 1, len(stops)), stops[:, c]) for c in range(3)],
                  axis=-1).astype(np.float32)                             # roughly viridis
i = np.arange(n - 1)
a = (i[:, None] * n + i[None, :]).ravel()
quads = np.stack([a, a + n, a + n + 1, a + 1], axis=-1).astype(np.int32)

scene = stage(renderer)              # a second scene, without the spheres
# `counts` gives each face four vertices. The primvar is (name, array, interpolation); "vertex"
# means one value per point.
scene.add_mesh(grid, indices=quads.ravel(), counts=np.full(len(quads), 4, np.int32),
               primvars=[("displayColor", colors, "vertex")], name="surface_mesh")
# The colour comes from the displayColor primvar.
scene.add_material(diffuse=(1, 1, 1), display_color_primvar=True, name="by_height")
scene.add_instance("surface_mesh", materials=["by_height"], name="surface")
result = prism.render(scene, "cam", width=args.width, height=args.height, device="cpu", samples=args.spp, seed=1)
prism.io.write("surface.png", result.aovs["color"])
print(f"wrote surface.png: {len(quads)} quads, {result.render_seconds:.2f} s")
