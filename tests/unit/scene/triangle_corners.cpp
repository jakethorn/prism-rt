// A triangle hit's attributes read straight from the mesh (SceneManager::FetchTriangle,
// prism::LerpCorners) against Embree's rtcInterpolate0 over the buffers the mesh shares
// with its geometry.

#include "scene/scene_manager.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <random>

namespace {

bool Close(float a, float b)
{
    return std::abs(a - b) <= 1.0e-5f * std::max(1.0f, std::max(std::abs(a), std::abs(b)));
}

bool Same(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

} // namespace

int main()
{
    RTCDevice device = rtcNewDevice(nullptr);
    if (!device) {
        std::cerr << "cannot create Embree device\n";
        return 1;
    }
    int failures = 0;
    {
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> coordinate(-50.0f, 50.0f), unit(0.0f, 1.0f);
        Mesh mesh;
        const unsigned vertexCount = 600, triangleCount = 400;
        for (unsigned i = 0; i < vertexCount; ++i) {
            mesh.vertices.push_back(Float3(coordinate(rng), coordinate(rng), coordinate(rng)));
            mesh.normals.push_back(Float3(coordinate(rng), coordinate(rng), coordinate(rng)).normalize());
            mesh.texcoords.push_back(Float2(unit(rng) * 8.0f, unit(rng) * 8.0f));
        }
        for (unsigned t = 0; t < triangleCount; ++t)
            for (int c = 0; c < 3; ++c) mesh.indices.push_back(unsigned(rng() % vertexCount));
        mesh.createEmbreeGeometry(device);

        size_t compared = 0, identical = 0;
        for (int k = 0; k < 20000; ++k) {
            const unsigned prim = unsigned(rng() % triangleCount);
            float u = unit(rng), v = unit(rng);
            if (u + v > 1.0f) {
                u = 1.0f - u;
                v = 1.0f - v;
            }
            if (k % 5 == 0) u = 0.0f;
            RTCRayHit raw{};
            raw.ray.org_x = 0.0f; raw.ray.org_y = 0.0f; raw.ray.org_z = -100.0f;
            raw.ray.dir_x = 0.0f; raw.ray.dir_y = 0.0f; raw.ray.dir_z = 1.0f;
            raw.ray.tfar = 10.0f;
            raw.hit.geomID = 0;
            raw.hit.primID = prim;
            raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
            raw.hit.u = u;
            raw.hit.v = v;
            raw.hit.Ng_x = 0.0f; raw.hit.Ng_y = 0.0f; raw.hit.Ng_z = -1.0f;

            const SceneManager::TriangleFetch triangle = SceneManager::FetchTriangle(mesh, int(prim));
            if (!triangle.positions || !triangle.uvs || !triangle.attributes) {
                std::cerr << "triangle " << prim << " not fetched\n";
                return 1;
            }
            const unsigned* tri = &mesh.indices[3 * size_t(prim)];
            const Float3 e1 = mesh.vertices[tri[1]] - mesh.vertices[tri[0]];
            const Float3 e2 = mesh.vertices[tri[2]] - mesh.vertices[tri[0]];
            for (int c = 0; c < 3; ++c)
                if (!Same(triangle.e1[c], e1[c]) || !Same(triangle.e2[c], e2[c])) {
                    std::cerr << "triangle " << prim << " edges differ\n";
                    return 1;
                }

            const RayHit direct(raw, &mesh.geom, RTC_GEOMETRY_TYPE_TRIANGLE, nullptr, &triangle.corners);
            const RayHit embree(raw, &mesh.geom, RTC_GEOMETRY_TYPE_TRIANGLE, nullptr, nullptr);
            const float a[9] = {direct.n.x(), direct.n.y(), direct.n.z(), direct.u, direct.v,
                                direct.tangent.x(), direct.tangent.y(), direct.tangent.z(), direct.bitangent_sign};
            const float b[9] = {embree.n.x(), embree.n.y(), embree.n.z(), embree.u, embree.v,
                                embree.tangent.x(), embree.tangent.y(), embree.tangent.z(), embree.bitangent_sign};
            for (int i = 0; i < 9; ++i) {
                ++compared;
                if (Same(a[i], b[i])) ++identical;
                else if (!Close(a[i], b[i])) {
                    if (++failures < 5)
                        std::cerr << "prim " << prim << " (" << u << ", " << v << ") value " << i << ": " << a[i]
                                  << " vs Embree " << b[i] << "\n";
                }
            }
        }
        // Bit-identical where Embree's interpolation uses no fused multiply-add
        // (reported, not required: Embree picks its code path at run time).
        std::cout << identical << " of " << compared << " values bit-identical to rtcInterpolate0\n";

        // Indices past an attribute array: Embree's interpolation is kept.
        mesh.indices[0] = vertexCount;
        const SceneManager::TriangleFetch outside = SceneManager::FetchTriangle(mesh, 0);
        if (outside.positions || outside.uvs || outside.attributes) {
            std::cerr << "out-of-range triangle fetched\n";
            ++failures;
        }
        if (SceneManager::FetchTriangle(mesh, -1).positions ||
            SceneManager::FetchTriangle(mesh, int(triangleCount)).positions) {
            std::cerr << "out-of-range primitive fetched\n";
            ++failures;
        }
        rtcReleaseGeometry(mesh.geom);
        mesh.geom = nullptr;
    }
    rtcReleaseDevice(device);
    return failures == 0 ? 0 : 1;
}
