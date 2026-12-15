// Buffers a Mesh shares with Embree (indices, normals, texcoords, tangents) keep spare
// capacity: Embree loads 16 bytes at the last element, which reads past the end of
// elements smaller than 16 bytes. The element counts handed to Embree stay as they were.
#include "scene/geometry.h"

#include <embree4/rtcore.h>

#include <iostream>

namespace {

int failures = 0;

// Bytes readable from the start of the last element to the end of the allocation.
template <class T>
void Check(std::vector<T> const& values, size_t elementCount, char const* name)
{
    const size_t readable = (values.capacity() - values.size() + 1) * sizeof(T);
    if (values.size() != elementCount || readable < 16) {
        std::cerr << "FAILED: " << name << " size " << values.size() << " (expected " << elementCount
                  << "), " << readable << " bytes readable from the last element\n";
        ++failures;
    }
}

} // namespace

int main()
{
    RTCDevice device = rtcNewDevice(nullptr);
    Mesh mesh;
    mesh.vertices = {Float3(0, 0, 0), Float3(1, 0, 0), Float3(0, 1, 0)};
    mesh.normals = {Float3(0, 0, 1), Float3(0, 0, 1), Float3(0, 0, 1)};
    mesh.texcoords = {Float2(0, 0), Float2(1, 0), Float2(0, 1)};
    mesh.indices = {0, 1, 2};
    mesh.createEmbreeGeometry(device);
    Check(mesh.indices, 3, "indices");
    Check(mesh.normals, 3, "normals");
    Check(mesh.texcoords, 3, "texcoords");
    Check(mesh.tangents, 12, "tangents");
    rtcReleaseGeometry(mesh.geom);
    rtcReleaseDevice(device);
    return failures ? 1 : 0;
}
