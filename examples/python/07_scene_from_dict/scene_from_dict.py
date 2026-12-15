"""Describe a scene as a dictionary and add a glTF model to it.

    python scene_from_dict.py
"""

import json
import pathlib

import numpy as np
import prismrt as prism

ASSETS = pathlib.Path(__file__).resolve().parents[3] / "assets"
# The glTF model of the examples.
PAWN = pathlib.Path(__file__).resolve().parents[1] / "assets" / "pawn.gltf"

# Each section maps a name to the arguments of the add_* function. Instances refer to geometry and
# materials by name.
description = json.loads("""
{
  "materials": {
    "white": {"diffuse": [0.8, 0.8, 0.8]},
    "marble": {"mtlx_file": "materials/standard_surface_marble_solid.mtlx"},
    "lamp": {"emissive": [8.0, 7.0, 6.0]}
  },
  "spheres": {
    "unit_sphere": {"centers": [[0, 0, 0]], "radii": [1.0]}
  },
  "instances": {
    "statue": {"prototype": "unit_sphere", "materials": [{"ref": "marble"}]},
    "bulb": {"prototype": "unit_sphere", "materials": ["lamp"]}
  },
  "lights": {"key": {"shape": "rect", "width": 3, "height": 3, "intensity": 8}},
  "environments": {"sky": {"color": [0.05, 0.05, 0.07]}},
  "cameras": {"main": {"look_at": {"eye": [0, 1.5, 5], "target": [0, 0.5, 0], "vertical_fov": 40}}}
}
""")

marble = description["materials"]["marble"]
marble["mtlx_file"] = str(ASSETS / marble["mtlx_file"])        # the path in the JSON is relative to assets/

# The dictionary can also contain NumPy arrays and matrices. `a @ b` applies a first.
description["meshes"] = {"floor_mesh": {
    "points": np.array([[-5, 0, -5], [5, 0, -5], [5, 0, 5], [-5, 0, 5]], np.float32),
    "indices": np.array([[0, 2, 1], [0, 3, 2]], np.int32)}}
description["instances"]["floor"] = {"prototype": "floor_mesh", "materials": ["white"]}
description["instances"]["statue"]["transform"] = prism.translate(0, 1, 0)
description["lights"]["key"]["transform"] = prism.look_at((2, 4, 3), (0, 0, 0))
description["instances"]["bulb"]["transform"] = prism.scale(0.2) @ prism.translate(1.5, 2.5, 1)

renderer = prism.Renderer()
scene = prism.Scene.from_dict(renderer, description)

# A loader adds objects to the same scene. The instance of this model is "pawn.instance".
pawn = prism.gltf.load(scene, PAWN, name="pawn")
scene.set_transform(pawn.instance, prism.scale(0.9) @ prism.translate(-1.6, 0, 0.8))

# An error names the location of the wrong value.
try:
    broken = dict(description, instances={"floor": {"prototype": "floor_mesh", "materials": ["whyte"]}})
    prism.Scene.from_dict(renderer, broken)
except prism.NotFoundError as error:
    print(f"as expected: {error}")

# prism.render commits the scene first.
result = prism.render(scene, "main", width=640, height=400, device="cpu", samples=64, seed=1)
prism.io.write("from_dict.png", result.aovs["color"])

# to_dict() does not include the objects that a loader added.
saved = scene.to_dict()
print("sections:", {k: len(v) for k, v in saved.items()})
clone = prism.Scene.from_dict(renderer, saved)
print("round trip:", clone)
