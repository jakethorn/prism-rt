"""Writes pawn.gltf beside this script: a chess pawn for examples 07, 11 and 15. It stands on y = 0 and
is 1.6 units tall.

    python make_pawn.py
"""

import base64
import json
import math
import pathlib
import struct

SEGMENTS = 32

# (radius, height) from the bottom to the top.
PROFILE = [(0.0, 0.0), (0.55, 0.0), (0.55, 0.08), (0.48, 0.12), (0.42, 0.18), (0.44, 0.24),
           (0.30, 0.32), (0.22, 0.55), (0.17, 0.85), (0.30, 0.92), (0.32, 0.97), (0.18, 1.02),
           (0.13, 1.08)]
HEAD_CENTRE, HEAD_RADIUS = 1.33, 0.27
for step in range(12):
    angle = math.radians(-66.0 + (90.0 + 66.0) * step / 11)
    PROFILE.append((HEAD_RADIUS * math.cos(angle) if step < 11 else 0.0, HEAD_CENTRE + HEAD_RADIUS * math.sin(angle)))


def main() -> None:
    rings = len(PROFILE)
    positions = []
    for radius, height in PROFILE:
        for s in range(SEGMENTS):
            phi = 2.0 * math.pi * s / SEGMENTS
            positions.append((radius * math.cos(phi), height, -radius * math.sin(phi)))
    triangles = []
    for r in range(rings - 1):
        for s in range(SEGMENTS):
            a, b = r * SEGMENTS + s, r * SEGMENTS + (s + 1) % SEGMENTS
            c, d = a + SEGMENTS, b + SEGMENTS
            # Counter-clockwise seen from outside (the outward normal).
            if PROFILE[r][0] > 0.0:
                triangles.append((a, b, d))
            if PROFILE[r + 1][0] > 0.0:
                triangles.append((a, d, c))
    # Smooth normals: the sum of the normals of the triangles around each vertex.
    normals = [[0.0, 0.0, 0.0] for _ in positions]
    for tri in triangles:
        p0, p1, p2 = (positions[i] for i in tri)
        e1 = [p1[k] - p0[k] for k in range(3)]
        e2 = [p2[k] - p0[k] for k in range(3)]
        n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        for i in tri:
            for k in range(3):
                normals[i][k] += n[k]
    for i, n in enumerate(normals):
        length = math.sqrt(sum(c * c for c in n))
        # At the two poles the normal is the axis.
        normals[i] = [c / length for c in n] if length > 1e-12 else [0.0, 1.0 if PROFILE[i // SEGMENTS][1] > 0.8 else -1.0, 0.0]

    position_bytes = b"".join(struct.pack("<3f", *p) for p in positions)
    normal_bytes = b"".join(struct.pack("<3f", *n) for n in normals)
    index_bytes = b"".join(struct.pack("<3H", *t) for t in triangles)
    buffer = position_bytes + normal_bytes + index_bytes
    low = [min(p[k] for p in positions) for k in range(3)]
    high = [max(p[k] for p in positions) for k in range(3)]
    # The single-precision values that the file stores.
    low = [struct.unpack("<f", struct.pack("<f", v))[0] for v in low]
    high = [struct.unpack("<f", struct.pack("<f", v))[0] for v in high]

    document = {
        "asset": {"version": "2.0", "generator": "PrismRT examples/python/assets/make_pawn.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "pawn", "mesh": 0}],
        "meshes": [{"name": "pawn", "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 2, "material": 0}]}],
        "materials": [{"name": "boxwood", "pbrMetallicRoughness": {
            "baseColorFactor": [0.72, 0.52, 0.30, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.45}}],
        "buffers": [{"byteLength": len(buffer),
                     "uri": "data:application/octet-stream;base64," + base64.b64encode(buffer).decode("ascii")}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": len(position_bytes), "target": 34962},
            {"buffer": 0, "byteOffset": len(position_bytes), "byteLength": len(normal_bytes), "target": 34962},
            {"buffer": 0, "byteOffset": len(position_bytes) + len(normal_bytes), "byteLength": len(index_bytes), "target": 34963},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(positions), "type": "VEC3", "min": low, "max": high},
            {"bufferView": 1, "componentType": 5126, "count": len(normals), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5123, "count": 3 * len(triangles), "type": "SCALAR"},
        ],
    }
    out = pathlib.Path(__file__).resolve().with_name("pawn.gltf")
    out.write_text(json.dumps(document, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{out}: {len(positions)} vertices, {len(triangles)} triangles, {out.stat().st_size} bytes")


if __name__ == "__main__":
    main()
