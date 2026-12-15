// Load-time displacement of converted meshes by their material, and
// ConvertMesh, which displaces only by a material with displacement.
#include "mesh_conversion.h"

#include "material/builtin_materials.h"
#include "core/ray.h"

#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <array>
#include <bit>
#include <cmath>
#include <unordered_map>

namespace prism::mesh {

void Displace(Mesh &mesh, Material const &material)
{
    const size_t count = mesh.vertices.size();
    if (!count) return;
    // A triangle and corner per vertex, for primvar lookups at the vertex.
    std::vector<std::pair<unsigned, int>> corner(count, {0u, -1});
    for (size_t t = 0; t * 3 + 2 < mesh.indices.size(); ++t)
        for (int k = 0; k < 3; ++k)
            if (corner[mesh.indices[3 * t + k]].second < 0) corner[mesh.indices[3 * t + k]] = {unsigned(t), k};
    std::vector<Float3> offsets(count, Float3(0.0f));
    tbb::parallel_for(size_t(0), count, [&](size_t i) {
        RTCRayHit miss{};
        miss.hit.geomID = RTC_INVALID_GEOMETRY_ID;
        RayHit hit(miss);
        hit.p = mesh.vertices[i];
        hit.n = hit.n_g = mesh.normals[i].is_zero() ? Float3(0.0f, 0.0f, 1.0f) : mesh.normals[i].normalize();
        hit.o = hit.p + hit.n;
        hit.d = -hit.n;
        hit.front_face = true;
        hit.u = mesh.texcoords.size() == count ? mesh.texcoords[i].u() : 0.0f;
        hit.v = mesh.texcoords.size() == count ? mesh.texcoords[i].v() : 0.0f;
        if (mesh.tangents.size() == 4 * count) {
            hit.tangent = Float3(mesh.tangents[4 * i], mesh.tangents[4 * i + 1], mesh.tangents[4 * i + 2]);
            hit.bitangent_sign = mesh.tangents[4 * i + 3] < 0.0f ? -1.0f : 1.0f;
        }
        if (corner[i].second >= 0) {
            hit.primvarMesh = &mesh;
            hit.primid = int(corner[i].first);
            hit.bary_u = corner[i].second == 1 ? 1.0f : 0.0f;
            hit.bary_v = corner[i].second == 2 ? 1.0f : 0.0f;
        }
        offsets[i] = material.displacement(hit);
    });
    struct PositionHash {
        size_t operator()(std::array<uint32_t, 3> const &p) const {
            return (size_t(p[0]) * 73856093u) ^ (size_t(p[1]) * 19349663u) ^ (size_t(p[2]) * 83492791u);
        }
    };
    std::unordered_map<std::array<uint32_t, 3>, unsigned, PositionHash> groupOf;
    std::vector<unsigned> group(count);
    std::vector<Float3> sum;
    std::vector<int> members;
    for (size_t i = 0; i < count; ++i) {
        const Float3 &p = mesh.vertices[i];
        const std::array<uint32_t, 3> key{std::bit_cast<uint32_t>(p.x()), std::bit_cast<uint32_t>(p.y()),
                                         std::bit_cast<uint32_t>(p.z())};
        auto [found, inserted] = groupOf.emplace(key, unsigned(sum.size()));
        if (inserted) { sum.push_back(Float3(0.0f)); members.push_back(0); }
        group[i] = found->second;
        sum[found->second] += offsets[i];
        ++members[found->second];
    }
    for (size_t i = 0; i < count; ++i) mesh.vertices[i] += sum[group[i]] / float(members[group[i]]);
    // Smooth area-weighted normals per position (the winding faces outward
    // after the conversion's orientation handling).
    std::vector<Float3> normals(sum.size(), Float3(0.0f));
    for (size_t t = 0; t * 3 + 2 < mesh.indices.size(); ++t) {
        const unsigned *tri = &mesh.indices[3 * t];
        const Float3 n = cross(mesh.vertices[tri[1]] - mesh.vertices[tri[0]],
                               mesh.vertices[tri[2]] - mesh.vertices[tri[0]]);
        for (int k = 0; k < 3; ++k) normals[group[tri[k]]] += n;
    }
    for (size_t i = 0; i < count; ++i) {
        const Float3 n = normals[group[i]];
        if (n.length() > 0.0f) {
            Float3 unit = n.normalize();
            // Keep the side of the original normal.
            if (dot(unit, mesh.normals[i]) < 0.0f) unit = -unit;
            mesh.normals[i] = unit;
        }
    }
    mesh.tangents.clear();
    mesh.ensureTangents();
}

MeshConversion ConvertMesh(MeshSource const &source, SubdivisionSettings const &subdivision,
                           Material const *displacer, int levelCap, bool tangentIndependent)
{
    const bool displaced = displacer && displacer->hasDisplacement();
    MeshConversion result = PrepareMesh(source, subdivision, displaced, levelCap, tangentIndependent);
    FinishMesh(result, displaced ? displacer : nullptr);
    return result;
}

} // namespace prism::mesh
