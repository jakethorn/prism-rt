#pragma once

// The meshes of USD's implicit shapes (UsdGeomCube, Cylinder, Cone, Capsule,
// Plane): points, topology and normals from the geometry generators, so both
// USD loaders (the standalone reader and the Hydra delegate) shade and
// tessellate them alike.
//
// The generators' topology names the bilinear scheme, and the normals they
// give are the intended ones (flat faces for the cube and the plane, smooth
// around the cylinder, cone and capsule). Refining the bilinear mesh would
// replace them with the limit surface's, which rounds the edges of a box, so
// the mesh is a polygon mesh (scheme none) with the normals authored.

#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/base/tf/token.h>
#include <pxr/base/vt/array.h>
#include <pxr/imaging/geomUtil/capsuleMeshGenerator.h>
#include <pxr/imaging/geomUtil/coneMeshGenerator.h>
#include <pxr/imaging/geomUtil/cuboidMeshGenerator.h>
#include <pxr/imaging/geomUtil/cylinderMeshGenerator.h>
#include <pxr/imaging/geomUtil/planeMeshGenerator.h>
#include <pxr/imaging/pxOsd/meshTopology.h>
#include <pxr/imaging/pxOsd/tokens.h>
#include <pxr/usd/usdGeom/tokens.h>

namespace prism::implicit_shapes {

// The tessellation of the generated meshes.
inline constexpr size_t kRadialSegments = 10;
inline constexpr size_t kCapAxialSegments = 4;

// The basis that turns the Z-aligned generated shapes to their axis.
inline pxr::GfMatrix4d AxisBasis(pxr::TfToken const& axis)
{
    pxr::GfVec4d u, v, spine;
    if (axis == pxr::UsdGeomTokens->x) {
        u = pxr::GfVec4d::YAxis(); v = pxr::GfVec4d::ZAxis(); spine = pxr::GfVec4d::XAxis();
    } else if (axis == pxr::UsdGeomTokens->y) {
        u = pxr::GfVec4d::ZAxis(); v = pxr::GfVec4d::XAxis(); spine = pxr::GfVec4d::YAxis();
    } else {
        u = pxr::GfVec4d::XAxis(); v = pxr::GfVec4d::YAxis(); spine = pxr::GfVec4d::ZAxis();
    }
    pxr::GfMatrix4d basis;
    basis.SetRow(0, u); basis.SetRow(1, v); basis.SetRow(2, spine); basis.SetRow(3, pxr::GfVec4d::WAxis());
    return basis;
}

struct Mesh {
    pxr::PxOsdMeshTopology topology;
    pxr::VtVec3fArray points;
    pxr::VtVec3fArray normals;
    pxr::TfToken normalsInterpolation;
};

// The cone's and the capsule's sides are quads whose last two points coincide
// at the tip (one copy of the point per segment, each with its own normal). A
// quad like that triangulates to a real triangle that takes either copy, and
// the loaders' triangulations pick different ones, so the tip would shade
// differently between them. The quad becomes the triangle with the copy whose
// normal follows the segment's other two points.
inline void CollapseDegenerateQuads(Mesh& m)
{
    if (m.normalsInterpolation != pxr::UsdGeomTokens->vertex) return;
    const pxr::VtIntArray& counts = m.topology.GetFaceVertexCounts();
    const pxr::VtIntArray& indices = m.topology.GetFaceVertexIndices();
    pxr::VtIntArray newCounts, newIndices;
    bool changed = false;
    size_t at = 0;
    for (int count : counts) {
        bool collapsed = false;
        if (count == 4) {
            for (int k = 0; k < 4 && !collapsed; ++k) {
                const int a = indices[at + k], b = indices[at + (k + 1) % 4];
                if (a == b || (m.points[a] - m.points[b]).GetLengthSq() > 1e-12f) continue;
                const int p = indices[at + (k + 2) % 4], q = indices[at + (k + 3) % 4];
                const pxr::GfVec3f along = m.normals[p] + m.normals[q];
                const int keep = pxr::GfDot(m.normals[a], along) >= pxr::GfDot(m.normals[b], along) ? a : b;
                newCounts.push_back(3);
                newIndices.push_back(keep);
                newIndices.push_back(p);
                newIndices.push_back(q);
                collapsed = changed = true;
            }
        }
        if (!collapsed) {
            newCounts.push_back(count);
            for (int k = 0; k < count; ++k) newIndices.push_back(indices[at + k]);
        }
        at += size_t(count);
    }
    if (changed)
        m.topology = pxr::PxOsdMeshTopology(m.topology.GetScheme(), m.topology.GetOrientation(), newCounts,
                                             newIndices);
}

inline Mesh CubeMesh(float size)
{
    using G = pxr::GeomUtilCuboidMeshGenerator;
    Mesh m;
    m.topology = G::GenerateTopology();
    m.points.resize(G::ComputeNumPoints());
    G::GeneratePoints(m.points.begin(), size, size, size);
    m.normals.resize(G::ComputeNumNormals());
    G::GenerateNormals(m.normals.begin());
    m.normalsInterpolation = G::GetNormalsInterpolation();
    return m;
}

inline Mesh PlaneMesh(float width, float length, pxr::TfToken const& axis)
{
    using G = pxr::GeomUtilPlaneMeshGenerator;
    const pxr::GfMatrix4d basis = AxisBasis(axis);
    Mesh m;
    m.topology = G::GenerateTopology();
    m.points.resize(G::ComputeNumPoints());
    G::GeneratePoints(m.points.begin(), width, length, &basis);
    m.normals.resize(G::ComputeNumNormals());
    G::GenerateNormals(m.normals.begin(), &basis);
    m.normalsInterpolation = G::GetNormalsInterpolation();
    return m;
}

inline Mesh CylinderMesh(float radius, float height, pxr::TfToken const& axis)
{
    using G = pxr::GeomUtilCylinderMeshGenerator;
    const pxr::GfMatrix4d basis = AxisBasis(axis);
    Mesh m;
    m.topology = G::GenerateTopology(kRadialSegments);
    m.points.resize(G::ComputeNumPoints(kRadialSegments));
    G::GeneratePoints(m.points.begin(), kRadialSegments, radius, height, &basis);
    m.normals.resize(G::ComputeNumNormals(kRadialSegments));
    G::GenerateNormals(m.normals.begin(), kRadialSegments, radius, height, &basis);
    m.normalsInterpolation = G::GetNormalsInterpolation();
    CollapseDegenerateQuads(m);
    return m;
}

inline Mesh ConeMesh(float radius, float height, pxr::TfToken const& axis)
{
    using G = pxr::GeomUtilConeMeshGenerator;
    const pxr::GfMatrix4d basis = AxisBasis(axis);
    Mesh m;
    m.topology = G::GenerateTopology(kRadialSegments);
    m.points.resize(G::ComputeNumPoints(kRadialSegments));
    G::GeneratePoints(m.points.begin(), kRadialSegments, radius, height, &basis);
    m.normals.resize(G::ComputeNumNormals(kRadialSegments));
    G::GenerateNormals(m.normals.begin(), kRadialSegments, radius, height, &basis);
    m.normalsInterpolation = G::GetNormalsInterpolation();
    CollapseDegenerateQuads(m);
    return m;
}

inline Mesh CapsuleMesh(float radius, float height, pxr::TfToken const& axis)
{
    using G = pxr::GeomUtilCapsuleMeshGenerator;
    const pxr::GfMatrix4d basis = AxisBasis(axis);
    Mesh m;
    m.topology = G::GenerateTopology(kRadialSegments, kCapAxialSegments);
    m.points.resize(G::ComputeNumPoints(kRadialSegments, kCapAxialSegments));
    G::GeneratePoints(m.points.begin(), kRadialSegments, kCapAxialSegments, radius, height, &basis);
    m.normals.resize(G::ComputeNumNormals(kRadialSegments, kCapAxialSegments));
    G::GenerateNormals(m.normals.begin(), kRadialSegments, kCapAxialSegments, radius, height, &basis);
    m.normalsInterpolation = G::GetNormalsInterpolation();
    CollapseDegenerateQuads(m);
    return m;
}

} // namespace prism::implicit_shapes
