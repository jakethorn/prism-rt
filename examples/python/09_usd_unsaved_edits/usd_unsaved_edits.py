"""Change a USD stage in memory and render it without saving. Import pxr before prismrt.

    python usd_unsaved_edits.py assets/scenes/CornellBox.usda --camera /World/Camera
"""

import argparse

from pxr import Gf, Usd, UsdGeom, UsdLux, UsdUtils   # import pxr first

import prismrt as prism

parser = argparse.ArgumentParser()
parser.add_argument("scene")
parser.add_argument("--camera", required=True)
parser.add_argument("--size", type=int, default=400)
parser.add_argument("--spp", type=int, default=32)
args = parser.parse_args()

renderer = prism.Renderer()


def render(stage, output):
    # The scene is a copy of the stage, with its unsaved edits. Build a new scene after each change.
    scene = renderer.create_scene()
    prism.usd.load(scene, stage)
    # The name of a camera is its prim path.
    result = prism.render(scene, args.camera, width=args.size, height=args.size, device="cpu",
                          samples=args.spp, seed=1)
    prism.io.write(output, result.aovs["color"])
    print(f"wrote {output}")


stage = Usd.Stage.Open(args.scene)
render(stage, "usd_before.png")

# Dim and tint every light, and add a red sphere. Nothing is written to the file.
for prim in stage.Traverse():
    if prim.HasAPI(UsdLux.LightAPI):
        light = UsdLux.LightAPI(prim)
        light.GetIntensityAttr().Set(light.GetIntensityAttr().Get() * 0.5)
        light.CreateColorAttr().Set(Gf.Vec3f(1.0, 0.8, 0.6))
# Use the bounds of the stage, because the units differ between files.
bounds = UsdGeom.BBoxCache(Usd.TimeCode.Default(), ["default", "render"]).ComputeWorldBound(
    stage.GetPseudoRoot()).ComputeAlignedRange()
size = bounds.GetSize()
radius = 0.12 * min(size[0], size[1], size[2])
center = bounds.GetMidpoint()
sphere = UsdGeom.Sphere.Define(stage, "/ExtraSphere")
sphere.GetRadiusAttr().Set(radius)
sphere.GetDisplayColorAttr().Set([Gf.Vec3f(0.8, 0.1, 0.1)])      # without a material, displayColor is used
UsdGeom.XformCommonAPI(sphere).SetTranslate(Gf.Vec3d(center[0], bounds.GetMin()[1] + radius, center[2]))
render(stage, "usd_after.png")

# A stage in UsdUtils.StageCache loads by its id.
with Usd.StageCacheContext(UsdUtils.StageCache.Get()):
    cached = Usd.Stage.Open(args.scene)
stage_id = UsdUtils.StageCache.Get().GetId(cached).ToLongInt()
scene = renderer.create_scene()
prism.usd.load_cached(scene, stage_id)
print("loaded from the stage cache:", scene)
# True: the stage has unsaved edits.
print("edits only in memory, file unchanged on disk:", stage.GetRootLayer().dirty)
