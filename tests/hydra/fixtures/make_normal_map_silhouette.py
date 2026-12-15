"""Writes normal_map_silhouette.usda and normal_map_bumps.png (standard library only).

Three UV spheres under a white dome with a tangent-space normal map (a grid of
bumps whose normals tilt up to about 76 degrees): a white diffuse and a rough
white metal one with the full map (left, right), and a rough metal one with the
map at scale 0.2 (middle, seen head-on: its centre needs no adapted normals). Near the silhouettes many mapped normals face
away from the camera; without an adapted shading normal those points shade
black. Run from this directory: python make_normal_map_silhouette.py
"""

import math
import struct
import zlib

SIZE = 256        # normal map resolution
CELLS = 8         # bumps per texture period, each axis
STRENGTH = 2.6    # slope scale: tilts up to atan(STRENGTH * pi / 2)
SEGMENTS = 48     # sphere longitude segments
RINGS = 24        # sphere latitude rings


def write_png(path, width, height, rows):
    raw = b"".join(b"\x00" + bytes(row) for row in rows)

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))


def normal_map():
    rows = []
    for y in range(SIZE):
        v = (y + 0.5) / SIZE
        row = []
        for x in range(SIZE):
            u = (x + 0.5) / SIZE
            # height sin(a) sin(b): its slopes give the tangent-space normal
            a, b = 2.0 * math.pi * CELLS * u, 2.0 * math.pi * CELLS * v
            dx = STRENGTH * math.cos(a) * math.sin(b)
            dy = STRENGTH * math.sin(a) * math.cos(b)
            n = (-dx, -dy, 1.0)
            length = math.sqrt(sum(c * c for c in n))
            row += [max(0, min(255, round((c / length * 0.5 + 0.5) * 255.0))) for c in n]
        rows.append(row)
    return rows


def sphere():
    points, normals, st, counts, indices = [], [], [], [], []
    for r in range(RINGS + 1):
        theta = math.pi * r / RINGS
        for s in range(SEGMENTS + 1):
            phi = 2.0 * math.pi * s / SEGMENTS
            n = (math.sin(theta) * math.cos(phi), math.cos(theta), -math.sin(theta) * math.sin(phi))
            points.append(n)
            normals.append(n)
            st.append((s / SEGMENTS, 1.0 - r / RINGS))
    for r in range(RINGS):
        for s in range(SEGMENTS):
            i0 = r * (SEGMENTS + 1) + s
            i1 = i0 + SEGMENTS + 1
            counts.append(4)
            indices += [i0, i1, i1 + 1, i0 + 1]
    return points, normals, st, counts, indices


def fmt(values):
    return ", ".join("(" + ", ".join(f"{c:.5g}" for c in v) + ")" for v in values)


def mesh(name, x, material, geometry):
    points, normals, st, counts, indices = geometry
    return f'''    def Mesh "{name}" (
        prepend apiSchemas = ["MaterialBindingAPI"]
    )
    {{
        uniform token subdivisionScheme = "none"
        int[] faceVertexCounts = [{", ".join(map(str, counts))}]
        int[] faceVertexIndices = [{", ".join(map(str, indices))}]
        point3f[] points = [{fmt(points)}]
        normal3f[] normals = [{fmt(normals)}] (
            interpolation = "vertex"
        )
        texCoord2f[] primvars:st = [{fmt(st)}] (
            interpolation = "vertex"
        )
        double3 xformOp:translate = ({x}, 0, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        rel material:binding = </World/Looks/{material}>
    }}
'''


def reference(name, x, material):
    return f'''    def Mesh "{name}" (
        prepend apiSchemas = ["MaterialBindingAPI"]
        prepend references = </World/Diffuse>
    )
    {{
        double3 xformOp:translate = ({x}, 0, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
        rel material:binding = </World/Looks/{material}>
    }}
'''


def material(name, surface_inputs, scale=1.0):
    return f'''        def Material "{name}"
        {{
            token outputs:mtlx:surface.connect = </World/Looks/{name}/Surface.outputs:out>
            def Shader "Bumps"
            {{
                uniform token info:id = "ND_image_vector3"
                asset inputs:file = @normal_map_bumps.png@
                string inputs:filtertype = "linear"
                vector3f outputs:out
            }}
            def Shader "NormalMap"
            {{
                uniform token info:id = "ND_normalmap_float"
                float3 inputs:in.connect = </World/Looks/{name}/Bumps.outputs:out>
                float inputs:scale = {scale}
                float3 outputs:out
            }}
            def Shader "Surface"
            {{
                uniform token info:id = "ND_standard_surface_surfaceshader"
{surface_inputs}
                vector3f inputs:normal.connect = </World/Looks/{name}/NormalMap.outputs:out>
                token outputs:out
            }}
        }}
'''


def main():
    write_png("normal_map_bumps.png", SIZE, SIZE, normal_map())
    geometry = sphere()
    diffuse = '''                float inputs:base = 1
                color3f inputs:base_color = (0.8, 0.8, 0.8)
                float inputs:specular = 0'''
    metal = '''                float inputs:base = 1
                color3f inputs:base_color = (0.9, 0.9, 0.9)
                float inputs:metalness = 1
                float inputs:specular_roughness = 0.35'''
    text = f'''#usda 1.0
(
    defaultPrim = "World"
    upAxis = "Y"
    metersPerUnit = 1
)

# Written by make_normal_map_silhouette.py. Three spheres with a tangent-space
# normal map under a white dome: strong on a diffuse (left) and a rough metal
# (right) one, mild (normalmap scale 0.2, tilts up to about 40 degrees) on a
# rough metal (middle) one. Near the silhouettes the mapped normals of many
# points face away from the camera; the renderer adapts them (MDL's
# adapt_normal hook), so no point there shades black. The mild normals at the
# middle sphere's centre, seen head-on, need no adaptation.
def Xform "World"
{{
    def Camera "Camera"
    {{
        float focalLength = 35
        float horizontalAperture = 36
        float verticalAperture = 14.4
        float2 clippingRange = (0.1, 100)
        double3 xformOp:translate = (0, 0, 8)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }}
{mesh("Diffuse", -2.3, "DiffuseBumps", geometry)}{reference("Mild", 0, "MildBumps")}{reference("Metal", 2.3, "MetalBumps")}
    def Scope "Looks"
    {{
{material("DiffuseBumps", diffuse)}{material("MetalBumps", metal)}{material("MildBumps", metal, 0.2)}    }}

    def DomeLight "Dome"
    {{
        color3f inputs:color = (1, 1, 1)
        float inputs:intensity = 1
    }}
}}
'''
    with open("normal_map_silhouette.usda", "w", newline="\n") as f:
        f.write(text)


if __name__ == "__main__":
    main()
