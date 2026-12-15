// Uniform subdivision (src/mesh/subdivision.h): refined topology, limit
// normals, creases and face-varying texture coordinates of a cube; a kept
// refinement evaluated at other points (stencils), and a converted mesh
// re-evaluated (mesh::Reevaluate) against its conversion at those points.

#include "mesh/subdivision.h"
#include "mesh/mesh_conversion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, char const* what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

const std::vector<float> kPoints = {-0.5f, -0.5f, 0.5f,  0.5f, -0.5f, 0.5f,  -0.5f, 0.5f, 0.5f,  0.5f, 0.5f, 0.5f,
                                    -0.5f, 0.5f, -0.5f,  0.5f, 0.5f, -0.5f,  -0.5f, -0.5f, -0.5f, 0.5f, -0.5f, -0.5f};
const std::vector<int> kCounts = {4, 4, 4, 4, 4, 4};
const std::vector<int> kIndices = {0, 1, 3, 2, 2, 3, 5, 4, 4, 5, 7, 6, 6, 7, 1, 0, 1, 7, 5, 3, 6, 0, 2, 4};

} // namespace

int main()
{
    using namespace prism::subdivision;
    Input input;
    input.points = kPoints;
    input.faceVertexCounts = kCounts;
    input.faceVertexIndices = kIndices;
    input.level = 2;

    // Smooth cube: 96 quads approaching a sphere, normals pointing outward.
    Output smooth = Refine(input);
    Check(smooth.valid, "refines");
    Check(smooth.faceVertexCounts.size() == 96, "6 * 4^2 faces");
    Check(RefinedFaceCount(kCounts, Scheme::CatmullClark, 2) == 96, "face count estimate");
    Check(smooth.coarseFaces.size() == 96 && smooth.coarseFaces.front() == 0 && smooth.coarseFaces.back() == 5,
          "coarse faces");
    bool outward = true, inside = true;
    for (size_t v = 0; v * 3 < smooth.points.size(); ++v) {
        const float* p = &smooth.points[3 * v];
        const float* n = &smooth.normals[3 * v];
        outward &= p[0] * n[0] + p[1] * n[1] + p[2] * n[2] > 0.0f;
        inside &= std::abs(p[0]) < 0.5f && std::abs(p[1]) < 0.5f && std::abs(p[2]) < 0.5f;
    }
    Check(outward, "limit normals point outward");
    Check(inside, "smooth limit lies inside the cage");

    // Infinitely sharp creases on every edge keep the cube.
    std::vector<int> creaseIndices;
    std::vector<int> creaseLengths;
    for (size_t f = 0; f < kCounts.size(); ++f) {
        for (int k = 0; k < 4; ++k) {
            creaseIndices.push_back(kIndices[4 * f + k]);
            creaseIndices.push_back(kIndices[4 * f + (k + 1) % 4]);
            creaseLengths.push_back(2);
        }
    }
    std::vector<float> creaseSharpnesses(creaseLengths.size(), 10.0f);
    input.creaseIndices = creaseIndices;
    input.creaseLengths = creaseLengths;
    input.creaseSharpnesses = creaseSharpnesses;
    Output sharp = Refine(input);
    float extent = 0.0f;
    for (float c : sharp.points) extent = std::max(extent, std::abs(c));
    Check(sharp.valid && std::abs(extent - 0.5f) < 1e-4f, "sharp creases keep the corners");

    // Face-varying coordinates: one quad per face with its own (0..1) square.
    std::vector<float> uvs;
    for (size_t f = 0; f < kCounts.size(); ++f)
        uvs.insert(uvs.end(), {0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f});
    input.creaseIndices = {};
    input.creaseLengths = {};
    input.creaseSharpnesses = {};
    input.uvs = uvs;
    input.faceVarying = FaceVaryingInterpolation::All;
    Output textured = Refine(input);
    bool inUnitSquare = textured.uvs.size() == textured.faceVertexIndices.size() * 2;
    for (float c : textured.uvs) inUnitSquare &= c >= -1e-5f && c <= 1.0f + 1e-5f;
    Check(inUnitSquare, "linear face-varying coordinates stay in each face's square");

    // Loop needs triangles: quads fall back to Catmull-Clark.
    input.uvs = {};
    input.scheme = Scheme::Loop;
    Check(Refine(input).faceVertexCounts.size() == 96, "loop on quads falls back");

    // A kept refinement evaluates other points through its stencils as a
    // new refinement of them would (motion blur's deforming steps).
    input.scheme = Scheme::CatmullClark;
    input.uvs = uvs;
    input.keepRefinement = true;
    Output kept = Refine(input);
    Check(kept.refinement != nullptr, "the refinement is kept on request");
    std::vector<float> moved = kPoints;
    for (size_t i = 0; i < moved.size(); i += 3) {
        moved[i] = moved[i] * 1.5f + 1.0f;
        moved[i + 1] += 0.25f * moved[i + 2] - 2.0f;  // a shear
        moved[i + 2] += 3.0f;
    }
    moved[0] += 0.3f;  // and one point out of the affine motion
    std::vector<float> limit, normals;
    Check(kept.refinement && EvaluateLimit(*kept.refinement, moved, limit, normals), "evaluates other points");
    Input again = input;
    again.points = moved;
    again.keepRefinement = false;
    Output fresh = Refine(again);
    float positionError = limit.size() == fresh.points.size() ? 0.0f : 1.0f;
    float normalError = normals.size() == fresh.normals.size() ? 0.0f : 1.0f;
    for (size_t i = 0; i < std::min(limit.size(), fresh.points.size()); ++i)
        positionError = std::max(positionError, std::abs(limit[i] - fresh.points[i]));
    for (size_t i = 0; i < std::min(normals.size(), fresh.normals.size()); ++i)
        normalError = std::max(normalError, std::abs(normals[i] - fresh.normals[i]));
    Check(positionError < 1e-5f && normalError < 1e-5f, "stencils match a refinement of the moved points");
    Check(!EvaluateLimit(*kept.refinement, std::vector<float>(9, 0.0f), limit, normals),
          "another point count is refused");

    // The converted mesh at other points (mesh::Reevaluate) is its
    // conversion at those points: the same vertices, normals and tangents.
    prism::mesh::MeshSource source;
    source.faceVertexCounts = kCounts;
    source.faceVertexIndices = kIndices;
    source.points.type = prism::mesh::PrimvarView::Type::Float;
    source.points.components = 3;
    source.points.array = true;
    source.points.interpolation = prism::mesh::Interpolation::Vertex;
    source.points.data = kPoints.data();
    source.points.size = kPoints.size() / 3;
    source.uvs.type = prism::mesh::PrimvarView::Type::Float;
    source.uvs.components = 2;
    source.uvs.array = true;
    source.uvs.interpolation = prism::mesh::Interpolation::FaceVarying;
    source.uvs.data = uvs.data();
    source.uvs.size = uvs.size() / 2;
    source.subdivisionScheme = "catmullClark";
    source.deforms = true;
    prism::mesh::SubdivisionSettings settings;
    settings.level = 2;
    prism::mesh::MeshConversion base = prism::mesh::ConvertMesh(source, settings);
    Check(base.mesh && base.info.reevaluation, "a deforming surface keeps its reevaluation");
    source.points.data = moved.data();
    source.deforms = false;
    prism::mesh::MeshConversion converted = prism::mesh::ConvertMesh(source, settings);
    Check(!converted.info.reevaluation, "a static surface keeps none");
    std::vector<Float3> vertices, vertexNormals;
    std::vector<float> tangents;
    const bool ok = base.mesh && base.info.reevaluation &&
        prism::mesh::Reevaluate(*base.info.reevaluation, *base.mesh, moved, vertices, vertexNormals, tangents);
    Check(ok && converted.mesh && vertices.size() == converted.mesh->vertices.size() &&
              tangents.size() == converted.mesh->tangents.size(),
          "the same vertex count as a conversion of the moved points");
    float vertexError = 0.0f, shadingError = 0.0f;
    if (ok && converted.mesh && vertices.size() == converted.mesh->vertices.size()) {
        for (size_t v = 0; v < vertices.size(); ++v) {
            vertexError = std::max(vertexError, (vertices[v] - converted.mesh->vertices[v]).length());
            shadingError = std::max(shadingError, (vertexNormals[v] - converted.mesh->normals[v]).length());
        }
        for (size_t i = 0; i < std::min(tangents.size(), converted.mesh->tangents.size()); ++i)
            shadingError = std::max(shadingError, std::abs(tangents[i] - converted.mesh->tangents[i]));
    }
    Check(vertexError < 1e-5f && shadingError < 1e-4f, "reevaluated vertices, normals and tangents match");

    // Topology OpenSubdiv cannot take is refused, not refined.
    {
        Input bad = input;
        Check(ValidTopology(bad, 8), "the cube's topology is valid");
        const std::vector<int> shortIndices(kIndices.begin(), kIndices.end() - 4);
        bad.faceVertexIndices = shortIndices;
        Check(!ValidTopology(bad, 8) && !Refine(bad).valid, "counts that sum past the indices are refused");
        std::vector<int> outOfRange = kIndices;
        outOfRange[5] = 8;
        bad.faceVertexIndices = outOfRange;
        Check(!ValidTopology(bad, 8) && !Refine(bad).valid, "an index past the points is refused");
        const std::vector<int> degenerate = {4, 4, 4, 4, 4, 2};
        bad.faceVertexIndices = kIndices;
        bad.faceVertexCounts = degenerate;
        Check(!ValidTopology(bad, 8) && !Refine(bad).valid, "a face with fewer than three corners is refused");
        const std::vector<int> hole = {6};
        bad = input;
        bad.holes = hole;
        Check(!ValidTopology(bad, 8) && !Refine(bad).valid, "a hole past the faces is refused");
    }

    // MalformedFaceCount counts the faces the polygon conversion skips: the
    // loaders that convert later (the CLI's scene) report them up front.
    {
        prism::mesh::MeshSource polygons;
        polygons.points.type = prism::mesh::PrimvarView::Type::Float;
        polygons.points.components = 3;
        polygons.points.array = true;
        polygons.points.interpolation = prism::mesh::Interpolation::Vertex;
        polygons.points.data = kPoints.data();
        polygons.points.size = kPoints.size() / 3;
        const std::vector<int> shortIndices(kIndices.begin(), kIndices.end() - 4);
        std::vector<int> outOfRange = kIndices;
        outOfRange[5] = 8;
        const std::vector<int> twoCorners = {4, 4, 4, 4, 4, 2};
        const std::vector<int> noHoles, holeOverBad = {1};
        struct Case {
            std::vector<int> const& counts;
            std::vector<int> const& indices;
            std::vector<int> const& holes;
            size_t expected;
            char const* what;
        };
        const Case cases[] = {
            {kCounts, kIndices, noHoles, 0, "a valid cube has no malformed faces"},
            {kCounts, shortIndices, noHoles, 1, "the face past the indices is malformed"},
            {kCounts, outOfRange, noHoles, 1, "a face with an index past the points is malformed"},
            {kCounts, outOfRange, holeOverBad, 0, "a hole's indices are not checked"},
            {twoCorners, kIndices, noHoles, 1, "a face with two corners is malformed"},
        };
        for (Case const& c : cases) {
            for (std::string_view scheme : {std::string_view(), std::string_view("catmullClark")}) {
                polygons.faceVertexCounts = c.counts;
                polygons.faceVertexIndices = c.indices;
                polygons.holeIndices = c.holes;
                polygons.subdivisionScheme = scheme;
                prism::mesh::SubdivisionSettings level;
                level.level = 2;
                const prism::mesh::MeshConversion converted = prism::mesh::ConvertMesh(polygons, level);
                const size_t counted = prism::mesh::MalformedFaceCount(c.counts, c.indices, c.holes, 8);
                Check(counted == c.expected && converted.info.malformedFaceCount == counted, c.what);
            }
        }
        Check(prism::mesh::MalformedFacesWarning("/World/Cube", 1) == "PrismRT: mesh </World/Cube> skipped 1 malformed faces",
              "the malformed-face warning names the prim");
        Check(prism::mesh::InvalidSubdivisionTopologyWarning("/World/Cube").starts_with(
                  "PrismRT: mesh </World/Cube> has invalid subdivision topology"),
              "the topology warning names the prim");
    }

    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("subdivision ok\n");
    return 0;
}
