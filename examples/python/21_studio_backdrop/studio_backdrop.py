"""Render a model on the studio backdrop, in both looks.

    python studio_backdrop.py examples/python/assets/pawn.gltf
"""

import argparse

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("model", help="a USD, glTF or OBJ file")
parser.add_argument("--width", type=int, default=480)
parser.add_argument("--height", type=int, default=320)
parser.add_argument("--spp", type=int, default=128)
parser.add_argument("--device", default="cpu")
args = parser.parse_args()

renderer = prism.Renderer()

# One call loads the file, adds the backdrop and renders from its camera.
panels = []
for style in ("light", "dark"):
    result = prism.render_backdrop(args.model, style, width=args.width, height=args.height, samples=args.spp,
                                   seed=1, device=args.device, renderer=renderer)
    panels.append(np.asarray(result.aovs["color"]).copy())
prism.io.write("backdrops.png", prism.Image(np.concatenate(panels, axis=1)), renderer)
print("wrote backdrops.png")

# In a scene of your own: the backdrop is sized from the scene's bounds, and
# its framing camera is added as "backdrop.camera". A square image here.
scene = renderer.create_scene()
prism.gltf.load(scene, args.model)
print("bounds:", prism.scene_bounds(scene))
backdrop = prism.add_backdrop(scene, "dark", aspect_ratio=1.0)
print(backdrop)
scene.commit()
session = renderer.create_session(scene, device=args.device, width=args.height, height=args.height,
                                  camera="backdrop.camera", samples=args.spp, seed=1)
prism.io.write("square.png", session.render().aovs["color"], renderer)
print("wrote square.png")
