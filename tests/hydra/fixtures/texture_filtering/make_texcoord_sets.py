"""Writes texcoord_sets.gltf and texcoord_sets_reference.gltf: the one-texel
stripes of stripes.png on four planes side by side, seen 16 texels to a
pixel. In texcoord_sets.gltf plane k reads the texture through TEXCOORD_k
(k = 0 .. 3); its other sets cover 1/64 of the texture, so reading another
set would point-sample the stripes. In the reference every plane reads
TEXCOORD_0, mapped as plane k's TEXCOORD_k: both files render alike.

python tests/hydra/fixtures/texture_filtering/make_texcoord_sets.py
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "gltf"))
from make_fixtures import Gltf  # noqa: E402

SETS = 4


def write(path, reference):
    g = Gltf()
    g.doc["asset"]["generator"] = "PrismRT make_texcoord_sets.py"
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
    # Kept alive: the helper shares accessors by the identity of the lists.
    planes = [[(x0, -0.5, 0), (x0 + 0.5, -0.5, 0), (x0 + 0.5, 0.5, 0), (x0, 0.5, 0)]
              for x0 in (-1 + 0.5 * k for k in range(SETS))]
    for k, plane in enumerate(planes):
        used = 0 if reference else k
        sets = [uvs if s == used else small for s in range(SETS)]
        mesh = g.mesh(plane, normals, sets[0], indices, material(f"Texcoord{k}", used))
        attributes = g.doc["meshes"][mesh]["primitives"][0]["attributes"]
        if not reference:
            for s in range(1, SETS):
                attributes[f"TEXCOORD_{s}"] = g.accessor(sets[s], "VEC2", 2)
        g.node(mesh)
        g.doc["nodes"][-1]["name"] = f"Texcoord{k}"
    g.write_gltf(path)


def main():
    write(HERE / "texcoord_sets.gltf", False)
    write(HERE / "texcoord_sets_reference.gltf", True)


if __name__ == "__main__":
    main()
