"""White furnace test: a sphere in white light from every direction. A white material that keeps all
energy disappears into the background. Darker means lost energy, brighter means an error.

    python white_furnace.py
    python white_furnace.py assets/materials/standard_surface_marble_solid.mtlx
"""

import argparse
import pathlib

import numpy as np
import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("materials", nargs="*", help=".mtlx files (default: a roughness sweep of a white metal)")
parser.add_argument("--size", type=int, default=160)
parser.add_argument("--spp", type=int, default=256)
parser.add_argument("--output", default="furnace.png")
args = parser.parse_args()

# A white metal. {0} becomes the roughness.
METAL = """<?xml version="1.0"?>
<materialx version="1.39">
  <standard_surface name="surface" type="surfaceshader">
    <input name="base_color" type="color3" value="1, 1, 1" />
    <input name="metalness" type="float" value="1" />
    <input name="specular_color" type="color3" value="1, 1, 1" />
    <input name="specular_roughness" type="float" value="{0}" />
  </standard_surface>
  <surfacematerial name="metal" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>"""

if args.materials:
    looks = [(pathlib.Path(path).stem, {"mtlx_file": path}) for path in args.materials]
else:
    looks = [(f"roughness {r:.2f}", {"mtlx_string": METAL.format(r)}) for r in (0.05, 0.25, 0.5, 0.75, 1.0)]

renderer = prism.Renderer()
scene = renderer.create_scene()
scene.add_spheres(np.zeros((1, 3), np.float32), np.ones(1, np.float32), name="ball_shape")
# The loop below replaces this material.
scene.add_material(diffuse=(1, 1, 1), name="look")
scene.add_instance("ball_shape", materials=["look"], name="ball")
# White light from every direction.
scene.add_environment(color=(1, 1, 1), name="furnace")
scene.add_camera(prism.Camera.look_at((0, 0, 6), (0, 0, 0), vertical_fov=22), name="cam")
scene.commit()
# Fix everything that can change the result: no clamp, long paths, no adaptive sampling, one seed.
session = renderer.create_session(scene, device="cpu", width=args.size, height=args.size, camera="cam",
                                  samples=args.spp, seed=1, adaptive_threshold=0.0, indirect_clamp=0.0, max_depth=64,
                                  aovs=["color", "cameraDepth"])


def heat(deviation):
    """Blue where energy is lost, red where it is gained, white at 0; full colour at 5%."""
    t = np.clip(deviation / 0.05, -1, 1)[..., None]
    return np.where(t < 0, 1 + t * np.array([1.0, 0.6, 0.0]), 1 - t * np.array([0.0, 0.7, 1.0]))


panels = []
print(f"{'material':28} {'mean':>7} {'min':>7} {'max':>7}   verdict")
for label, source in looks:
    # Replace the material in place. The commit compiles only this one.
    scene.update_material("look", kind="materialx_file" if "mtlx_file" in source else "materialx_string",
                          path=str(source.get("mtlx_file", "")), document=source.get("mtlx_string", ""))
    scene.commit()
    # Warnings and errors of the last commit.
    for diagnostic in scene.diagnostics():
        print(f"  {diagnostic}")
    result = session.render()
    # 1.0 is the brightness of the background.
    value = np.asarray(result.aovs["color"])[..., :3].mean(axis=-1)
    # cameraDepth is infinity outside the ball.
    on_ball = np.isfinite(np.asarray(result.aovs["cameraDepth"])[..., 0])
    ball = value[on_ball]
    # Ignore the noisiest pixels.
    low, high = np.percentile(ball, [2, 98])
    verdict = "gains energy" if high > 1.02 else "absorbs or loses energy" if ball.mean() < 0.98 else "conserves energy"
    print(f"{label:28} {ball.mean():7.4f} {low:7.4f} {high:7.4f}   {verdict}")
    picture = np.repeat(value[..., None], 3, axis=-1)
    panels.append(np.concatenate([picture, np.where(on_ball[..., None], heat(value - 1), 1.0)], axis=0))

prism.io.write(args.output, prism.Image(np.concatenate(panels, axis=1).astype(np.float32)), renderer)
print(f"wrote {args.output}: the render above, energy lost (blue) or gained (red) below")
