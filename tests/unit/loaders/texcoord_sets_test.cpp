// Texture coordinate sets of mesh primvars (src/material/program/texcoord_sets.h):
// every loader tags the named primvar that feeds set k (1 .. kMaxTextureSpaces - 1)
// with Mesh::Primvar::texcoordSet. The USD loaders (std and Vt sources, which
// the standalone loader and the Hydra delegate share), the SDK's MeshDesc and
// glTF's TEXCOORD_k agree: a 2-component primvar whose name gives the set and
// whose role is a texture coordinate or unauthored; the first by name wins.

#include "material/program/texcoord_sets.h"
#include "mesh/mesh_conversion.h"
#include "usd/usd_mesh_source.h"

#include <pxr/base/gf/vec2f.h>
#include <pxr/base/gf/vec3f.h>

#include <iostream>
#include <map>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

int failures = 0;
void Expect(bool ok, std::string const& what)
{
    if (!ok) { ++failures; std::cerr << "FAILED: " << what << "\n"; }
}

std::map<std::string, int> Sets(Mesh const& mesh)
{
    std::map<std::string, int> result;
    for (auto const& primvar : mesh.primvars) result[primvar.name] = primvar.texcoordSet;
    return result;
}

} // namespace

int main()
{
    // One quad.
    const std::vector<int> counts{4};
    const std::vector<int> indices{0, 1, 2, 3};
    const std::vector<float> points{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
    const std::vector<float> uv{0, 0, 1, 0, 1, 1, 0, 1};
    const std::vector<float> scalar{0, 1, 2, 3};
    const std::vector<float> vec3{0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3};

    using View = prism::mesh::PrimvarView;
    using prism::mesh::Interpolation;
    using Role = View::Role;
    auto uvView = [&](Role role) {
        View view{Interpolation::Vertex, View::Type::Float, 2, true, uv.data(), 4};
        view.role = role;
        return view;
    };
    prism::mesh::MeshSource source;
    source.faceVertexCounts = counts;
    source.faceVertexIndices = indices;
    source.points = {Interpolation::Vertex, View::Type::Float, 3, true, points.data(), 4};
    source.uvs = uvView(Role::TextureCoordinate);
    source.texcoordSetOf = &prism::material::TexcoordSetOfPrimvar;
    source.primvars.push_back({"st1", uvView(Role::TextureCoordinate)});        // set 1
    source.primvars.push_back({"uv1", uvView(Role::Unauthored)});               // set 1 too: st1 is first by name
    source.primvars.push_back({"st_2", uvView(Role::Unauthored)});              // set 2, no role
    source.primvars.push_back({"UV3", uvView(Role::Other)});                    // a vector named like a set
    source.primvars.push_back({"map4", uvView(Role::TextureCoordinate)});       // set 3 (map<k+1>)
    source.primvars.push_back({"st5", uvView(Role::TextureCoordinate)});        // past the sets
    source.primvars.push_back({"weight", {Interpolation::Vertex, View::Type::Float, 1, true, scalar.data(), 4}});
    source.primvars.push_back({"st2", {Interpolation::Vertex, View::Type::Float, 3, true, vec3.data(), 4}});

    for (std::string_view scheme : {"none", "catmullClark"}) {
        source.subdivisionScheme = scheme;
        const auto converted = prism::mesh::ConvertMesh(source, {});
        Expect(bool(converted.mesh), "the quad converts");
        if (!converted.mesh) continue;
        auto sets = Sets(*converted.mesh);
        const std::string label = " (" + std::string(scheme) + ")";
        Expect(sets["st1"] == 1, "st1 with the texture coordinate role feeds set 1" + label);
        Expect(sets["uv1"] == -1, "uv1 names set 1 after st1: not a set" + label);
        Expect(sets["st_2"] == 2, "st_2 without a role feeds set 2" + label);
        Expect(sets["UV3"] == -1, "UV3 with another role: not a set" + label);
        Expect(sets["map4"] == 3, "map4 feeds set 3" + label);
        Expect(sets["st5"] == -1, "st5: past the sets" + label);
        Expect(sets["weight"] == -1, "weight: not a set" + label);
        Expect(sets["st2"] == -1, "a 3-component st2: not a set" + label);
    }

    // The Vt adapter maps USD's roles (texCoord2f: TextureCoordinate; Hydra
    // spells it textureCoordinate).
    prism::usd::UsdMeshSource vt;
    vt.faceVertexCounts.assign(counts.begin(), counts.end());
    vt.faceVertexIndices.assign(indices.begin(), indices.end());
    VtVec3fArray vtPoints;
    for (size_t i = 0; i < points.size(); i += 3) vtPoints.push_back(GfVec3f(points[i], points[i + 1], points[i + 2]));
    vt.points = {TfToken("vertex"), VtValue(vtPoints)};
    VtVec2fArray vtUv;
    for (size_t i = 0; i < uv.size(); i += 2) vtUv.push_back(GfVec2f(uv[i], uv[i + 1]));
    auto data = [&](char const* role) {
        prism::usd::UsdPrimvarData result{TfToken("vertex"), VtValue(vtUv)};
        result.role = TfToken(role);
        return result;
    };
    vt.uvs = data("TextureCoordinate");
    vt.primvars.push_back({TfToken("st1"), data("TextureCoordinate")});
    vt.primvars.push_back({TfToken("st2"), data("textureCoordinate")});
    vt.primvars.push_back({TfToken("st3"), data("Vector")});
    vt.primvars.push_back({TfToken("uv2"), data("")});
    Expect(prism::usd::View(vt.primvars[0].second).role == Role::TextureCoordinate, "USD's TextureCoordinate role");
    Expect(prism::usd::View(vt.primvars[1].second).role == Role::TextureCoordinate, "Hydra's textureCoordinate role");
    Expect(prism::usd::View(vt.primvars[2].second).role == Role::Other, "another role");
    Expect(prism::usd::View(vt.primvars[3].second).role == Role::Unauthored, "no role");
    const auto converted = prism::usd::ConvertMesh(vt, {});
    Expect(bool(converted.mesh), "the Vt quad converts");
    if (converted.mesh) {
        auto sets = Sets(*converted.mesh);
        Expect(sets["st1"] == 1 && sets["st2"] == 2 && sets["st3"] == -1, "Vt roles tag sets 1 and 2, not a vector");
        Expect(sets["uv2"] == -1, "uv2 names set 2 after st2: not a set");
    }

    if (failures) return 1;
    std::cout << "texture coordinate sets tagged\n";
    return 0;
}
