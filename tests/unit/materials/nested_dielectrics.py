"""The nested-dielectric fixtures (tests/hydra/fixtures/nested_*.usda) and their
analytic radiance (prism_nested_dielectrics_test): python nested_dielectrics.py <dir>.

An orthographic camera looks down -z at boxes of absorbing smooth dielectrics
under a white dome (radiance 1). Along the central ray every interface is met
at normal incidence, so the seen radiance is R + T of an incoherent 1D layer
stack (dome radiance 1 on both sides).
"""
import math
import sys

out = sys.argv[1]

WATER = dict(ior=1.33, color=(0.6, 0.8, 0.9))
GLASS = dict(ior=1.5, color=(0.9, 0.7, 0.5))


def box(name, lo, hi, material):
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    pts = [(x0, y0, z1), (x1, y0, z1), (x0, y1, z1), (x1, y1, z1), (x0, y0, z0), (x1, y0, z0), (x0, y1, z0), (x1, y1, z0)]
    p = ", ".join("(%g, %g, %g)" % q for q in pts)
    n = ", ".join(["(0, 0, 1)"] * 4 + ["(0, 0, -1)"] * 4 + ["(0, 1, 0)"] * 4 + ["(0, -1, 0)"] * 4 + ["(-1, 0, 0)"] * 4 + ["(1, 0, 0)"] * 4)
    return f'''    def Mesh "{name}" (
        prepend apiSchemas = ["MaterialBindingAPI"]
    )
    {{
        int[] faceVertexCounts = [4, 4, 4, 4, 4, 4]
        int[] faceVertexIndices = [0, 1, 3, 2, 4, 6, 7, 5, 6, 2, 3, 7, 4, 5, 1, 0, 4, 0, 2, 6, 5, 7, 3, 1]
        point3f[] points = [{p}]
        normal3f[] normals = [{n}] (interpolation = "faceVarying")
        uniform token subdivisionScheme = "none"
        rel material:binding = </World/Looks/{material}>
    }}
'''


def material(name, m):
    c = m["color"]
    return f'''        def Material "{name}"
        {{
            token outputs:mtlx:surface.connect = </World/Looks/{name}/Shader.outputs:out>
            def Shader "Shader"
            {{
                uniform token info:id = "ND_open_pbr_surface_surfaceshader"
                float inputs:base_weight = 0.0
                float inputs:specular_weight = 1.0
                float inputs:specular_roughness = 0.0
                float inputs:specular_ior = {m["ior"]}
                float inputs:transmission_weight = 1.0
                color3f inputs:transmission_color = ({c[0]}, {c[1]}, {c[2]})
                float inputs:transmission_depth = 1.0
                bool inputs:geometry_thin_walled = false
                token outputs:out
            }}
        }}
'''


def scene(boxes):
    body = "".join(box(*b) for b in boxes)
    return f'''#usda 1.0
(
    defaultPrim = "World"
    metersPerUnit = 1.0
    upAxis = "Y"
)
def Xform "World"
{{
    def Camera "Camera"
    {{
        token projection = "orthographic"
        float horizontalAperture = 4
        float verticalAperture = 4
        float2 clippingRange = (0.1, 1000)
        double3 xformOp:translate = (0, 0, 5)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }}
{body}    def Scope "Looks"
    {{
{material("Water", WATER)}{material("Glass", GLASS)}    }}
    def DomeLight "Dome"
    {{
        color3f inputs:color = (1, 1, 1)
        float inputs:intensity = 1
    }}
}}
'''


def interface(n1, n2):
    r = ((n1 - n2) / (n1 + n2)) ** 2
    return (r, 1 - r, r, 1 - r)


def layer(tau):
    return (0.0, tau, 0.0, tau)


def combine(a, b):
    raf, taf, rab, tab = a
    rbf, tbf, rbb, tbb = b
    d = 1 - rab * rbf
    return (raf + taf * tab * rbf / d, taf * tbf / d, rbb + tbb * tbf * rab / d, tbb * tab / d)


def radiance(elements):
    s = elements[0]
    for e in elements[1:]:
        s = combine(s, e)
    return s[0] + s[1]


def evaluate(layers, channel):
    els = []
    n = 1.0
    for m, d in layers:
        n2 = m["ior"]
        els.append(interface(n, n2))
        els.append(layer(m["color"][channel] ** d))
        n = n2
    els.append(interface(n, 1.0))
    return radiance(els)


cases = {
    # a glass box (z -0.25..0.25) inside a water box (z -0.5..0.5)
    "nested_glass_in_water": (
        [("Water", (-0.5, -0.5, -0.5), (0.5, 0.5, 0.5), "Water"), ("Glass", (-0.25, -0.25, -0.25), (0.25, 0.25, 0.25), "Glass")],
        [(WATER, 0.25), (GLASS, 0.5), (WATER, 0.25)],
    ),
    # a liquid resting in glass: a water slab overlapping a glass slab by 2 cm
    "nested_liquid_overlap": (
        [("Water", (-0.5, -0.5, -0.01), (0.5, 0.5, 0.5), "Water"), ("Glass", (-0.5, -0.5, -0.5), (0.5, 0.5, 0.01), "Glass")],
        [(WATER, 0.49), (GLASS, 0.51)],
    ),
    # the same with an air gap of 0.2 mm instead (scene units are metres)
    "nested_air_gap": (
        [("Water", (-0.5, -0.5, 0.0001), (0.5, 0.5, 0.5), "Water"), ("Glass", (-0.5, -0.5, -0.5), (0.5, 0.5, -0.0001), "Glass")],
        [(WATER, 0.4999), (dict(ior=1.0, color=(1.0, 1.0, 1.0)), 0.0002), (GLASS, 0.4999)],
    ),
}
for name, (boxes, layers) in cases.items():
    with open(f"{out}/{name}.usda", "w", newline="\n") as f:
        f.write(scene(boxes))
    print(name, "analytic: %.5f %.5f %.5f" % tuple(evaluate(layers, c) for c in range(3)))
