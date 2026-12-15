#pragma once

#include <pxr/imaging/hd/filteringSceneIndex.h>
#include <pxr/pxr.h>

PXR_NAMESPACE_OPEN_SCOPE

// Gives the meshes that HdsiImplicitSurfaceSceneIndex makes of cubes,
// cylinders, cones, capsules and planes the points, topology and normals of
// src/mesh/implicit_mesh.h (as a polygon mesh): the standalone USD reader
// builds them there too, and a box is shaded with flat faces instead of as
// if its faces met in rounded edges. `converted` is the implicit-surface
// scene index's output, `original` the scene index it reads (the shapes'
// own parameters).
class PrismImplicitMeshSceneIndex : public HdSingleInputFilteringSceneIndexBase {
public:
    static TfRefPtr<PrismImplicitMeshSceneIndex> New(HdSceneIndexBaseRefPtr const& converted,
                                                     HdSceneIndexBaseRefPtr const& original);

    HdSceneIndexPrim GetPrim(SdfPath const& primPath) const override;
    SdfPathVector GetChildPrimPaths(SdfPath const& primPath) const override;

protected:
    PrismImplicitMeshSceneIndex(HdSceneIndexBaseRefPtr const& converted,
                                HdSceneIndexBaseRefPtr const& original);
    void _PrimsAdded(HdSceneIndexBase const&, HdSceneIndexObserver::AddedPrimEntries const&) override;
    void _PrimsRemoved(HdSceneIndexBase const&, HdSceneIndexObserver::RemovedPrimEntries const&) override;
    void _PrimsDirtied(HdSceneIndexBase const&, HdSceneIndexObserver::DirtiedPrimEntries const&) override;

private:
    HdSceneIndexBaseRefPtr _original;
};

PXR_NAMESPACE_CLOSE_SCOPE
