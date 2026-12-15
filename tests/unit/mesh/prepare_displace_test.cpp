// PrepareMesh followed by FinishMesh (src/mesh/mesh_conversion.h) converts a
// displaced mesh exactly as ConvertMesh does in one step: the same vertices
// in the same order, normals, tangents, texture coordinates, primvars,
// indices, geometry hash and conversion info, for polygon meshes (diced
// bilinearly), subdivision surfaces with seams and named primvars, deforming
// ones (whose reevaluation carries the displacer) and materials that do not
// displace.

#include "material/builtin_materials.h"
#include "mesh/mesh_conversion.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

namespace {

int failures = 0;
void Expect(bool ok, std::string const& what)
{
    if (!ok) { ++failures; std::cerr << "FAILED: " << what << "\n"; }
}

// Displaces along the normal by a function of the position and the
// texture coordinates.
class Bumps : public Material {
public:
    explicit Bumps(bool displaces) : displaces(displaces) {}
    bool hasDisplacement() const override { return displaces; }
    Float3 displacement(const RayHit& hit) const override
    {
        const float h = 0.07f * std::sin(9.0f * hit.p.x() + 3.0f * hit.u) * std::cos(7.0f * hit.p.y() + 5.0f * hit.v);
        return h * hit.n;
    }
    Float3 sample_direction(const RayHit&, unsigned int&) override { return Float3(0.0f); }
    Color3 evaluate_color(const Float3&, const Float3&, const Float3&, Float3&, float, float, unsigned int&) override
    {
        return Color3(0.5f);
    }
    bool displaces;
};

template <class A, class B>
bool SameBytes(A const& a, B const& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
}

bool SameMesh(Mesh const& a, Mesh const& b)
{
    return SameBytes(a.vertices, b.vertices) && SameBytes(a.normals, b.normals) && SameBytes(a.texcoords, b.texcoords) &&
           SameBytes(a.tangents, b.tangents) && SameBytes(a.indices, b.indices) &&
           SameBytes(a.primvarValues, b.primvarValues) && a.primvarStride == b.primvarStride &&
           a.single_sided_all == b.single_sided_all;
}

// A grid of quads (some triangles) with a texture-coordinate seam down the
// middle, a per-point and a per-face named primvar, and a hole-free surface.
struct Grid {
    std::vector<int> counts, indices;
    std::vector<float> points, uvs, weight, tint;
    Grid(int n)
    {
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i) {
                points.insert(points.end(), {float(i) / n, float(j) / n, 0.1f * std::sin(float(i + 2 * j))});
                weight.push_back(float((i * 7 + j * 3) % 5));
            }
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const int a = j * (n + 1) + i;
                if ((i + j) % 5 == 0) {
                    counts.insert(counts.end(), {3, 3});
                    indices.insert(indices.end(), {a, a + 1, a + n + 2, a, a + n + 2, a + n + 1});
                } else {
                    counts.push_back(4);
                    indices.insert(indices.end(), {a, a + 1, a + n + 2, a + n + 1});
                }
                tint.push_back(float((i + j) % 3));
            }
        // Face-varying UVs: u restarts at the middle column (a seam).
        size_t corner = 0;
        for (int count : counts) {
            for (int k = 0; k < count; ++k, ++corner) {
                const int point = indices[corner];
                const int i = point % (n + 1), j = point / (n + 1);
                const float u = i >= n / 2 ? float(i - n / 2) / (n - n / 2) : float(i) / (n / 2);
                uvs.push_back(u); uvs.push_back(float(j) / n);
            }
        }
    }
    prism::mesh::MeshSource Source(std::string_view scheme, bool deforms) const
    {
        using View = prism::mesh::PrimvarView;
        using prism::mesh::Interpolation;
        prism::mesh::MeshSource source;
        source.faceVertexCounts = counts;
        source.faceVertexIndices = indices;
        source.points = {Interpolation::Vertex, View::Type::Float, 3, true, points.data(), points.size() / 3};
        source.uvs = {Interpolation::FaceVarying, View::Type::Float, 2, true, uvs.data(), uvs.size() / 2};
        source.primvars.push_back({"weight", {Interpolation::Vertex, View::Type::Float, 1, true, weight.data(), weight.size()}});
        source.primvars.push_back({"tint", {Interpolation::Uniform, View::Type::Float, 1, true, tint.data(), tint.size()}});
        source.subdivisionScheme = scheme;
        source.deforms = deforms;
        return source;
    }
};

} // namespace

int main()
{
    prism::mesh::SubdivisionSettings settings;
    settings.displacementLevel = 2;
    const Grid grid(6);
    Bumps displacing(true), flat(false);
    for (std::string_view scheme : {"none", "catmullClark", "bilinear", "loop"}) {
        for (bool deforms : {false, true}) {
            for (int cap : {-1, 1}) {
                for (Bumps* material : {&displacing, &flat}) {
                    const std::string name = std::string(scheme) + (deforms ? ", deforming" : "") + ", cap " +
                        std::to_string(cap) + (material->displaces ? ", displaced" : ", not displaced");
                    prism::mesh::MeshSource source = grid.Source(scheme, deforms);
                    prism::mesh::MeshConversion whole = prism::mesh::ConvertMesh(source, settings, material, cap);
                    prism::mesh::MeshConversion steps =
                        prism::mesh::PrepareMesh(source, settings, material->displaces, cap);
                    // Nothing of the preparation depends on the material.
                    if (steps.mesh && material->displaces) {
                        Expect(steps.info.geometryHash == 0, name + ": the hash waits for the displacement");
                        prism::mesh::MeshConversion again = prism::mesh::PrepareMesh(source, settings, true, cap);
                        Expect(again.mesh && SameMesh(*again.mesh, *steps.mesh), name + ": preparing is deterministic");
                    }
                    prism::mesh::FinishMesh(steps, material->displaces ? material : nullptr);
                    Expect(bool(whole.mesh) && bool(steps.mesh), name + ": both convert");
                    if (!whole.mesh || !steps.mesh) continue;
                    Expect(SameMesh(*whole.mesh, *steps.mesh), name + ": same mesh");
                    Expect(whole.info.geometryHash == steps.info.geometryHash && whole.info.geometryHash != 0,
                           name + ": same geometry hash");
                    Expect(whole.info.subdivisionLevel == steps.info.subdivisionLevel, name + ": same level");
                    Expect(whole.info.faceCount == steps.info.faceCount &&
                               whole.info.malformedFaceCount == steps.info.malformedFaceCount &&
                               whole.info.degenerateFaceCount == steps.info.degenerateFaceCount &&
                               whole.info.subdivisionControlHull == steps.info.subdivisionControlHull,
                           name + ": same info");
                    Expect(whole.info.coarseFaces.size() == steps.info.coarseFaces.size(), name + ": same coarse faces");
                    bool sameFaces = whole.info.coarseFaces.size() == steps.info.coarseFaces.size();
                    for (size_t i = 0; sameFaces && i < whole.info.coarseFaces.size(); ++i)
                        sameFaces = whole.info.coarseFaces[i] == steps.info.coarseFaces[i];
                    Expect(sameFaces, name + ": same coarse face table");
                    Expect(bool(whole.info.reevaluation) == bool(steps.info.reevaluation), name + ": same reevaluation");
                    if (whole.info.reevaluation && steps.info.reevaluation) {
                        // Other points through each reevaluation (the displacer is part of it).
                        std::vector<float> moved = grid.points;
                        for (size_t i = 0; i < moved.size(); i += 3) moved[i + 2] += 0.05f * float(i % 4);
                        std::vector<Float3> va, vb, na, nb;
                        std::vector<float> ta, tb;
                        const bool a = prism::mesh::Reevaluate(*whole.info.reevaluation, *whole.mesh, moved, va, na, ta);
                        const bool b = prism::mesh::Reevaluate(*steps.info.reevaluation, *steps.mesh, moved, vb, nb, tb);
                        Expect(a && b && SameBytes(va, vb) && SameBytes(na, nb) && SameBytes(ta, tb),
                               name + ": same reevaluation result");
                    }
                    if (material->displaces && scheme == "catmullClark" && cap < 0 && !deforms) {
                        // The displacement moved something.
                        prism::mesh::MeshConversion plain = prism::mesh::ConvertMesh(source, settings, nullptr, cap);
                        Expect(plain.mesh && !SameBytes(plain.mesh->vertices, steps.mesh->vertices), "displacement changes vertices");
                    }
                }
            }
        }
    }
    // The geometry hash (which pools equal meshes): equal values hash alike,
    // both zeros included; a moved point hashes otherwise.
    {
        auto hashOf = [&](Grid const& g) {
            const prism::mesh::MeshConversion c =
                prism::mesh::ConvertMesh(g.Source("none", false), settings, nullptr, -1);
            return c.mesh ? c.info.geometryHash : size_t{0};
        };
        Grid negativeZero = grid, moved = grid;
        Expect(grid.points[2] == 0.0f && !std::signbit(grid.points[2]), "the first point's z is +0");
        negativeZero.points[2] = -0.0f;
        moved.points[2] = 0.25f;
        const size_t hash = hashOf(grid);
        Expect(hash != 0 && hash == hashOf(grid), "the geometry hash is deterministic");
        Expect(hashOf(negativeZero) == hash, "-0 and +0 hash alike");
        Expect(hashOf(moved) != hash, "a moved point changes the geometry hash");
    }
    if (failures) return 1;
    std::cout << "prepare and finish equal the one-step conversion\n";
    return 0;
}
