"""Writes texcoord1.gltf: the one-texel stripes of stripes.png on two planes
seen 16 texels to a pixel, read through TEXCOORD_0 on the left and through
TEXCOORD_1 on the right (a named primvar lookup). Both sets map the stripes
the same way; the right plane's TEXCOORD_0 covers 1/64 of the texture, so a
footprint taken from it instead of from TEXCOORD_1 would point-sample the
stripes. The right plane is also scaled by its node, so the footprint goes
through the placement's transform.

python tests/hydra/fixtures/texture_filtering/make_texcoord1.py
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "gltf"))
from make_fixtures import Gltf  # noqa: E402


def main():
    g = Gltf()
    g.doc["asset"]["generator"] = "PrismRT make_texcoord1.py"
    sampler = g.sampler(magFilter=9729, minFilter=9987, wrapS=10497, wrapT=10497)
    texture = g.image(uri="stripes.png", sampler=sampler)

    def material(name, tex_coord):
        info = {"index": texture}
        if tex_coord:
            info["texCoord"] = tex_coord
        return g.material({"name": name,
                           "pbrMetallicRoughness": {"baseColorTexture": info, "metallicFactor": 0.0,
                                                    "roughnessFactor": 1.0},
                           "extensions": {"KHR_materials_ior": {"ior": 1.0}}})

    normals = [(0, 0, 1)] * 4
    uvs = [(0, 1), (1, 1), (1, 0), (0, 0)]
    small = [(u / 64, v / 64) for u, v in uvs]
    indices = [0, 1, 2, 0, 2, 3]
    left = [(-1, -0.5, 0), (0, -0.5, 0), (0, 0.5, 0), (-1, 0.5, 0)]
    right = [(0, -0.25, 0), (0.5, -0.25, 0), (0.5, 0.25, 0), (0, 0.25, 0)]
    g.node(g.mesh(left, normals, uvs, indices, material("Texcoord0", 0)))
    g.node(g.mesh(right, normals, small, indices, material("Texcoord1", 1), uv1=uvs), scale=(2, 2, 2))
    g.doc["nodes"][0]["name"] = "Texcoord0"
    g.doc["nodes"][1]["name"] = "Texcoord1"
    g.write_gltf(HERE / "texcoord1.gltf")


if __name__ == "__main__":
    main()
