"""Render a glTF model with its own material, then with MaterialX materials.

    python gltf_material_swap.py [model.gltf]
"""

import argparse
import pathlib

import numpy as np
import prismrt as prism

ASSETS = pathlib.Path(__file__).resolve().parents[3] / "assets"
PAWN = pathlib.Path(__file__).resolve().parents[1] / "assets" / "pawn.gltf"

parser = argparse.ArgumentParser()
parser.add_argument("model", nargs="?", default=str(PAWN), help="a .gltf / .glb file (default: the pawn)")
parser.add_argument("--looks", nargs="*", default=[str(ASSETS / "materials/standard_surface_marble_solid.mtlx"),
                                                     str(ASSETS / "materials/open_pbr_car_paint.mtlx")])
parser.add_argument("--size", type=int, default=320)
parser.add_argument("--spp", type=int, default=64)
args = parser.parse_args()

renderer = prism.Renderer()
scene = renderer.create_scene()
# Adds the mesh, the materials and the instance "model.instance".
model = prism.gltf.load(scene, args.model, name="model")
print(model)

scene.add_environment(color=(0.6, 0.6, 0.65), name="sky")
scene.add_light("distant", angle=3.0, intensity=2.0, normalize=True, transform=prism.look_at((1, 2, 1), (0, 0, 0)), name="sun")
scene.add_camera(prism.Camera.look_at((2.2, 1.8, 2.8), (0.1, 0.7, 0), vertical_fov=35), name="cam")  # fits the pawn, which is 1.6 units tall
scene.commit()
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera="cam",
                                  samples=args.spp, seed=1)

panels = [np.asarray(session.render().aovs["color"]).copy()]
for path in args.looks:
    # set_materials replaces the material of the instance.
    look = scene.add_material(mtlx_file=path)
    scene.set_materials(model.instance, [look])
    # The commit compiles one material and converts no mesh, after the first one.
    changed = scene.commit()
    print(f"{path}: {changed.materials_compiled} material compiled, {changed.meshes_converted} meshes converted")
    panels.append(np.asarray(session.render().aovs["color"]).copy())

# The panels are linear. The PNG is converted for display.
prism.io.write("looks.png", prism.Image(np.concatenate(panels, axis=1)), renderer)
print("wrote looks.png")
