"""Writes the synthetic glTF fixtures of tests/gltf (docs/gltf.md).

python tests/gltf/make_fixtures.py [output directory, default: this one]

Small, deterministic files: spheres and quads with factor-only and textured
gltf_pbr materials, the KHR_materials_* extensions the converter maps,
KHR_texture_transform, TEXCOORD_1, COLOR_0, samplers, external, data-URI and
GLB buffer-view images, normal maps beside geometric references, and
studio_env.hdr to light them.
"""
import base64
import json
import math
import struct
import sys
import zlib
from pathlib import Path


def png(width, height, pixel):
    """RGBA8 PNG bytes; pixel(x, y) -> (r, g, b, a) in 0..255."""
    rows = b"".join(b"\x00" + bytes(c for x in range(width) for c in pixel(x, y)) for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


def checker(a, b, cells=4, size=16):
    return png(size, size, lambda x, y: a if ((x * cells // size) + (y * cells // size)) % 2 == 0 else b)


class Gltf:
    def __init__(self):
        self.doc = {"asset": {"version": "2.0", "generator": "PrismRT make_fixtures.py"}, "scene": 0,
                    "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [], "accessors": [],
                    "bufferViews": [], "buffers": []}
        self.blob = bytearray()
        self.extensions = set()

    def view(self, data, target=None, stride=None):
        while len(self.blob) % 4:
            self.blob += b"\x00"
        view = {"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(data)}
        if target:
            view["target"] = target
        if stride:
            view["byteStride"] = stride
        self.blob += data
        self.doc["bufferViews"].append(view)
        return len(self.doc["bufferViews"]) - 1

    def accessor(self, values, kind, components, component_type=5126, normalized=False, target=34962):
        fmt = {5126: "f", 5121: "B", 5123: "H", 5125: "I"}[component_type]
        flat = [v for value in values for v in (value if isinstance(value, (list, tuple)) else [value])]
        data = struct.pack("<%d%s" % (len(flat), fmt), *flat)
        accessor = {"bufferView": self.view(data, target), "componentType": component_type,
                    "count": len(values), "type": kind}
        if normalized:
            accessor["normalized"] = True
        if kind == "VEC3" and component_type == 5126:
            accessor["min"] = [min(v[i] for v in values) for i in range(3)]
            accessor["max"] = [max(v[i] for v in values) for i in range(3)]
        self.doc["accessors"].append(accessor)
        return len(self.doc["accessors"]) - 1

    def mesh(self, positions, normals, uvs, indices, material, uv1=None, colors=None):
        # Meshes of the same geometry share its accessors.
        key = id(positions), id(uvs)
        cache = self.__dict__.setdefault("shared", {})
        if key not in cache:
            index_type = 5123 if len(positions) < 65536 else 5125
            cache[key] = ({"POSITION": self.accessor(positions, "VEC3", 3),
                           "NORMAL": self.accessor(normals, "VEC3", 3),
                           "TEXCOORD_0": self.accessor(uvs, "VEC2", 2)},
                          self.accessor(indices, "SCALAR", 1, index_type, target=34963))
        attributes, index_accessor = dict(cache[key][0]), cache[key][1]
        if uv1:
            attributes["TEXCOORD_1"] = self.accessor(uv1, "VEC2", 2)
        if colors:
            # Normalized unsigned bytes: KHR_mesh_quantization-style data.
            attributes["COLOR_0"] = self.accessor(colors, "VEC4", 4, 5121, True)
        primitive = {"attributes": attributes, "indices": index_accessor, "material": material}
        self.doc["meshes"].append({"primitives": [primitive]})
        return len(self.doc["meshes"]) - 1

    def node(self, mesh, translation=(0, 0, 0), scale=None):
        node = {"mesh": mesh, "translation": list(translation)}
        if scale:
            node["scale"] = list(scale)
        self.doc["nodes"].append(node)
        self.doc["scenes"][0]["nodes"].append(len(self.doc["nodes"]) - 1)

    def material(self, material):
        for name in material.get("extensions", {}):
            self.extensions.add(name)
        self.doc["materials"].append(material)
        return len(self.doc["materials"]) - 1

    def image(self, data=None, uri=None, embed="uri", sampler=None):
        """A texture of a PNG: an external file (uri), a data URI or a GLB buffer view."""
        if uri:
            image = {"uri": uri}
        elif embed == "data":
            image = {"uri": "data:image/png;base64," + base64.b64encode(data).decode()}
        else:
            image = {"bufferView": self.view(data), "mimeType": "image/png"}
        self.doc.setdefault("images", []).append(image)
        texture = {"source": len(self.doc["images"]) - 1}
        if sampler is not None:
            texture["sampler"] = sampler
        self.doc.setdefault("textures", []).append(texture)
        return len(self.doc["textures"]) - 1

    def sampler(self, **values):
        self.doc.setdefault("samplers", []).append(values)
        return len(self.doc["samplers"]) - 1

    def finish(self):
        if self.extensions:
            self.doc["extensionsUsed"] = sorted(self.extensions)
        for key in ("materials", "accessors", "bufferViews"):
            if not self.doc[key]:
                del self.doc[key]

    def write_gltf(self, path):
        self.finish()
        self.doc["buffers"] = [{"byteLength": len(self.blob),
                                "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.blob)).decode()}]
        path.write_text(json.dumps(self.doc, indent=1) + "\n", newline="\n")

    def write_glb(self, path):
        self.finish()
        while len(self.blob) % 4:
            self.blob += b"\x00"
        self.doc["buffers"] = [{"byteLength": len(self.blob)}]
        text = json.dumps(self.doc, separators=(",", ":")).encode()
        text += b" " * ((4 - len(text) % 4) % 4)
        body = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(self.blob), 0x004E4942) + self.blob
        path.write_bytes(struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body)


def sphere(segments=24, rings=12):
    positions, normals, uvs, indices = [], [], [], []
    for r in range(rings + 1):
        theta = math.pi * r / rings
        for s in range(segments + 1):
            phi = 2 * math.pi * s / segments
            n = (math.sin(theta) * math.cos(phi), math.cos(theta), -math.sin(theta) * math.sin(phi))
            positions.append(n)
            normals.append(n)
            uvs.append((s / segments, r / rings))
    for r in range(rings):
        for s in range(segments):
            a, b = r * (segments + 1) + s, (r + 1) * (segments + 1) + s
            indices += [a, b, a + 1, a + 1, b, b + 1]
    return positions, normals, uvs, indices


def quad(size=1.0):
    """A square in the XY plane facing +Z; glTF UV (0, 0) at the top left."""
    h = size / 2
    positions = [(-h, -h, 0), (h, -h, 0), (h, h, 0), (-h, h, 0)]
    return positions, [(0, 0, 1)] * 4, [(0, 1), (1, 1), (1, 0), (0, 0)], [0, 1, 2, 0, 2, 3]


def metal_rough_spheres(out):
    g = Gltf()
    mesh_data = sphere()
    colors = [(0.8, 0.2, 0.15, 1), (0.2, 0.6, 0.2, 1), (0.2, 0.3, 0.8, 1), (0.9, 0.9, 0.9, 1)]
    roughness = [0.1, 0.35, 0.65, 1.0]
    for row, metallic in enumerate((0.0, 1.0)):
        for column in range(4):
            material = g.material({"name": "m%d_r%d" % (metallic, column), "pbrMetallicRoughness": {
                "baseColorFactor": list(colors[column]), "metallicFactor": metallic,
                "roughnessFactor": roughness[column]}})
            mesh = g.mesh(*mesh_data, material)
            g.node(mesh, (2.4 * column - 3.6, 1.2 - 2.4 * row, 0))
    g.write_gltf(out / "metal_rough_spheres.gltf")


def textured(out):
    g = Gltf()
    (out / "textured_base.png").write_bytes(checker((230, 200, 60, 255), (40, 70, 160, 255)))
    # ORM: R occlusion, G roughness, B metallic.
    (out / "textured_orm.png").write_bytes(
        png(16, 16, lambda x, y: (255, 40 + 13 * y, 255 if x >= 8 else 0, 255)))
    # A bumpy tangent-space normal map (+Y up).
    def bump(x, y):
        dx = math.sin(2 * math.pi * x / 8) * 0.5
        n = (dx, 0.0, 1.0)
        length = math.sqrt(sum(c * c for c in n))
        return tuple(int(round((c / length * 0.5 + 0.5) * 255)) for c in n) + (255,)
    (out / "textured_normal.png").write_bytes(png(16, 16, bump))
    clamp = g.sampler(wrapS=33071, wrapT=33648, magFilter=9728)
    base = g.image(uri="textured_base.png")
    base_clamped = g.image(uri="textured_base.png", sampler=clamp)
    orm = g.image(uri="textured_orm.png")
    normal = g.image(uri="textured_normal.png")
    emissive = g.image(checker((255, 255, 255, 255), (0, 0, 0, 255), 2), embed="data")
    transform = {"KHR_texture_transform": {"offset": [0.25, 0.5], "rotation": 0.5, "scale": [2, 3]}}
    g.extensions.add("KHR_texture_transform")
    m0 = g.material({"name": "textured", "pbrMetallicRoughness": {
        "baseColorTexture": {"index": base, "extensions": transform},
        "baseColorFactor": [1, 0.9, 0.8, 1],
        "metallicRoughnessTexture": {"index": orm}, "metallicFactor": 1, "roughnessFactor": 1},
        "normalTexture": {"index": normal, "scale": 0.5},
        "occlusionTexture": {"index": orm},
        "emissiveTexture": {"index": emissive, "texCoord": 1}, "emissiveFactor": [0.5, 0.25, 0.1]})
    m1 = g.material({"name": "clamped_vertex_color", "pbrMetallicRoughness": {
        "baseColorTexture": {"index": base_clamped}, "metallicFactor": 0, "roughnessFactor": 0.5}})
    p, n, uv, idx = quad(2.0)
    uv1 = [(u * 2, v * 2) for u, v in uv]
    g.node(g.mesh(p, n, uv, idx, m0, uv1=uv1), (-1.1, 0, 0))
    colors = [(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255), (255, 255, 255, 128)]
    uv_wide = [(u * 1.5 - 0.25, v * 1.5 - 0.25) for u, v in uv]
    g.node(g.mesh(p, n, uv_wide, idx, m1, colors=colors), (1.1, 0, 0))
    g.write_gltf(out / "textured.gltf")


def features(out):
    g = Gltf()
    s = sphere(20, 10)
    p, n, uv, idx = quad(1.8)
    leaf = g.image(png(16, 16, lambda x, y: (60, 160, 60, 255 if (x - 8) ** 2 + (y - 8) ** 2 < 40 else 0)), embed="data")
    materials = [
        ("mask", {"pbrMetallicRoughness": {"baseColorTexture": {"index": leaf}, "metallicFactor": 0},
                  "alphaMode": "MASK", "alphaCutoff": 0.4, "doubleSided": True}, "quad"),
        ("blend", {"pbrMetallicRoughness": {"baseColorFactor": [0.9, 0.3, 0.3, 0.35], "metallicFactor": 0},
                   "alphaMode": "BLEND", "doubleSided": True}, "quad"),
        ("glass", {"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0},
                   "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                                  "KHR_materials_volume": {"thicknessFactor": 1, "attenuationDistance": 2,
                                                           "attenuationColor": [0.9, 0.6, 0.3]},
                                  "KHR_materials_ior": {"ior": 1.45}}}, "sphere"),
        ("clearcoat", {"pbrMetallicRoughness": {"baseColorFactor": [0.6, 0.05, 0.05, 1], "metallicFactor": 0,
                                                "roughnessFactor": 0.6},
                       "extensions": {"KHR_materials_clearcoat": {"clearcoatFactor": 1, "clearcoatRoughnessFactor": 0.05}}},
         "sphere"),
        ("sheen", {"pbrMetallicRoughness": {"baseColorFactor": [0.1, 0.1, 0.4, 1], "metallicFactor": 0},
                   "extensions": {"KHR_materials_sheen": {"sheenColorFactor": [1, 0.8, 0.9], "sheenRoughnessFactor": 0.4}}},
         "sphere"),
        ("specular", {"pbrMetallicRoughness": {"baseColorFactor": [0.2, 0.2, 0.2, 1], "metallicFactor": 0,
                                               "roughnessFactor": 0.2},
                      "extensions": {"KHR_materials_specular": {"specularFactor": 0.8,
                                                                "specularColorFactor": [1, 0.7, 0.3]}}}, "sphere"),
        ("iridescence", {"pbrMetallicRoughness": {"baseColorFactor": [0.05, 0.05, 0.05, 1], "metallicFactor": 1,
                                                  "roughnessFactor": 0.15},
                         "extensions": {"KHR_materials_iridescence": {"iridescenceFactor": 1, "iridescenceIor": 1.8,
                                                                      "iridescenceThicknessMaximum": 550}}}, "sphere"),
        ("emissive", {"pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1], "metallicFactor": 0},
                      "emissiveFactor": [1, 0.6, 0.2],
                      "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4}}}, "sphere"),
        ("unlit", {"pbrMetallicRoughness": {"baseColorFactor": [0.2, 0.7, 0.9, 1]},
                   "extensions": {"KHR_materials_unlit": {}}}, "sphere"),
        ("anisotropy", {"pbrMetallicRoughness": {"baseColorFactor": [0.9, 0.9, 0.9, 1], "metallicFactor": 1,
                                                 "roughnessFactor": 0.4},
                        "extensions": {"KHR_materials_anisotropy": {
                            "anisotropyStrength": 0.8, "anisotropyRotation": 0.3,
                            "anisotropyTexture": {"index": g.image(png(4, 4, lambda x, y: (255, 128, 255, 255)),
                                                                   embed="data")}}}}, "sphere"),
        ("unknown_extension", {"pbrMetallicRoughness": {"baseColorFactor": [0.7, 0.7, 0.7, 1], "metallicFactor": 0},
                               "extensions": {"EXT_prism_unknown": {"value": 1}}}, "sphere"),
    ]
    for i, (name, material, shape) in enumerate(materials):
        material["name"] = name
        index = g.material(material)
        mesh = g.mesh(*(s if shape == "sphere" else (p, n, uv, idx)), index)
        g.node(mesh, (2.2 * (i % 6) - 5.5, 1.1 - 2.2 * (i // 6), 0), (0.9, 0.9, 0.9))
    g.write_gltf(out / "features.gltf")


def embedded(out):
    g = Gltf()
    texture = g.image(checker((200, 40, 40, 255), (240, 240, 240, 255), 8, 32), embed="view")
    material = g.material({"name": "embedded", "pbrMetallicRoughness": {
        "baseColorTexture": {"index": texture}, "metallicFactor": 0, "roughnessFactor": 0.5}})
    g.node(g.mesh(*sphere(), material))
    # A primitive without a material: the glTF default material.
    p, n, uv, idx = quad(3.0)
    mesh = g.mesh(p, n, uv, idx, None)
    del g.doc["meshes"][mesh]["primitives"][0]["material"]
    g.node(mesh, (0, 0, -1.2))
    g.write_glb(out / "embedded.glb")


def normal_map(out):
    """Normal maps against geometry: flat quads whose normal maps tilt each
    half by asin(0.6), beside quads rotated by the same angle (references).
    Row 0 tilts along U (left half toward +x), row 1 along V (top half toward
    +y; +Y of a glTF normal map is up in the image). Checks the V flip and
    the tangent frame (prism_gltf_material_test --check-normal-map)."""
    g = Gltf()
    s, c = 0.6, 0.8

    def encode(n):
        return tuple(int(round((v * 0.5 + 0.5) * 255)) for v in n) + (255,)

    def material(texture=None):
        material = {"pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1], "metallicFactor": 0,
                                             "roughnessFactor": 0.9}}
        if texture is not None:
            material["normalTexture"] = {"index": texture}
        return g.material(material)

    plain = material()
    along_u = material(g.image(png(16, 16, lambda x, y: encode((s if x < 8 else -s, 0, c))), embed="data"))
    along_v = material(g.image(png(16, 16, lambda x, y: encode((0, s if y < 8 else -s, c))), embed="data"))
    p, n, uv, idx = quad(1.0)
    half = math.asin(s) / 2
    reference = g.mesh(p, n, uv, idx, plain)

    def place(mesh, translation, rotation=None):
        node = {"mesh": mesh, "translation": list(translation)}
        if rotation:
            node["rotation"] = rotation
        g.doc["nodes"].append(node)
        g.doc["scenes"][0]["nodes"].append(len(g.doc["nodes"]) - 1)

    place(reference, (-1.6, 0.8, 0), [0, math.sin(half), 0, math.cos(half)])
    place(g.mesh(p, n, uv, idx, along_u), (0, 0.8, 0))
    place(reference, (1.6, 0.8, 0), [0, -math.sin(half), 0, math.cos(half)])
    place(reference, (-1.6, -0.8, 0), [-math.sin(half), 0, 0, math.cos(half)])
    place(g.mesh(p, n, uv, idx, along_v), (0, -0.8, 0))
    place(reference, (1.6, -0.8, 0), [math.sin(half), 0, 0, math.cos(half)])
    g.write_gltf(out / "normal_map.gltf")


def volume_sphere(out):
    """A closed glass sphere (IOR 1: no refraction or reflection) absorbing
    through KHR_materials_volume. Through its centre (path length 2) the
    background is tinted by attenuationColor^(2 / attenuationDistance), here
    attenuationColor itself (prism_gltf_material_test --check-volume)."""
    g = Gltf()
    material = g.material({"name": "absorbing", "pbrMetallicRoughness": {
        "baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0},
        "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                       "KHR_materials_ior": {"ior": 1.0},
                       "KHR_materials_volume": {"thicknessFactor": 2, "attenuationDistance": 2,
                                                "attenuationColor": [0.5, 0.8, 0.9]}}})
    g.node(g.mesh(*sphere(48, 24), material))
    g.write_gltf(out / "volume_sphere.gltf")


def volume_sphere_scaled(out):
    """volume_sphere.gltf's sphere and material, as a mesh of half the size
    under a node scaled by 2: the same sphere in world space.
    KHR_materials_volume's attenuationDistance is a world-space distance, so
    the node's scale does not change the absorption and the image matches
    volume_sphere.gltf's."""
    g = Gltf()
    material = g.material({"name": "absorbing", "pbrMetallicRoughness": {
        "baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0},
        "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                       "KHR_materials_ior": {"ior": 1.0},
                       "KHR_materials_volume": {"thicknessFactor": 1, "attenuationDistance": 2,
                                                "attenuationColor": [0.5, 0.8, 0.9]}}})
    positions, normals, uvs, indices = sphere(48, 24)
    half = [(0.5 * x, 0.5 * y, 0.5 * z) for x, y, z in positions]
    g.node(g.mesh(half, normals, uvs, indices, material), scale=[2, 2, 2])
    g.write_gltf(out / "volume_sphere_scaled.gltf")


def thin_transmission(out):
    """KHR_materials_transmission spheres (radius 0.6 at x = -2.4, -0.8, 0.8,
    2.4) in front of emissive vertical stripes (z = -2, width 0.5, where
    floor(x / 0.5) is even): a thin wall (no KHR_materials_volume), a tinted
    thin wall by thicknessFactor 0 (its thickness texture ignored), a solid
    (thicknessFactor 1, no attenuation) and an opaque sphere. Seen from
    (0, 0, 8) the thin walls show the stripes in place and the solid lens
    scrambles them (prism_gltf_material_test --check-thin)."""
    g = Gltf()
    smooth = {"metallicFactor": 0, "roughnessFactor": 0}
    thin = g.material({"name": "thin", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], **smooth},
                       "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1}}})
    thickness = g.image(checker((255, 255, 255, 255), (0, 0, 0, 255)), embed="data")
    thin_zero = g.material({"name": "thin_zero_thickness",
                            "pbrMetallicRoughness": {"baseColorFactor": [0.7, 0.9, 1, 1], **smooth},
                            "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                                           "KHR_materials_volume": {"thicknessFactor": 0,
                                                                    "thicknessTexture": {"index": thickness}}}})
    solid = g.material({"name": "solid", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], **smooth},
                        "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                                       "KHR_materials_volume": {"thicknessFactor": 1}}})
    opaque = g.material({"name": "opaque", "pbrMetallicRoughness": {
        "baseColorFactor": [0.6, 0.6, 0.6, 1], "metallicFactor": 0, "roughnessFactor": 0.5}})
    stripe = g.material({"name": "stripe", "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1]},
                         "emissiveFactor": [1, 1, 1]})
    positions, uvs, indices = [], [], []
    for k in range(-14, 14, 2):
        x0, x1 = k * 0.5, k * 0.5 + 0.5
        base = len(positions)
        positions += [(x0, -3, -2), (x1, -3, -2), (x1, 3, -2), (x0, 3, -2)]
        uvs += [(0, 1), (1, 1), (1, 0), (0, 0)]
        indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    g.node(g.mesh(positions, [(0, 0, 1)] * len(positions), uvs, indices, stripe))
    ball = sphere(48, 24)
    for x, material in zip((-2.4, -0.8, 0.8, 2.4), (thin, thin_zero, solid, opaque)):
        g.node(g.mesh(*ball, material), (x, 0, 0), (0.6, 0.6, 0.6))
    g.write_gltf(out / "thin_transmission.gltf")


def wedge(x0=-2.5, x1=2.5, height=1.6, thin=0.05, angle=20.0):
    """A glass wedge (a prism of trapezoid section): its back face in the z = 0
    plane, its front face tilted by `angle` degrees about the Y axis, thin at
    x0 and thick at x1, flat-shaded."""
    h = height / 2
    front0, front1 = thin, thin + (x1 - x0) * math.tan(math.radians(angle))
    corners = [(x0, 0.0), (x1, 0.0), (x1, front1), (x0, front0)]  # (x, z): counter-clockwise, x right, z up
    positions, normals, uvs, indices = [], [], [], []

    def face(points, normal):
        base = len(positions)
        positions.extend(points)
        normals.extend([normal] * len(points))
        uvs.extend([(0, 0)] * len(points))
        for k in range(1, len(points) - 1):
            indices.extend([base, base + k, base + k + 1])

    for i in range(4):
        (ax, az), (bx, bz) = corners[i], corners[(i + 1) % 4]
        nx, nz = bz - az, -(bx - ax)
        length = math.hypot(nx, nz)
        normal = (nx / length, 0.0, nz / length)
        face([(ax, -h, az), (ax, h, az), (bx, h, bz), (bx, -h, bz)], normal)
    face([(x, h, z) for x, z in reversed(corners)], (0.0, 1.0, 0.0))
    face([(x, -h, z) for x, z in corners], (0.0, -1.0, 0.0))
    return positions, normals, uvs, indices


def dispersion_prism(out):
    """KHR_materials_dispersion: a glass wedge (IOR 1.5, KHR_materials_volume)
    in front of an emissive white region x > 1.5 of the plane z = -8 (black
    elsewhere, as the environment). Seen from (0, 0, 12) the wedge deviates the
    black-white edge to about the image centre; with dispersion 5 (Abbe number
    4) blue deviates more than red, so the channels' edges part by a few
    pixels; dispersion_prism_zero.gltf is the same wedge with dispersion 0
    (prism_gltf_material_test --check-dispersion)."""
    for name, dispersion in (("dispersion_prism", 5.0), ("dispersion_prism_zero", 0.0)):
        g = Gltf()
        glass = g.material({"name": "glass", "pbrMetallicRoughness": {
            "baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0},
            "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                           "KHR_materials_volume": {"thicknessFactor": 1},
                           "KHR_materials_dispersion": {"dispersion": dispersion}}})
        white = g.material({"name": "white", "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1]},
                            "emissiveFactor": [1, 1, 1]})
        positions = [(1.5, -6, -8), (12, -6, -8), (12, 6, -8), (1.5, 6, -8)]
        g.node(g.mesh(positions, [(0, 0, 1)] * 4, [(0, 1), (1, 1), (1, 0), (0, 0)], [0, 1, 2, 0, 2, 3], white))
        g.node(g.mesh(*wedge(), glass))
        g.write_gltf(out / (name + ".gltf"))


def unit_ior(out):
    """Solid KHR_materials_transmission spheres (thicknessFactor 1, radius 0.6
    at x = -1.6, 0, 1.6) in front of the stripes of thin_transmission.gltf:
    KHR_materials_ior 1, IOR 1 with KHR_materials_volume attenuation, and IOR
    1.5. Seen from (0, 0, 8) the IOR 1 spheres leave the stripes in place (the
    clear one unattenuated) and the IOR 1.5 lens scrambles them
    (prism_gltf_material_test --check-unit-ior)."""
    g = Gltf()
    smooth = {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0}

    def glass(name, ior, volume):
        return g.material({"name": name, "pbrMetallicRoughness": dict(smooth),
                           "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                                          "KHR_materials_volume": volume, "KHR_materials_ior": {"ior": ior}}})

    clear = glass("ior_1", 1.0, {"thicknessFactor": 1})
    absorbing = glass("ior_1_attenuated", 1.0, {"thicknessFactor": 1, "attenuationDistance": 1.0,
                                                "attenuationColor": [0.5, 0.8, 0.9]})
    control = glass("ior_1_5", 1.5, {"thicknessFactor": 1})
    stripe = g.material({"name": "stripe", "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1]},
                         "emissiveFactor": [1, 1, 1]})
    positions, uvs, indices = [], [], []
    for k in range(-14, 14, 2):
        x0, x1 = k * 0.5, k * 0.5 + 0.5
        base = len(positions)
        positions += [(x0, -3, -2), (x1, -3, -2), (x1, 3, -2), (x0, 3, -2)]
        uvs += [(0, 1), (1, 1), (1, 0), (0, 0)]
        indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    g.node(g.mesh(positions, [(0, 0, 1)] * len(positions), uvs, indices, stripe))
    ball = sphere(48, 24)
    for x, material in zip((-1.6, 0.0, 1.6), (clear, absorbing, control)):
        g.node(g.mesh(*ball, material), (x, 0, 0), (0.6, 0.6, 0.6))
    g.write_gltf(out / "unit_ior.gltf")


def emission_unlit(out):
    """Unit quads at x = -1.8, -0.6, 0.6, 1.8 in three rows, seen from (0, 0, 8).
    Top row (y = 1.2): emitters (emissiveFactor (1, 0.6, 0.3), strength 2, a
    black base) without KHR_materials_transmission and with a transmission
    factor of 0, 0.001 and 1; all four emit the same. Middle row (y = 0): the
    same emitters, double-sided and facing away from the camera; their back
    faces emit as their fronts do. Bottom row (y = -1.2): KHR_materials_unlit
    quads that show their base colour whatever the lighting: a factor, a
    factor times COLOR_0, a factor times a uniform sRGB texture, and a
    double-sided quad facing away from the camera
    (prism_gltf_material_test --check-emission-unlit)."""
    g = Gltf()
    p, n, uv, idx = quad(1.0)
    # The same square facing -Z: reversed winding and normals (its own
    # positions, so it does not share the front quad's accessors).
    back = list(p), [(0, 0, -1)] * 4, list(uv), [0, 2, 1, 0, 3, 2]
    for two_sided, y in ((False, 1.2), (True, 0)):
        for x, transmission in zip((-1.8, -0.6, 0.6, 1.8), (None, 0, 0.001, 1)):
            extensions = {"KHR_materials_emissive_strength": {"emissiveStrength": 2}}
            if transmission is not None:
                extensions["KHR_materials_transmission"] = {"transmissionFactor": transmission}
            name = "emissive" if transmission is None else "emissive_transmission_%g" % transmission
            material = g.material({
                "name": name + ("_double_sided" if two_sided else ""), "doubleSided": two_sided,
                "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1], "metallicFactor": 0, "roughnessFactor": 0.5},
                "emissiveFactor": [1, 0.6, 0.3], "extensions": extensions})
            g.node(g.mesh(*(back if two_sided else (p, n, uv, idx)), material), (x, y, 0))
    unlit = {"KHR_materials_unlit": {}}
    factor = g.material({"name": "unlit", "pbrMetallicRoughness": {"baseColorFactor": [0.2, 0.7, 0.9, 1]},
                         "extensions": unlit})
    g.node(g.mesh(p, n, uv, idx, factor), (-1.8, -1.2, 0))
    colored = g.material({"name": "unlit_vertex_color", "pbrMetallicRoughness": {
        "baseColorFactor": [0.5, 1, 1, 1]}, "extensions": unlit})
    g.node(g.mesh(p, n, uv, idx, colored, colors=[(255, 128, 0, 255)] * 4), (-0.6, -1.2, 0))
    texture = g.image(png(4, 4, lambda x, y: (128, 64, 32, 255)), embed="data")
    textured = g.material({"name": "unlit_textured", "pbrMetallicRoughness": {
        "baseColorTexture": {"index": texture}, "baseColorFactor": [1, 1, 0.5, 1]}, "extensions": unlit})
    g.node(g.mesh(p, n, uv, idx, textured), (0.6, -1.2, 0))
    double_sided = g.material({"name": "unlit_double_sided", "doubleSided": True, "pbrMetallicRoughness": {
        "baseColorFactor": [0.9, 0.3, 0.6, 1]}, "extensions": unlit})
    g.node(g.mesh(*back, double_sided), (1.8, -1.2, 0))
    g.write_gltf(out / "emission_unlit.gltf")


def variants(out):
    """Two emitting quads at x = -1 and 1 and the variants "green_variant" and
    "blue_variant" (KHR_materials_variants). The left quad's own material is
    red, green in the first variant and blue in the second; the right quad's is
    white and the first variant does not map it, so it stays white there and
    is blue in the second (prism_gltf_material_test --check-variants)."""
    g = Gltf()
    g.extensions.add("KHR_materials_variants")
    g.doc["extensions"] = {"KHR_materials_variants": {"variants": [{"name": "green_variant"}, {"name": "blue_variant"}]}}
    p, n, uv, idx = quad(1.0)
    colors = {"red": (1, 0, 0), "green": (0, 1, 0), "blue": (0, 0, 1), "white": (1, 1, 1)}
    materials = {name: g.material({"name": name, "pbrMetallicRoughness": {
        "baseColorFactor": [0, 0, 0, 1], "metallicFactor": 0, "roughnessFactor": 0.5},
        "emissiveFactor": list(color)}) for name, color in colors.items()}
    for x, own, mappings in ((-1, "red", (("green", 0), ("blue", 1))), (1, "white", (("blue", 1),))):
        mesh = g.mesh(p, n, uv, idx, materials[own])
        g.doc["meshes"][mesh]["primitives"][0]["extensions"] = {"KHR_materials_variants": {"mappings": [
            {"material": materials[name], "variants": [variant]} for name, variant in mappings]}}
        g.node(mesh, (x, 0, 0))
    g.write_gltf(out / "variants.gltf")


def texture_transform_uv(uv, offset=(0, 0), rotation=0.0, scale=(1, 1)):
    """KHR_texture_transform's T * R * S on a glTF UV (origin top left, V
    down): scale, then rotate counter-clockwise as the image is displayed,
    then offset."""
    c, s = math.cos(rotation), math.sin(rotation)
    u, v = uv[0] * scale[0], uv[1] * scale[1]
    return (offset[0] + c * u + s * v, offset[1] - s * u + c * v)


def texture_transform(out):
    """Diffuse quads (no specular; under a uniform white dome they show their
    base colour) with an asymmetric "F" texture through
    KHR_texture_transform: identity, scale V only, rotation only, offset
    only, all three, and all three on TEXCOORD_1 selected by the
    extension's texCoord. texture_transform_baked.gltf has the same quads
    without the extension, their TEXCOORD_0 transformed here: both render
    the same image."""
    def glyph(x, y):
        # A white F on a blue ground, a red bar at the bottom and a green
        # one at the right: no flip or quarter turn maps it onto itself.
        if y >= 28:
            return (220, 40, 30, 255)
        if x >= 28:
            return (40, 190, 60, 255)
        stem = 6 <= x < 11 and 4 <= y < 25
        top = 6 <= x < 22 and 4 <= y < 9
        middle = 6 <= x < 18 and 12 <= y < 16
        return (240, 240, 240, 255) if stem or top or middle else (30, 50, 120, 255)

    image = png(32, 32, glyph)
    cases = [({}, 0),
             ({"scale": [1, 2]}, 0),
             ({"rotation": 0.6}, 0),
             ({"offset": [0.3, -0.2]}, 0),
             ({"offset": [0.2, 0.35], "rotation": -0.7, "scale": [1.5, 0.75]}, 0),
             ({"offset": [-0.1, 0.25], "rotation": 2.0, "scale": [0.8, 1.6], "texCoord": 1}, 1)]
    positions, normals, uvs, indices = quad(1.0)
    uv1 = [(1 - u, v * 0.5 + 0.25) for u, v in uvs]
    for baked in (False, True):
        g = Gltf()
        texture = g.image(image, embed="data")
        if not baked:
            g.extensions.add("KHR_texture_transform")
        for k, (transform, set_index) in enumerate(cases):
            source = uv1 if set_index == 1 else uvs
            info = {"index": texture}
            if baked:
                mesh_uvs = [texture_transform_uv(uv, transform.get("offset", (0, 0)), transform.get("rotation", 0),
                                                 transform.get("scale", (1, 1))) for uv in source]
                extra = None
            else:
                mesh_uvs = list(uvs)
                extra = uv1 if set_index == 1 else None
                if transform:
                    info["extensions"] = {"KHR_texture_transform": dict(transform)}
            material = g.material({"name": "transform%d" % k,
                                   "pbrMetallicRoughness": {"baseColorTexture": info, "metallicFactor": 0},
                                   "extensions": {"KHR_materials_specular": {"specularFactor": 0}}})
            mesh = g.mesh(list(positions), normals, mesh_uvs, indices, material, uv1=extra)
            g.node(mesh, (1.2 * (k % 3) - 1.2, 0.6 - 1.2 * (k // 3), 0))
        g.write_gltf(out / ("texture_transform_baked.gltf" if baked else "texture_transform.gltf"))


def environment(out, width=64, height=32):
    """A small studio-like equirect environment in Radiance HDR."""
    def rgbe(r, g, b):
        v = max(r, g, b)
        if v < 1e-32:
            return bytes((0, 0, 0, 0))
        m, e = math.frexp(v)
        scale = m * 256.0 / v
        return bytes((int(r * scale), int(g * scale), int(b * scale), e + 128))

    rows = bytearray()
    for y in range(height):
        theta = math.pi * (y + 0.5) / height
        for x in range(width):
            # phi is the angle from +X toward +Z: the direction is
            # (sin theta cos phi, cos theta, sin theta sin phi), placed in the
            # image by UsdLux's lat-long convention (the image's centre is +Z,
            # its first quarter +X), so column x looks toward phi = 2 pi (x +
            # 0.5) / width - pi / 2.
            phi = (2 * math.pi * (x + 0.5) / width - math.pi / 2) % (2 * math.pi)
            sky = max(math.cos(theta), 0.0)
            r, g, b = 0.25 + 0.5 * sky, 0.3 + 0.55 * sky, 0.35 + 0.7 * sky
            if math.cos(theta) < 0:
                r, g, b = 0.12, 0.1, 0.08
            # A warm key light and a cool rim.
            if abs(phi - 1.2) < 0.35 and abs(theta - 0.9) < 0.3:
                r, g, b = 24.0, 20.0, 16.0
            if abs(phi - 4.2) < 0.2 and abs(theta - 1.2) < 0.2:
                r, g, b = 4.0, 6.0, 9.0
            rows += rgbe(r, g, b)
    header = b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n" % (height, width)
    (out / "studio_env.hdr").write_bytes(header + bytes(rows))


# ktx2_base.ktx2 is ktx2_base.png encoded with KTX-Software's toktx (UASTC,
# sRGB transfer function), run in the output directory; it is not written here.
KTX2_COMMAND = "toktx --t2 --encode uastc --uastc_quality 2 --assign_oetf srgb --assign_primaries bt709 " \
               "ktx2_base.ktx2 ktx2_base.png"


def ktx2(out):
    """KHR_texture_basisu: one quad textured with the same image as PNG
    (ktx2_png.gltf, the reference), as KTX2 with the PNG as fallback
    (ktx2_basisu.gltf) and as KTX2 alone (ktx2_only.gltf, the extension
    required). The metallic-roughness texture reads the sRGB image as data,
    which the loader warns about."""
    def pixel(x, y):
        # Smooth colour ramps with a fine checker: block compression error shows.
        r = 40 + 3 * x
        g = 40 + 3 * y
        b = 200 - 2 * (x + y) // 2
        if (x // 4 + y // 4) % 2:
            r, g, b = r * 3 // 4, g * 3 // 4, b * 3 // 4
        return (r, g, b, 255)
    (out / "ktx2_base.png").write_bytes(png(64, 64, pixel))
    if not (out / "ktx2_base.ktx2").exists():
        print("tests/gltf: make ktx2_base.ktx2 with: " + KTX2_COMMAND)
    for name, sources in (("png", ("png",)), ("basisu", ("png", "ktx2")), ("only", ("ktx2",))):
        g = Gltf()
        images, texture = [], {}
        if "png" in sources:
            images.append({"uri": "ktx2_base.png"})
            texture["source"] = len(images) - 1
        if "ktx2" in sources:
            images.append({"uri": "ktx2_base.ktx2", "mimeType": "image/ktx2"})
            texture["extensions"] = {"KHR_texture_basisu": {"source": len(images) - 1}}
            g.extensions.add("KHR_texture_basisu")
        g.doc["images"] = images
        g.doc["textures"] = [texture]
        material = g.material({"name": "ktx2_" + name, "pbrMetallicRoughness": {
            "baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 0},
            "metallicFactor": 0, "roughnessFactor": 0.6}})
        g.node(g.mesh(*quad(2.0), material))
        if sources == ("ktx2",):
            g.doc["extensionsRequired"] = ["KHR_texture_basisu"]
        g.write_gltf(out / ("ktx2_%s.gltf" % name))


def sheen(out):
    """KHR_materials_sheen: a factor-only sheen over a rough
    dielectric (x = -0.6) and a textured sheen colour over a metal-free base (x = 0.6), spheres of radius 0.5."""
    g = Gltf()
    plain = g.material({"name": "sheen_factors", "pbrMetallicRoughness": {
        "baseColorFactor": [0.3, 0.1, 0.4, 1], "metallicFactor": 0, "roughnessFactor": 0.7},
        "extensions": {"KHR_materials_sheen": {"sheenColorFactor": [1, 0.85, 0.7], "sheenRoughnessFactor": 0.3}}})
    tex = g.image(checker((255, 230, 200, 255), (90, 120, 255, 255)), embed="data")
    textured_sheen = g.material({"name": "sheen_texture", "pbrMetallicRoughness": {
        "baseColorFactor": [0.1, 0.25, 0.15, 1], "metallicFactor": 0, "roughnessFactor": 0.5},
        "extensions": {"KHR_materials_sheen": {"sheenColorFactor": [1, 1, 1], "sheenColorTexture": {"index": tex},
                                               "sheenRoughnessFactor": 0.6}}})
    s = sphere()
    g.node(g.mesh(*s, plain), translation=[-0.6, 0, 0], scale=[0.5, 0.5, 0.5])
    g.node(g.mesh(*s, textured_sheen), translation=[0.6, 0, 0], scale=[0.5, 0.5, 0.5])
    g.write_gltf(out / "sheen.gltf")


def iridescence(out):
    """KHR_materials_iridescence (thin films): spheres of radius 0.5 at
    x = -1.2, 0 and 1.2: a smooth dielectric with a constant film (thickness = the maximum), a rough metal whose
    film thickness comes from a texture (its green channel between the minimum and the maximum) and an iridescent
    glass (KHR_materials_transmission, a film over the reflect-and-transmit lobe)."""
    g = Gltf()
    dielectric = g.material({"name": "iridescent_dielectric", "pbrMetallicRoughness": {
        "baseColorFactor": [0.05, 0.1, 0.3, 1], "metallicFactor": 0, "roughnessFactor": 0.15},
        "extensions": {"KHR_materials_iridescence": {"iridescenceFactor": 1, "iridescenceIor": 1.3,
                                                     "iridescenceThicknessMaximum": 420}}})
    thickness = g.image(checker((0, 40, 0, 255), (0, 255, 0, 255)), embed="data")
    metal = g.material({"name": "iridescent_metal_texture", "pbrMetallicRoughness": {
        "baseColorFactor": [0.9, 0.7, 0.5, 1], "metallicFactor": 1, "roughnessFactor": 0.3},
        "extensions": {"KHR_materials_iridescence": {"iridescenceFactor": 0.8, "iridescenceIor": 1.6,
                                                     "iridescenceThicknessMinimum": 150,
                                                     "iridescenceThicknessMaximum": 650,
                                                     "iridescenceThicknessTexture": {"index": thickness}}}})
    glass = g.material({"name": "iridescent_glass", "pbrMetallicRoughness": {
        "baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0.1},
        "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1},
                       "KHR_materials_iridescence": {"iridescenceFactor": 1, "iridescenceIor": 1.4,
                                                     "iridescenceThicknessMaximum": 300}}})
    s = sphere(48, 24)
    for x, material in zip((-1.2, 0, 1.2), (dielectric, metal, glass)):
        g.node(g.mesh(*s, material), translation=[x, 0, 0], scale=[0.5, 0.5, 0.5])
    g.write_gltf(out / "iridescence.gltf")


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent
    out.mkdir(parents=True, exist_ok=True)
    metal_rough_spheres(out)
    textured(out)
    features(out)
    embedded(out)
    normal_map(out)
    volume_sphere(out)
    volume_sphere_scaled(out)
    thin_transmission(out)
    dispersion_prism(out)
    unit_ior(out)
    emission_unlit(out)
    variants(out)
    texture_transform(out)
    environment(out)
    ktx2(out)
    sheen(out)
    iridescence(out)


if __name__ == "__main__":
    main()
