"""Writes the scenes used to compare material routes (MDL programs in the
kernel and callables layouts) beside the repository's fixtures.

    python tools/bench/material_route_scenes.py <MaterialX resources/Materials> <output dir>

heavy.usda       16 MaterialX test-suite materials (lama, flake, blackbody,
                 displacement, multi-output) on lat-long spheres of 50176 quads,
                 a 4x4 grid under a white dome.
mx_examples.usda every material of MaterialX's Examples (OpenPbr, StandardSurface,
                 GltfPbr, DisneyPrincipled, UsdPreviewSurface) on a 9-column grid
                 of spheres.
many120.usda     120 distinct OpenPBR materials authored on the stage (fixed seed):
                 metals, coats, transmission, subsurface, fuzz, thin film, thin walls.

Materials are referenced from the given MaterialX directory by absolute path.
The render settings used with them are listed at the end of the file.
"""
import argparse
import glob
import math
import os
import random
import re

HEAVY_MATERIALS = [
    ("pbrlib/bsdf/blackbody.mtlx", "Blackbody"),
    ("pbrlib/displacement/displaced_material.mtlx", "surfacematerial1"),
    ("pbrlib/displacement/displaced_material.mtlx", "surfacematerial2"),
    ("pbrlib/multioutput/multioutput.mtlx", "multioutput_test5"),
    ("pbrlib/multioutput/multioutput.mtlx", "multioutput_test6"),
    ("pbrlib/surfaceshader/flake_surfaceshader.mtlx", "flake_surfaceshader"),
    ("pbrlib/surfaceshader/lama/lama_add.mtlx", "LamaAddBSDFTest"),
    ("pbrlib/surfaceshader/lama/lama_add.mtlx", "LamaAddEDFTest"),
    ("pbrlib/surfaceshader/lama/lama_conductor.mtlx", "LamaConductorTest"),
    ("pbrlib/surfaceshader/lama/lama_dielectric.mtlx", "LamaDielectricTest"),
    ("pbrlib/surfaceshader/lama/lama_diffuse.mtlx", "LamaDiffuseTest"),
    ("pbrlib/surfaceshader/lama/lama_emission.mtlx", "LamaEmissionTest"),
    ("pbrlib/surfaceshader/lama/lama_generalized_schlick.mtlx", "LamaGeneralizedSchlickTest"),
    ("pbrlib/surfaceshader/lama/lama_iridescence.mtlx", "LamaIridescenceTest"),
    ("pbrlib/surfaceshader/lama/lama_layer.mtlx", "LamaLayerBSDFTest"),
    ("pbrlib/surfaceshader/lama/lama_mix.mtlx", "LamaMixBSDFTest"),
]

STAGE = '''#usda 1.0
(
    defaultPrim = "World"
    upAxis = "Y"
    metersPerUnit = 1
)

def Xform "World"
{
'''


def sphere_mesh(rings=224, segments=224):
    """A unit lat-long sphere: rings + 1 rows of `segments` points, quads wrapping around."""
    points = []
    for j in range(rings + 1):
        theta = math.pi * j / rings
        for i in range(segments):
            phi = 2.0 * math.pi * i / segments
            points.append((math.sin(theta) * math.cos(phi), math.cos(theta), math.sin(theta) * math.sin(phi)))
    indices = []
    for j in range(rings):
        for i in range(segments):
            a, b = j * segments + i, j * segments + (i + 1) % segments
            indices += [a, b, b + segments, a + segments]
    return points, indices


def heavy(materials_dir):
    points, indices = sphere_mesh()
    point_text = ", ".join(f"({x:.5f}, {y:.5f}, {z:.5f})" for x, y, z in points)
    counts = ", ".join(["4"] * (len(indices) // 4))
    index_text = ", ".join(map(str, indices))
    s = STAGE
    for k in range(len(HEAVY_MATERIALS)):
        x, y = -3.75 + 2.5 * (k % 4), 3.75 - 2.5 * (k // 4)
        s += f'''    def Mesh "S{k}" (
        prepend apiSchemas = ["MaterialBindingAPI"]
    )
    {{
        point3f[] points = [{point_text}]
        int[] faceVertexCounts = [{counts}]
        int[] faceVertexIndices = [{index_text}]
        uniform token subdivisionScheme = "none"
        double3 xformOp:translate = ({x}, {y}, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        rel material:binding = </World/Looks/M{k}>
    }}
'''
    s += '    def Scope "Looks"\n    {\n'
    for k, (path, name) in enumerate(HEAVY_MATERIALS):
        ref = os.path.join(materials_dir, "TestSuite", path).replace("\\", "/")
        s += f'''        def Material "M{k}" (
            prepend references = @{ref}@</MaterialX/Materials/{name}>
        )
        {{
        }}
'''
    s += '''    }
    def DomeLight "Dome"
    {
        color3f inputs:color = (1, 1, 1)
        float inputs:intensity = 1
    }
    def Camera "Camera"
    {
        float2 clippingRange = (0.1, 1000)
        float focalLength = 35
        float horizontalAperture = 24
        float verticalAperture = 24
        double3 xformOp:translate = (0, 0, 18)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }
}
'''
    return s


def gallery_stage(camera_z):
    return STAGE.replace(")\n\ndef", ")\ndef") + f'''    def DistantLight "Sun"
    {{
        float inputs:intensity = 2.5
        float inputs:angle = 1
        float3 xformOp:rotateXYZ = (-40, 30, 0)
        uniform token[] xformOpOrder = ["xformOp:rotateXYZ"]
    }}
    def DomeLight "Dome"
    {{
        float inputs:intensity = 0.6
    }}
    def Camera "Camera"
    {{
        float focalLength = 30
        float horizontalAperture = 36
        float verticalAperture = 20.25
        float2 clippingRange = (0.1, 200)
        double3 xformOp:translate = (0, 0, {camera_z})
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }}
'''


def spheres(names, columns):
    s = ""
    rows = (len(names) + columns - 1) // columns
    for i, name in enumerate(names):
        x = (i % columns - (columns - 1) / 2) * 1.1
        y = ((rows - 1) / 2 - i // columns) * 1.1
        s += f'''    def Sphere "S{i}" (
        prepend apiSchemas = ["MaterialBindingAPI"]
    )
    {{
        double radius = 0.5
        double3 xformOp:translate = ({x:.3f}, {y:.3f}, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        rel material:binding = </World/Looks/{name}>
    }}
'''
    return s


def mx_examples(materials_dir):
    materials = []
    for family in ["OpenPbr", "StandardSurface", "GltfPbr", "DisneyPrincipled", "UsdPreviewSurface"]:
        for path in sorted(glob.glob(os.path.join(materials_dir, "Examples", family, "*.mtlx"))):
            for name in re.findall(r'<surfacematerial name="([^"]+)"', open(path, encoding="utf-8").read()):
                materials.append((re.sub(r"\W", "_", f"{family}_{name}"), path.replace("\\", "/"), name))
    s = gallery_stage(12.5) + spheres([m[0] for m in materials], 9) + '    def Scope "Looks"\n    {\n'
    for prim, path, name in materials:
        s += f'''        def Material "{prim}" (
            prepend references = @{path}@</MaterialX/Materials/{name}>
        )
        {{
        }}
'''
    return s + "    }\n}\n", len(materials)


def many120():
    rng = random.Random(5150)
    names = [f"M{i:03d}" for i in range(120)]
    s = gallery_stage(13.5) + spheres(names, 15) + '    def Scope "Looks"\n    {\n'
    for name in names:
        colour = tuple(round(rng.uniform(0.05, 0.95), 3) for _ in range(3))
        inputs = [f"color3f inputs:base_color = {colour}",
                  f"float inputs:specular_roughness = {rng.uniform(0.05, 0.8):.3f}"]
        k = rng.random()
        if k < 0.2:
            inputs.append("float inputs:base_metalness = 1")
        elif k < 0.3:
            inputs.append(f"float inputs:base_metalness = {rng.uniform(0.2, 0.8):.3f}")
        if rng.random() < 0.35:
            inputs.append(f"float inputs:coat_weight = {rng.choice([1.0, round(rng.uniform(0.2, 0.9), 3)])}")
        if rng.random() < 0.2:
            inputs.append("float inputs:transmission_weight = 1")
        if rng.random() < 0.12:
            inputs.append("float inputs:subsurface_weight = 1")
        if rng.random() < 0.15:
            inputs.append(f"float inputs:fuzz_weight = {rng.uniform(0.3, 1):.3f}")
        if rng.random() < 0.1:
            inputs.append(f"float inputs:thin_film_weight = 1\n                "
                          f"float inputs:thin_film_thickness = {rng.uniform(0.2, 0.8):.3f}")
        if rng.random() < 0.08:
            inputs.append("bool inputs:geometry_thin_walled = 1")
        body = "\n                ".join(inputs)
        s += f'''        def Material "{name}"
        {{
            token outputs:mtlx:surface.connect = </World/Looks/{name}/Surface.outputs:surface>
            def Shader "Surface"
            {{
                uniform token info:id = "ND_open_pbr_surface_surfaceshader"
                {body}
                token outputs:surface
            }}
        }}
'''
    return s + "    }\n}\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("materials", help="MaterialX's resources/Materials directory (holds TestSuite and Examples)")
    parser.add_argument("output", help="directory the scenes are written to")
    args = parser.parse_args()
    os.makedirs(args.output, exist_ok=True)
    materials_dir = os.path.abspath(args.materials)
    with open(os.path.join(args.output, "heavy.usda"), "w", encoding="utf-8", newline="\n") as f:
        f.write(heavy(materials_dir))
    text, count = mx_examples(materials_dir)
    with open(os.path.join(args.output, "mx_examples.usda"), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    with open(os.path.join(args.output, "many120.usda"), "w", encoding="utf-8", newline="\n") as f:
        f.write(many120())
    print(f"heavy.usda (16 materials), mx_examples.usda ({count} materials), many120.usda (120 materials)")


if __name__ == "__main__":
    main()

# Render settings used with these scenes and the repository's (adaptive sampling off, seed 1, no denoiser,
# --device vulkan; the variant's PRISM_VULKAN_CALLABLES):
#   heavy.usda        --camera /World/Camera --width 1280 --height 720 --spp 64
#   mx_examples.usda  --camera /World/Camera --width 1280 --height 720 --spp 128
#   many120.usda      --camera /World/Camera --width 1280 --height 720 --spp 128
# and with the repository's scenes:
#   spheres   tests/gltf/metal_rough_spheres.gltf --env tests/gltf/studio_env.hdr
#             --camera-position 0,0,12 --camera-target 0,0,0 --vfov 30 --width 960 --height 480 --spp 256
#   features  tests/gltf/features.gltf --env tests/gltf/studio_env.hdr
#             --camera-position 0,0,5 --camera-target 0,0,0 --vfov 40 --width 960 --height 540 --spp 256
#   coverage  tests/gpu/fixtures/material_coverage_gallery.usda --camera /World/Camera --width 640 --height 427 --spp 256
#   prune     tests/gpu/fixtures/prune_gallery.usda --camera /World/Camera --width 640 --height 427 --spp 256
#   openpbr   tests/hydra/fixtures/colorspace_open_pbr.usda --camera /World/Camera --width 640 --height 360 --spp 256
#   chess     MaterialX resources/Geometry/chess_set.glb (no environment)
#             --camera-position 0,0.0844979,1.52898 --camera-target 0,0.0844979,0 --vfov 40
#             --width 1280 --height 720 --spp 256
