// MergeVertices (src/mesh/mesh_conversion.h) produces exactly what the
// hash-map merge ConvertMesh used before it: the same vertices in the order of
// their first use, the same indices, named primvars and source points, on a
// mesh with seams (equal positions, different normals, texture coordinates or
// tangent signs), duplicated corners and named primvars that tell apart
// vertices that are otherwise equal.

#include "mesh/mesh_conversion.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <unordered_map>

namespace {

int failures = 0;
int gBases = 40;
bool gLocal = false;
void Expect(bool ok, char const* what)
{
    if (!ok) { ++failures; std::cerr << "FAILED: " << what << "\n"; }
}

// The merge as ConvertMesh did it before MergeVertices.
void ReferenceMerge(Mesh& mesh, std::vector<unsigned>* points, size_t pointCount,
                    std::vector<uint8_t> const* leftHanded = nullptr)
{
    const bool shared = leftHanded != nullptr;
    struct VertexHash {
        size_t operator()(std::array<uint32_t, 14> const& value) const {
            size_t h = 0;
            for (auto bits : value) h ^= std::hash<uint32_t>{}(bits) + size_t{0x9e3779b9} + (h << 6) + (h >> 2);
            return h;
        }
    };
    std::unordered_map<std::array<uint32_t, 14>, unsigned, VertexHash> uniqueVertices;
    const size_t extraCount = size_t(mesh.primvarStride);
    std::vector<float> compactExtras;
    uniqueVertices.reserve(mesh.vertices.size());
    const size_t compactEstimate = std::min(mesh.vertices.size(), pointCount);
    std::vector<Float3> compactPositions, compactNormals;
    std::vector<Float2> compactUvs;
    std::vector<float> compactTangents;
    compactPositions.reserve(compactEstimate);
    std::vector<unsigned> remap(mesh.vertices.size());
    std::vector<unsigned> compactPoints;
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto& p = mesh.vertices[i]; const auto& n = mesh.normals[i];
        const auto& uv = mesh.texcoords[i];
        const float values[12] = {p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), uv.u(), uv.v(),
            shared ? 0.0f : mesh.tangents[4 * i], shared ? 0.0f : mesh.tangents[4 * i + 1],
            shared ? 0.0f : mesh.tangents[4 * i + 2], shared ? 0.0f : mesh.tangents[4 * i + 3]};
        std::array<uint32_t, 14> key{};
        for (size_t c = 0; c < 12; ++c) key[c] = std::bit_cast<uint32_t>(values[c]);
        if (shared) key[8] = (*leftHanded)[i];
        float const* extra = extraCount ? mesh.primvarValues.data() + i * extraCount : nullptr;
        if (extra) {
            uint64_t digest = 1469598103934665603ull;
            for (size_t c = 0; c < extraCount; ++c) digest = (digest ^ std::bit_cast<uint32_t>(extra[c])) * 1099511628211ull;
            key[12] = uint32_t(digest); key[13] = uint32_t(digest >> 32);
        }
        auto [found, inserted] = uniqueVertices.emplace(key, static_cast<unsigned>(compactPositions.size()));
        bool fresh = inserted;
        if (!inserted && extra &&
            !std::equal(extra, extra + extraCount, compactExtras.data() + size_t(found->second) * extraCount))
            fresh = true;
        remap[i] = fresh ? static_cast<unsigned>(compactPositions.size()) : found->second;
        if (fresh) {
            compactPositions.push_back(p); compactNormals.push_back(n); compactUvs.push_back(uv);
            if (!shared) compactTangents.insert(compactTangents.end(), values + 8, values + 12);
            if (extra) compactExtras.insert(compactExtras.end(), extra, extra + extraCount);
            if (points) compactPoints.push_back((*points)[i]);
        }
    }
    for (auto& index : mesh.indices) index = remap[index];
    mesh.vertices = std::move(compactPositions); mesh.normals = std::move(compactNormals);
    mesh.texcoords = std::move(compactUvs); mesh.tangents = std::move(compactTangents);
    mesh.primvarValues = std::move(compactExtras);
    if (points) *points = std::move(compactPoints);
}

template <class A, class B>
bool SameBytes(A const& a, B const& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
}

struct Case {
    Mesh mesh;
    std::vector<unsigned> points;
    std::vector<uint8_t> left;  // shared tangents: the handedness of each corner
};

// Corners drawn from a pool of tuples; pool entries share positions and
// differ in one attribute (the seams), include signed zeros, and the named
// primvars split otherwise equal tuples.
Case Build(unsigned seed, size_t corners, int stride, bool shared = false)
{
    std::mt19937 rng(seed);
    auto real = [&] { return std::uniform_real_distribution<float>(-2.0f, 2.0f)(rng); };
    struct Tuple { Float3 p, n; Float2 uv; float t[4]; float extra[4]; unsigned point; };
    std::vector<Tuple> pool;
    for (int i = 0; i < gBases; ++i) {
        Tuple base{Float3(real(), real(), real()), Float3(real(), real(), 1.0f), Float2(real(), real()),
                   {real(), real(), real(), 1.0f}, {real(), 0.0f, real(), 1.0f}, unsigned(i)};
        if (i % 7 == 0) base.p = Float3(-0.0f, 0.0f, base.p.z());
        pool.push_back(base);
        Tuple normalSeam = base; normalSeam.n = Float3(-base.n.x(), base.n.y(), base.n.z());
        Tuple uvSeam = base; uvSeam.uv = Float2(base.uv.u() + 1.0f, base.uv.v());
        Tuple signSeam = base; signSeam.t[3] = -1.0f;
        Tuple primvarSeam = base; primvarSeam.extra[0] += 1.0f; primvarSeam.extra[3] = -0.0f;
        for (Tuple const& t : {normalSeam, uvSeam, signSeam, primvarSeam}) pool.push_back(t);
    }
    Case c;
    c.mesh.primvarStride = stride;
    for (size_t i = 0; i < corners; ++i) {
        Tuple const& t = pool[gLocal ? (i / 4 + rng() % 24) % pool.size() : rng() % pool.size()];
        c.mesh.vertices.push_back(t.p);
        c.mesh.normals.push_back(t.n);
        c.mesh.texcoords.push_back(t.uv);
        if (shared) c.left.push_back(t.t[3] < 0.0f ? 1 : 0);
        else c.mesh.tangents.insert(c.mesh.tangents.end(), t.t, t.t + 4);
        for (int k = 0; k < stride; ++k) c.mesh.primvarValues.push_back(t.extra[k % 4]);
        c.mesh.indices.push_back(unsigned(i));
        c.points.push_back(t.point);
    }
    return c;
}

} // namespace

int main()
{
    for (int stride : {0, 1, 4, 7}) {
        for (size_t corners : {size_t(0), size_t(3), size_t(300), size_t(30000)}) {
            for (bool withPoints : {false, true})
            for (bool shared : {false, true}) {
                Case a = Build(11u + unsigned(stride), corners, stride, shared);
                Case b = Build(11u + unsigned(stride), corners, stride, shared);
                const size_t estimate = corners / 3;
                ReferenceMerge(a.mesh, withPoints ? &a.points : nullptr, estimate, shared ? &a.left : nullptr);
                prism::mesh::MergeVertices(b.mesh, withPoints ? &b.points : nullptr, estimate, b.left);
                const std::string name = "stride " + std::to_string(stride) + ", " + std::to_string(corners) +
                    " corners" + (withPoints ? ", points" : "") + (shared ? ", shared tangents" : "");
                Expect(SameBytes(a.mesh.vertices, b.mesh.vertices), (name + ": vertices").c_str());
                Expect(SameBytes(a.mesh.normals, b.mesh.normals), (name + ": normals").c_str());
                Expect(SameBytes(a.mesh.texcoords, b.mesh.texcoords), (name + ": texcoords").c_str());
                Expect(SameBytes(a.mesh.tangents, b.mesh.tangents), (name + ": tangents").c_str());
                Expect(SameBytes(a.mesh.primvarValues, b.mesh.primvarValues), (name + ": primvars").c_str());
                Expect(SameBytes(a.mesh.indices, b.mesh.indices), (name + ": indices").c_str());
                Expect(SameBytes(a.points, b.points), (name + ": points").c_str());
                if (shared) Expect(b.mesh.tangents.empty(), (name + ": no tangents kept").c_str());
                if (corners == 30000 && stride == 4)
                    Expect(b.mesh.vertices.size() < corners && b.mesh.vertices.size() > 40, "the mesh merged some, not all");
            }
        }
    }
    // The estimate is only a hint.
    for (size_t estimate : {size_t(0), size_t(1), size_t(1) << 20}) {
        Case a = Build(5, 2000, 2), b = Build(5, 2000, 2);
        ReferenceMerge(a.mesh, &a.points, 100);
        prism::mesh::MergeVertices(b.mesh, &b.points, estimate);
        Expect(SameBytes(a.mesh.vertices, b.mesh.vertices) && SameBytes(a.mesh.indices, b.mesh.indices) &&
                   SameBytes(a.points, b.points), "estimate does not change the result");
    }
    {
        // A large mesh, whose corners hash in parallel and whose table grows
        // (a low estimate), with locality like a real mesh's; the timings
        // print with PRISM_VERTEX_MERGE_TIMING set.
        gBases = 120000;
        gLocal = true;
        Case a = Build(3, 2000000, 3), b = Build(3, 2000000, 3);
        auto t0 = std::chrono::steady_clock::now();
        ReferenceMerge(a.mesh, &a.points, 600000);
        auto t1 = std::chrono::steady_clock::now();
        prism::mesh::MergeVertices(b.mesh, &b.points, 1000);
        auto t2 = std::chrono::steady_clock::now();
        Expect(SameBytes(a.mesh.vertices, b.mesh.vertices) && SameBytes(a.mesh.normals, b.mesh.normals) &&
                   SameBytes(a.mesh.texcoords, b.mesh.texcoords) && SameBytes(a.mesh.tangents, b.mesh.tangents) &&
                   SameBytes(a.mesh.primvarValues, b.mesh.primvarValues) && SameBytes(a.mesh.indices, b.mesh.indices) &&
                   SameBytes(a.points, b.points), "large mesh");
        if (std::getenv("PRISM_VERTEX_MERGE_TIMING"))
            std::cout << "reference " << std::chrono::duration<double, std::milli>(t1 - t0).count() << " ms, new "
                      << std::chrono::duration<double, std::milli>(t2 - t1).count() << " ms, "
                      << b.mesh.vertices.size() << " unique of 2000000\n";
    }
    if (failures) return 1;
    std::cout << "vertex merge agrees with the reference\n";
    return 0;
}
