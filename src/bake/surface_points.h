#pragma once

// Surface points: a film whose pixels are points on surfaces instead of
// camera rays (UV layouts). The internal seam
// between where the points come from and what is evaluated at them:
// - a SurfacePointSource resolves the points of a window of its grid
//   (compact records, one per pixel) and turns a point into the surface
//   there (the hit SceneManager::prepareHit makes, its material and ids);
// - the session's host pass evaluates geometric and material AOVs at those
//   surfaces and does not know which source made them.
// Two sources: UvPlane (no geometry: the canonical flat surface) and
// MeshUvLayout (a placement's converted mesh rasterised in UV space). A
// point list or the integrator's lighting path can take the same points
// later without a public API change.

#include "core/internal_export.h"
#include "mesh/mesh_conversion.h"
#include "core/ray.h"

#include <prism/session.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

class Material;
class Mesh;
class SceneManager;

namespace prism::bake {

// One pixel's point as a source resolves it.
struct SurfacePoint {
    // The Embree placement (UvPlane: kPlanePlacement); kEmptyPoint: no
    // surface (an uncovered texel).
    int32_t placement = -1;
    uint32_t triangle = 0;   // of the converted mesh
    float b1 = 0, b2 = 0;    // Embree barycentrics (weights of the triangle's second and third vertex)
    float u = 0, v = 0;      // the texel centre's uv, exact (never re-interpolated)
};
constexpr int32_t kEmptyPoint = -1;
constexpr int32_t kPlanePlacement = -2;

// A hit that misses (Surface's default).
inline RayHit MissHit()
{
    RTCRayHit query{};
    query.hit.geomID = RTC_INVALID_GEOMETRY_ID;
    query.hit.primID = RTC_INVALID_GEOMETRY_ID;
    for (auto& id : query.hit.instID) id = RTC_INVALID_GEOMETRY_ID;
    return RayHit(query);
}

// What the AOVs read at a point.
struct Surface {
    RayHit hit = MissHit();
    Material* material = nullptr;
    int32_t primId = -1, instanceId = -1, elementId = -1;
};

struct PointStats {
    uint64_t covered = 0;     // points with a surface
    uint64_t overlapped = 0;  // of them, covered by more than one triangle
};

// The texel centre of index i of n over [lo, hi] (index 0 at lo), computed
// in double and rounded once to float. Rows count from the top: row y of an
// image of height n is index n - 1 - y over [vMin, vMax].
inline float TexelCentre(double lo, double hi, unsigned i, unsigned n)
{
    return float(lo + (double(i) + 0.5) / double(n) * (hi - lo));
}

class SurfacePointSource {
public:
    virtual ~SurfacePointSource() = default;
    // The points of `window` of the source's grid, row-major, top row first
    // (window.width * window.height entries).
    virtual PointStats resolve(Window const& window, std::span<SurfacePoint> points) const = 0;
    // The surface at a point (thread-safe); false for an empty point.
    virtual bool surface(SurfacePoint const& point, Surface& out) const = 0;
};

// The UV plane: p = (u, v, 0), n = +Z, tangent +X, every texel covered (one
// face: elementId 0, no instance ids), with one material.
class PRISM_INTERNAL_API UvPlane final : public SurfacePointSource {
public:
    UvPlane(Material* material, Float2 uvMin, Float2 uvMax, unsigned width, unsigned height);
    PointStats resolve(Window const& window, std::span<SurfacePoint> points) const override;
    bool surface(SurfacePoint const& point, Surface& out) const override;

private:
    Material* m_material;
    Float2 m_min, m_max;
    unsigned m_width, m_height;
};

// The ids a placement reports (the session's id AOVs).
struct PlacementIds {
    int32_t primId = -1, instanceId = -1;
    // The coarse face per triangle (elementId); empty with triangleList: the
    // triangle; empty otherwise: none (-1).
    prism::mesh::SharedFaceTable coarseFaces;
    bool triangleList = false;
};

// A placement's converted mesh (after subdivision, displacement and vertex
// merging: the triangles that render) rasterised in UV space: a texel is
// covered when its centre is inside a triangle, with a top-left rule on
// edges; where triangles overlap the lowest triangle index wins and the
// texel counts as overlapped. Edge tests are exact (floating-point filter
// with an exact fallback). The surface at a point is the hit of a ray from
// the front, built as prepareHit builds a ray's, with the position
// interpolated in double and the uv of the texel centre.
class PRISM_INTERNAL_API MeshUvLayout final : public SurfacePointSource {
public:
    // `uvSet`: empty for the mesh's uvs, else a primvar of at least two
    // components. Throws prism::Error(InvalidArgument) when the placement
    // has no triangle mesh or the set does not exist.
    MeshUvLayout(SceneManager& manager, int placement, PlacementIds ids, std::string const& uvSet, Float2 uvMin,
                 Float2 uvMax, unsigned width, unsigned height);
    PointStats resolve(Window const& window, std::span<SurfacePoint> points) const override;
    bool surface(SurfacePoint const& point, Surface& out) const override;

private:
    Float2 uvOf(unsigned vertex) const;

    SceneManager& m_manager;
    int m_placement;
    Mesh const* m_mesh = nullptr;
    PlacementIds m_ids;
    bool m_primaryUvs = true;
    int m_uvOffset = 0;
    bool m_instanced = false;
    float m_transform[12]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // object to world, 3x4 row-major
    Float2 m_min, m_max;
    unsigned m_width, m_height;
};

// Exact sign of the orientation of p against the directed edge a -> b
// (positive: p on its left), for float coordinates held in doubles.
PRISM_INTERNAL_API int Orientation(double ax, double ay, double bx, double by, double px, double py);

} // namespace prism::bake
