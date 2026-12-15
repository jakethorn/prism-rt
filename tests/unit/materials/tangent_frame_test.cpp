// prism:geometry:sharedTangents auto: which material networks are free of the tangent
// frame (src/material/materialx/tangent_frame.h), and the built-in materials.

#include "material/builtin_materials.h"
#include "material/materialx/tangent_frame.h"

#include <pxr/base/gf/vec3f.h>
#include <pxr/imaging/hd/material.h>
#include <pxr/imaging/hd/materialNetwork2Interface.h>

#include <MaterialXFormat/Util.h>
#include <MaterialXFormat/XmlIo.h>

#include <cstdlib>
#include <iostream>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

int failures = 0;
void Expect(bool ok, char const* what)
{
    if (!ok) { ++failures; std::cerr << "FAILED: " << what << "\n"; }
}

const SdfPath kRoot("/Looks/M");

// A network with a surface shader of `surface`, optionally fed by one more node.
struct Builder {
    HdMaterialNetwork2 network;
    SdfPath surface = kRoot.AppendChild(TfToken("surface"));
    explicit Builder(char const* surfaceType)
    {
        auto& shader = network.nodes[surface];
        shader.nodeTypeId = TfToken(surfaceType);
        shader.parameters[TfToken("base_weight")] = VtValue(1.0f);
        network.terminals[TfToken("surface")] = HdMaterialConnection2{surface, TfToken("out")};
    }
    Builder& param(char const* name, VtValue value)
    {
        network.nodes[surface].parameters[TfToken(name)] = std::move(value);
        return *this;
    }
    // A node feeding `input` of the surface.
    Builder& feed(char const* input, char const* nodeType)
    {
        const SdfPath path = kRoot.AppendChild(TfToken(std::string("n_") + input));
        network.nodes[path].nodeTypeId = TfToken(nodeType);
        network.nodes[surface].inputConnections[TfToken(input)].push_back({path, TfToken("out")});
        return *this;
    }
    bool free(std::string* why = nullptr)
    {
        HdMaterialNetwork2Interface net(kRoot, &network);
        return prism::materialx::TangentFrameFree(prism::materialx::CaptureMaterialGraph(net, TfToken("mtlx"), kRoot), why);
    }
};

} // namespace

int run();
int main()
{
    try {
        return run();
    } catch (std::exception const& error) {
        std::cerr << "FAILED: exception: " << error.what() << '\n';
        return 1;
    }
}

int run()
{
    const char* kStd = "ND_standard_surface_surfaceshader";
    const char* kOpen = "ND_open_pbr_surface_surfaceshader";
    std::string why;

    Expect(Builder(kStd).free(), "plain standard_surface is free");
    Expect(Builder(kOpen).feed("base_color", "ND_image_color3").free(), "OpenPBR with an image texture is free");
    Expect(Builder(kStd).feed("base_color", "ND_multiply_color3").free(), "math nodes are free");
    Expect(Builder("ND_gltf_pbr_surfaceshader").feed("base_color", "ND_image_color3").free(), "glTF PBR with a texture is free");
    Expect(Builder("UsdPreviewSurface").feed("diffuseColor", "UsdUVTexture").free(), "UsdPreviewSurface with a texture is free");

    // Normal maps and anything feeding a normal input read the frame.
    Expect(!Builder(kStd).feed("normal", "ND_normalmap").free(&why) && why.find("normal") != std::string::npos,
           "a normal map is not free");
    Expect(!Builder(kOpen).feed("geometry_normal", "ND_image_vector3").free(), "a connected normal input is not free");
    Expect(!Builder("UsdPreviewSurface").feed("normal", "UsdUVTexture").free(), "UsdPreviewSurface normal map is not free");
    Expect(!Builder(kStd).feed("base_color", "ND_bump_vector3").free(), "bump is not free");
    Expect(!Builder(kStd).feed("base_color", "ND_tangent_vector3").free(), "the tangent node is not free");
    Expect(!Builder(kStd).feed("base_color", "ND_bitangent_vector3").free(), "the bitangent node is not free");
    Expect(!Builder(kStd).feed("base_color", "ND_heighttonormal_vector3").free(), "heighttonormal is not free");
    Expect(!Builder(kStd).feed("tangent", "ND_image_vector3").free(), "a connected tangent input is not free");

    // Anisotropy.
    Expect(!Builder(kStd).param("specular_anisotropy", VtValue(0.5f)).free(&why), "authored anisotropy is not free");
    Expect(Builder(kStd).param("specular_anisotropy", VtValue(0.0f)).free(), "zero anisotropy is free");
    Expect(!Builder(kStd).feed("specular_anisotropy", "ND_image_float").free(), "connected anisotropy is not free");
    Expect(!Builder(kOpen).param("specular_roughness_anisotropy", VtValue(0.3f)).free(), "OpenPBR anisotropy is not free");
    Expect(!Builder("ND_gltf_pbr_surfaceshader").param("anisotropy_strength", VtValue(1.0f)).free(), "glTF anisotropy is not free");
    Expect(!Builder(kStd).param("tangent", VtValue(GfVec3f(1.f, 0.f, 0.f))).free(), "an authored tangent input is not free");
    Expect(Builder(kStd).param("transmission_scatter_anisotropy", VtValue(0.5f)).free(), "volume phase anisotropy is free");

    // Unknown or failed.
    Expect(!Builder("ND_something_unknown_surfaceshader").free(), "an unknown node is not free");
    Expect(!Builder(kStd).feed("base_color", "ND_anisotropic_vdf").free(), "volume nodes are not free");
    {
        // An explicit BSDF graph: isotropic roughness is free, anisotropic or connected roughness is not.
        auto bsdf = [&](VtValue roughness, bool connectRoughness) {
            Builder b("ND_surface");
            const SdfPath node = kRoot.AppendChild(TfToken("bsdf"));
            b.network.nodes[node].nodeTypeId = TfToken("ND_conductor_bsdf");
            if (connectRoughness) {
                const SdfPath map = kRoot.AppendChild(TfToken("map"));
                b.network.nodes[map].nodeTypeId = TfToken("ND_image_vector2");
                b.network.nodes[node].inputConnections[TfToken("roughness")].push_back({map, TfToken("out")});
            } else if (!roughness.IsEmpty()) {
                b.network.nodes[node].parameters[TfToken("roughness")] = roughness;
            }
            b.network.nodes[b.surface].inputConnections[TfToken("bsdf")].push_back({node, TfToken("out")});
            return b.free();
        };
        Expect(bsdf(VtValue(), false), "a BSDF with default roughness is free");
        Expect(bsdf(VtValue(GfVec2f(0.3f, 0.3f)), false), "equal roughness components are free");
        Expect(!bsdf(VtValue(GfVec2f(0.1f, 0.5f)), false), "unequal roughness components are not free");
        Expect(!bsdf(VtValue(), true), "a connected BSDF roughness is not free");
    }
    {
        HdMaterialNetwork2 empty;
        HdMaterialNetwork2Interface net(kRoot, &empty);
        Expect(!prism::materialx::TangentFrameFree(prism::materialx::CaptureMaterialGraph(net, TfToken("mtlx"), kRoot)),
               "an empty network is not free");
    }

    // The same rules on a MaterialX document (materials made from a document: --material, the SDK).
    if (const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH")) {
        namespace mx = MaterialX;
        mx::DocumentPtr library = mx::createDocument();
        mx::loadLibraries({"stdlib", "pbrlib", "bxdf"}, mx::FileSearchPath(libraries), library);
        auto make = [&](bool normalMap, float anisotropy) {
            mx::DocumentPtr doc = mx::createDocument();
            doc->importLibrary(library);
            mx::NodePtr surface = doc->addNode("standard_surface", "surface", "surfaceshader");
            mx::NodePtr image = doc->addNode("image", "image", "color3");
            surface->addInput("base_color", "color3")->setNodeName("image");
            if (normalMap) {
                doc->addNode("normalmap", "map", "vector3");
                surface->addInput("normal", "vector3")->setNodeName("map");
            }
            if (anisotropy != 0.0f) surface->addInput("specular_anisotropy", "float")->setValue(anisotropy);
            doc->addNode("surfacematerial", "mat1", "material")->addInput("surfaceshader", "surfaceshader")->setNodeName("surface");
            return doc;
        };
        Expect(prism::materialx::tangent::FreeDocument(*make(false, 0.0f)), "a document with an image texture is free");
        Expect(!prism::materialx::tangent::FreeDocument(*make(true, 0.0f)), "a document with a normal map is not free");
        Expect(!prism::materialx::tangent::FreeDocument(*make(false, 0.5f)), "a document with anisotropy is not free");
        Expect(!prism::materialx::tangent::FreeDocument(*mx::createDocument()), "an empty document is not free");
    }

    // The built-ins never read the frame; the base class says unknown.
    ErrorMaterial error;
    Expect(error.tangentIndependent(), "ErrorMaterial is free");

    if (failures) return 1;
    std::cout << "tangent frame ok\n";
    return 0;
}
