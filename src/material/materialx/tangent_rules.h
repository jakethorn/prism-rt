#pragma once

// Whether a material can read the surface's tangent frame (the mesh's
// per-vertex dP/du and handedness, which reach MDL as state::texture_tangent_u/v).
// prism:geometry:sharedTangents auto merges a mesh's corners only when every material
// bound to it is free of the frame, so a merge can only move noise, never the
// converged image.
//
// The answer comes from the material's graph (node types, authored values and
// connections), which exists before anything compiles: meshes convert while
// materials compile, so a compiled-code property such as
// the render-state usage would arrive too late (or make them wait). The check
// is a whitelist: a node type that is not listed, or an input that may select
// an anisotropic or tangent-space lookup, means "depends".
//
//  - Node types: MaterialX standard-library nodes that compute from their
//    inputs, texcoord, position or a sampled image only; the three stock
//    surface shaders (standard_surface, OpenPBR, glTF PBR) and UsdPreviewSurface.
//    Not listed (so "depends"): normalmap, bump, heighttonormal, tangent,
//    bitangent, volume nodes, and any BSDF graph node not listed (the listed ones
//    count only with an isotropic roughness: a vector2 roughness that is connected
//    or has unequal components is anisotropic), unknown definitions.
//  - Inputs: anything connected to or authored on `tangent`/`geometry_tangent`,
//    a connected normal input (a tangent-space normal map arrives there), and
//    an anisotropy input (specular, coat, glTF) that is connected or not zero.
//    Volume phase anisotropies (scatter g) do not use the frame.
//
// Two front ends of this check read the same rules: a captured USD network
// (tangent_frame.h, for the Hydra delegate and the material service) and a
// MaterialX document (FreeDocument, for materials made from a document). This
// file uses the standard library and MaterialX only, so the core can include it.

#include <MaterialXCore/Document.h>

#include <string>
#include <string_view>
#include <vector>

namespace prism::materialx::tangent {

// An authored input value as far as the rules look at it.
struct Value {
    enum class Kind { None, Scalar, Vec2, Other } kind = Kind::None;
    double x = 0.0, y = 0.0;
};

struct Input {
    std::string name;
    bool connected = false;
    Value value;  // authored value (None: not authored)
};

struct Node {
    std::string type;  // the node definition's name, e.g. ND_image_color3
    std::vector<Input> inputs;
};

namespace detail {

inline bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// MaterialX stdlib node families (the definition name is "ND_<family>_<type>").
inline bool AllowedFamily(std::string_view type)
{
    static constexpr std::string_view families[] = {
        // math
        "add", "subtract", "multiply", "divide", "modulo", "absval", "sign", "floor", "ceil", "round", "power",
        "safepower", "sin", "cos", "tan", "asin", "acos", "atan2", "sqrt", "ln", "exp", "clamp", "min", "max",
        "normalize", "magnitude", "dotproduct", "crossproduct", "distance", "invert", "remap", "smoothstep",
        "mix", "transformpoint", "transformvector", "transformnormal", "transformmatrix", "length",
        // conversion and channels
        "convert", "combine2", "combine3", "combine4", "separate2", "separate3", "separate4", "extract",
        "swizzle", "constant", "dot", "luminance", "premult", "unpremult",
        // logic
        "ifgreater", "ifgreatereq", "ifequal", "switch", "and", "or", "xor", "not",
        // colour
        "rgbtohsv", "hsvtorgb", "contrast", "range", "saturate", "colorcorrect", "hsvadjust", "burn", "dodge",
        "screen", "overlay", "disjointover", "in", "out", "over", "plus", "minus", "difference", "mask", "matte",
        // procedural 2d/3d
        "noise2d", "noise3d", "fractal3d", "cellnoise2d", "cellnoise3d", "worleynoise2d", "worleynoise3d",
        "unifiednoise2d", "unifiednoise3d", "ramplr", "ramptb", "ramp4", "splitlr", "splittb", "checkerboard",
        "circle", "line", "tiledcircles", "tiledcloverleafs", "tiledbrick", "tiledshape", "bloat", "grid",
        // texture
        "image", "tiledimage", "triplanarprojection", "place2d", "rotate2d", "rotate3d",
        // geometry that is not the tangent frame
        "texcoord", "position", "normal", "geomcolor", "geompropvalue", "viewdirection", "time", "frame"};
    for (std::string_view family : families) {
        if (StartsWith(type, "ND_") && StartsWith(type.substr(3), family) && type.size() > 3 + family.size() &&
            type[3 + family.size()] == '_')
            return true;
    }
    return false;
}

inline bool AllowedType(std::string_view type)
{
    static constexpr std::string_view exact[] = {
        "ND_standard_surface_surfaceshader", "ND_open_pbr_surface_surfaceshader", "ND_gltf_pbr_surfaceshader",
        "ND_UsdPreviewSurface_surfaceshader", "UsdPreviewSurface", "UsdUVTexture", "UsdTransform2d",
        "ND_surfacematerial", "ND_displacement_float", "ND_displacement_vector3", "ND_UsdUVTexture_23",
        "ND_UsdTransform2d",
        // Explicit BSDF graphs: only with an isotropic roughness (see IsBsdf below).
        "ND_surface", "ND_oren_nayar_diffuse_bsdf", "ND_burley_diffuse_bsdf", "ND_translucent_bsdf",
        "ND_dielectric_bsdf", "ND_conductor_bsdf", "ND_generalized_schlick_bsdf", "ND_sheen_bsdf",
        "ND_layer_bsdf", "ND_mix_bsdf", "ND_add_bsdf", "ND_uniform_edf", "ND_generalized_schlick_edf"};
    for (std::string_view name : exact)
        if (type == name) return true;
    return StartsWith(type, "UsdPrimvarReader_") || StartsWith(type, "ND_UsdPrimvarReader_") ||
        AllowedFamily(type);
}

// Phase-function anisotropies of volumes (the scattering g): not the frame.
inline bool IsVolumeAnisotropy(std::string_view name)
{
    return StartsWith(name, "transmission_scatter") || StartsWith(name, "subsurface");
}

inline bool IsAnisotropyName(std::string_view name)
{
    return name.find("anisotropy") != std::string_view::npos && !IsVolumeAnisotropy(name);
}

inline bool IsFrameName(std::string_view name)
{
    return name == "tangent" || name == "geometry_tangent" || name == "bitangent";
}

inline bool IsBsdf(std::string_view type)
{
    return type.find("_bsdf") != std::string_view::npos;
}

inline bool IsNormalName(std::string_view name)
{
    return name.find("normal") != std::string_view::npos;
}

// A constant zero scalar; anything else, including values this does not know, is not.
inline bool IsZero(Value const& value)
{
    return value.kind == Value::Kind::Scalar && value.x == 0.0;
}

// A BSDF node's authored roughness: a scalar, or a vector2 with equal components.
inline bool IsIsotropicRoughness(Value const& value)
{
    return value.kind == Value::Kind::Scalar || (value.kind == Value::Kind::Vec2 && value.x == value.y);
}

} // namespace detail

// True when no material path of `nodes` can read the tangent frame; `why`
// (optional) names the first thing that may.
inline bool Free(std::vector<Node> const& nodes, std::string* why = nullptr)
{
    using namespace detail;
    auto fail = [&](std::string const& reason) {
        if (why) *why = reason;
        return false;
    };
    if (nodes.empty()) return fail("empty network");
    for (Node const& node : nodes) {
        if (!AllowedType(node.type)) return fail("node " + node.type);
        for (Input const& input : node.inputs) {
            const std::string& name = input.name;
            if (input.connected) {
                if (IsFrameName(name)) return fail(node.type + " connected " + name);
                if (IsAnisotropyName(name)) return fail(node.type + " connected " + name);
                if (IsNormalName(name)) return fail(node.type + " connected " + name);
                if (IsBsdf(node.type) && name == "roughness") return fail(node.type + " connected " + name);
            }
            if (input.value.kind == Value::Kind::None) continue;
            if (IsFrameName(name)) return fail(node.type + " authored " + name);
            // A BSDF node's roughness is a vector2 whose components may differ (anisotropic).
            if (IsBsdf(node.type) && name == "roughness" && !IsIsotropicRoughness(input.value))
                return fail(node.type + " authored anisotropic " + name);
            if (IsAnisotropyName(name) && !IsZero(input.value)) return fail(node.type + " authored " + name);
        }
    }
    return true;
}

// The same check on a MaterialX document (its nodes and the nodes of its
// nodegraphs, not the library definitions): materials made from a document
// (the SDK's MaterialDesc, --material). The document should have the standard
// library imported, as DocumentLoader's result has, so that node definitions
// resolve; a node without a definition depends.
inline bool FreeDocument(MaterialX::Document const& doc, std::string* why = nullptr)
{
    std::vector<Node> nodes;
    auto add = [&](MaterialX::NodePtr const& node) {
        Node out;
        MaterialX::NodeDefPtr const definition = node->getNodeDef();
        out.type = definition ? definition->getName() : "node:" + node->getCategory();
        // A pruned copy of a library graph (DocumentLoader::kPrunedFromAttribute)
        // only drops lobes of the definition it names, and keeps its inputs:
        // it reads the frame where that definition does.
        if (definition) {
            const std::string& prunedFrom = definition->getAttribute("prism_prunedfrom");
            if (!prunedFrom.empty()) out.type = prunedFrom;
        }
        for (MaterialX::InputPtr const& input : node->getInputs()) {
            Input item;
            item.name = input->getName();
            item.connected = input->hasNodeName() || input->hasNodeGraphString() || input->hasInterfaceName() ||
                input->hasOutputString();
            if (MaterialX::ValuePtr const value = input->getValue()) {
                if (value->isA<float>()) item.value = {Value::Kind::Scalar, double(value->asA<float>()), 0.0};
                else if (value->isA<int>()) item.value = {Value::Kind::Scalar, double(value->asA<int>()), 0.0};
                else if (value->isA<MaterialX::Vector2>()) {
                    MaterialX::Vector2 const v = value->asA<MaterialX::Vector2>();
                    item.value = {Value::Kind::Vec2, double(v[0]), double(v[1])};
                } else item.value.kind = Value::Kind::Other;
            }
            out.inputs.push_back(std::move(item));
        }
        nodes.push_back(std::move(out));
    };
    for (MaterialX::NodePtr const& node : doc.getNodes()) add(node);
    for (MaterialX::NodeGraphPtr const& graph : doc.getNodeGraphs()) {
        if (graph->getNodeDef()) continue;  // a definition's implementation (the library's)
        for (MaterialX::NodePtr const& node : graph->getNodes()) add(node);
    }
    return Free(nodes, why);
}

} // namespace prism::materialx::tangent
