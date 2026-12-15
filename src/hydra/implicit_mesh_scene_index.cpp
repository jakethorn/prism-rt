#include "implicit_mesh_scene_index.h"

#include "mesh/implicit_mesh.h"

#include <pxr/imaging/hd/capsuleSchema.h>
#include <pxr/imaging/hd/coneSchema.h>
#include <pxr/imaging/hd/cubeSchema.h>
#include <pxr/imaging/hd/cylinderSchema.h>
#include <pxr/imaging/hd/meshSchema.h>
#include <pxr/imaging/hd/meshTopologySchema.h>
#include <pxr/imaging/hd/overlayContainerDataSource.h>
#include <pxr/imaging/hd/planeSchema.h>
#include <pxr/imaging/hd/primvarSchema.h>
#include <pxr/imaging/hd/primvarsSchema.h>
#include <pxr/imaging/hd/retainedDataSource.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/imaging/pxOsd/tokens.h>

#include <optional>

PXR_NAMESPACE_OPEN_SCOPE

namespace {

template <class Handle>
double ReadDouble(Handle const& source, double fallback)
{
    return source ? source->GetTypedValue(0.0f) : fallback;
}

TfToken ReadAxis(HdTokenDataSourceHandle const& source)
{
    return source ? source->GetTypedValue(0.0f) : TfToken("Z");
}

// The shape's mesh, from the parameters it is generated from (the fallbacks
// are UsdGeom's).
std::optional<prism::implicit_shapes::Mesh> MeshOf(HdSceneIndexPrim const& shape)
{
    namespace shapes = prism::implicit_shapes;
    if (shape.primType == HdPrimTypeTokens->cube) {
        const HdCubeSchema schema = HdCubeSchema::GetFromParent(shape.dataSource);
        return shapes::CubeMesh(float(ReadDouble(schema.GetSize(), 2.0)));
    }
    if (shape.primType == HdPrimTypeTokens->plane) {
        const HdPlaneSchema schema = HdPlaneSchema::GetFromParent(shape.dataSource);
        return shapes::PlaneMesh(float(ReadDouble(schema.GetWidth(), 2.0)),
                                 float(ReadDouble(schema.GetLength(), 2.0)), ReadAxis(schema.GetAxis()));
    }
    if (shape.primType == HdPrimTypeTokens->cylinder) {
        const HdCylinderSchema schema = HdCylinderSchema::GetFromParent(shape.dataSource);
        return shapes::CylinderMesh(float(ReadDouble(schema.GetRadius(), 1.0)),
                                    float(ReadDouble(schema.GetHeight(), 2.0)), ReadAxis(schema.GetAxis()));
    }
    if (shape.primType == HdPrimTypeTokens->cone) {
        const HdConeSchema schema = HdConeSchema::GetFromParent(shape.dataSource);
        return shapes::ConeMesh(float(ReadDouble(schema.GetRadius(), 1.0)),
                                float(ReadDouble(schema.GetHeight(), 2.0)), ReadAxis(schema.GetAxis()));
    }
    if (shape.primType == HdPrimTypeTokens->capsule) {
        const HdCapsuleSchema schema = HdCapsuleSchema::GetFromParent(shape.dataSource);
        return shapes::CapsuleMesh(float(ReadDouble(schema.GetRadius(), 0.5)),
                                   float(ReadDouble(schema.GetHeight(), 1.0)), ReadAxis(schema.GetAxis()));
    }
    return std::nullopt;
}

HdContainerDataSourceHandle Primvar(VtVec3fArray values, TfToken const& interpolation, TfToken const& role)
{
    return HdPrimvarSchema::Builder()
        .SetPrimvarValue(HdRetainedTypedSampledDataSource<VtVec3fArray>::New(std::move(values)))
        .SetInterpolation(HdPrimvarSchema::BuildInterpolationDataSource(interpolation))
        .SetRole(HdPrimvarSchema::BuildRoleDataSource(role))
        .Build();
}

} // namespace

TfRefPtr<PrismImplicitMeshSceneIndex> PrismImplicitMeshSceneIndex::New(
    HdSceneIndexBaseRefPtr const& converted, HdSceneIndexBaseRefPtr const& original)
{
    return TfCreateRefPtr(new PrismImplicitMeshSceneIndex(converted, original));
}

PrismImplicitMeshSceneIndex::PrismImplicitMeshSceneIndex(HdSceneIndexBaseRefPtr const& converted,
                                                         HdSceneIndexBaseRefPtr const& original)
    : HdSingleInputFilteringSceneIndexBase(converted), _original(original)
{
}

HdSceneIndexPrim PrismImplicitMeshSceneIndex::GetPrim(SdfPath const& primPath) const
{
    HdSceneIndexPrim prim = _GetInputSceneIndex()->GetPrim(primPath);
    if (prim.primType != HdPrimTypeTokens->mesh || !prim.dataSource) return prim;
    auto generated = MeshOf(_original->GetPrim(primPath));
    if (!generated) return prim;
    const PxOsdMeshTopology& topology = generated->topology;
    HdContainerDataSourceHandle meshTopology = HdMeshTopologySchema::Builder()
        .SetFaceVertexCounts(HdRetainedTypedSampledDataSource<VtIntArray>::New(topology.GetFaceVertexCounts()))
        .SetFaceVertexIndices(HdRetainedTypedSampledDataSource<VtIntArray>::New(topology.GetFaceVertexIndices()))
        .SetOrientation(HdRetainedTypedSampledDataSource<TfToken>::New(topology.GetOrientation()))
        .Build();
    HdContainerDataSourceHandle mesh = HdMeshSchema::Builder()
        .SetTopology(meshTopology)
        .SetSubdivisionScheme(HdRetainedTypedSampledDataSource<TfToken>::New(PxOsdOpenSubdivTokens->none))
        .Build();
    HdContainerDataSourceHandle primvars = HdRetainedContainerDataSource::New(
        HdPrimvarsSchemaTokens->points,
        Primvar(std::move(generated->points), HdPrimvarSchemaTokens->vertex, HdPrimvarSchemaTokens->point),
        HdPrimvarsSchemaTokens->normals,
        Primvar(std::move(generated->normals), generated->normalsInterpolation, HdPrimvarSchemaTokens->normal));
    prim.dataSource = HdOverlayContainerDataSource::New(
        HdRetainedContainerDataSource::New(HdMeshSchema::GetSchemaToken(), mesh,
                                           HdPrimvarsSchema::GetSchemaToken(), primvars),
        prim.dataSource);
    return prim;
}

SdfPathVector PrismImplicitMeshSceneIndex::GetChildPrimPaths(SdfPath const& primPath) const
{
    return _GetInputSceneIndex()->GetChildPrimPaths(primPath);
}

void PrismImplicitMeshSceneIndex::_PrimsAdded(HdSceneIndexBase const&,
                                              HdSceneIndexObserver::AddedPrimEntries const& entries)
{
    _SendPrimsAdded(entries);
}

void PrismImplicitMeshSceneIndex::_PrimsRemoved(HdSceneIndexBase const&,
                                                HdSceneIndexObserver::RemovedPrimEntries const& entries)
{
    _SendPrimsRemoved(entries);
}

// A change of a shape's parameters changes its points; the normals follow
// them.
void PrismImplicitMeshSceneIndex::_PrimsDirtied(HdSceneIndexBase const&,
                                                HdSceneIndexObserver::DirtiedPrimEntries const& entries)
{
    HdSceneIndexObserver::DirtiedPrimEntries result = entries;
    static const HdDataSourceLocator normals =
        HdPrimvarsSchema::GetDefaultLocator().Append(HdPrimvarsSchemaTokens->normals);
    for (auto& entry : result) {
        if (entry.dirtyLocators.Intersects(HdPrimvarsSchema::GetDefaultLocator()) ||
            entry.dirtyLocators.Intersects(HdMeshSchema::GetDefaultLocator()))
            entry.dirtyLocators.insert(normals);
    }
    _SendPrimsDirtied(result);
}

PXR_NAMESPACE_CLOSE_SCOPE
