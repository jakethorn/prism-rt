// Energy repairs: tinted EON compensation, dielectrics over a black base,
// and the clear base albedo DocumentLoader::baseAlbedo reports.
#include "repairs.h"

namespace materialx_repairs {

namespace {

bool IsCompensatedOrenNayar(const MaterialX::NodePtr& node)
{
    return node->getCategory() == "oren_nayar_diffuse_bsdf" && IsTrueConstant(node->getInput("energy_compensation"));
}

void UseCompensatedOrenNayar(const MaterialX::NodePtr& node)
{
    EnsureHelperBsdf(node->getDocument(), kOrenNayarCompensated);
    node->removeInput("energy_compensation");
    node->setCategory(kOrenNayarCompensated);
    node->setNodeDefString("ND_" + kOrenNayarCompensated);
}

} // namespace

// EON energy compensation (oren_nayar_diffuse_bsdf's energy_compensation)
// with its multiple-scattering lobe tinted by the albedo, as MaterialX's GLSL
// and OpenPBR define it; MaterialX's MDL library leaves that lobe white, so
// rough coloured diffuse surfaces rendered too bright (by up to 4x in a
// low-albedo channel at roughness 1). Compensated nodes become
// prism_oren_nayar_diffuse_bsdf (EnsureHelperBsdf): the document's own
// (top level or in authored graphs), and those in the genmdl graph of a node
// the document uses (open_pbr_surface's base, LamaDiffuse), through a private
// copy of that graph (ClonePrivateGraph). Runs after the other graph repairs,
// so it rewrites the graph they chose.
void CompensateOrenNayarEnergy(const MaterialX::DocumentPtr& doc)
{
    std::vector<MaterialX::NodePtr> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node) continue;
        // Nodes in implementation graphs (private copies) belong to the node
        // that uses the graph.
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        nodes.push_back(node);
    }
    for (auto const& node : nodes) {
        if (IsCompensatedOrenNayar(node)) {
            UseCompensatedOrenNayar(node);
            if (VerboseMdl()) std::cout << "[MaterialX] tinted EON compensation: " << node->getNamePath() << "\n";
            continue;
        }
        // libbsdf adds the compensation lobe only to a rough lobe: an
        // open_pbr_surface with a constant zero base_diffuse_roughness (the
        // default) renders the same with the library's graph, and keeps it.
        if (LibraryCategory(node->getCategory()) == "open_pbr_surface" &&
            IsZero(ConstantOrDefault(node, "base_diffuse_roughness")))
            continue;
        auto implementation = node->getImplementation("genmdl");
        auto graph = implementation ? implementation->asA<MaterialX::NodeGraph>() : nullptr;
        if (!graph) continue;
        const auto inner = graph->getNodes();
        if (std::none_of(inner.begin(), inner.end(), IsCompensatedOrenNayar)) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        int count = 0;
        for (auto const& lobe : clone.graph->getNodes())
            if (IsCompensatedOrenNayar(lobe)) {
                UseCompensatedOrenNayar(lobe);
                ++count;
            }
        const std::string name = node->getNamePath();
        PublishPrivateGraph(node, clone);
        if (VerboseMdl())
            std::cout << "[MaterialX] tinted EON compensation: " << name << " as " << node->getCategory() << " ("
                      << count << " lobe)\n";
    }
}

// A dielectric layered over a base that reflects nothing. MDL chooses between
// a Fresnel layer and its base by the Fresnel weight alone (libbsdf), whatever
// the base reflects: over a black base about 96% of the samples at normal
// incidence go to the base and are absorbed, and the BSDF's density claims the
// base's directions against light sampling (measured: 0.038 of the samples
// scatter, with weight 1; the bare lobe scatters all of them with weight
// 0.04). Where the base is black by constants (no base weight or a black base
// colour; no transmission, subsurface or sheen; not thin-walled), the
// surface's dielectric layer is replaced by its reflection lobe in a private
// copy of the graph. A base that is merely dark, or textured, keeps the layer.
void DropBlackBases(const MaterialX::DocumentPtr& doc)
{
    struct Model {
        const char* category;
        const char* layer;
        const char* weight;
        const char* color;
        std::vector<const char*> zero;
        const char* thinWalled;
    };
    static const Model models[] = {
        {"standard_surface", "specular_layer", "base", "base_color", {"transmission", "subsurface", "sheen"},
         "thin_walled"},
        {"open_pbr_surface", "dielectric_base", "base_weight", "base_color",
         {"transmission_weight", "subsurface_weight"}, "geometry_thin_walled"},
    };
    std::vector<std::pair<MaterialX::NodePtr, const Model*>> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node) continue;
        for (auto const& model : models) {
            if (LibraryCategory(node->getCategory()) != model.category) continue;
            bool black = IsZero(ConstantOrDefault(node, model.weight)) || IsBlack(ConstantOrDefault(node, model.color));
            for (const char* input : model.zero) black = black && IsZero(ConstantOrDefault(node, input));
            if (black && ConstantOrDefault(node, model.thinWalled) == "false") nodes.emplace_back(node, &model);
        }
    }
    for (auto& [node, model] : nodes) {
        const std::string name = node->getName();
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        auto layer = clone.graph->getNode(model->layer);
        auto top = layer && layer->getCategory() == "layer" ? Producer(layer, "top") : nullptr;
        if (top) RedirectConsumers(layer->getDownstreamPorts(), top);
        FinishPrivateGraph(node, clone, bool(top));
        if (top && VerboseMdl())
            std::cout << "[MaterialX] " << name << ": black base, the dielectric is its reflection lobe alone\n";
    }
}

// The diffuse albedo a material's surface clearly has: a constant base
// colour times its weight, on a surface without metal, transmission,
// subsurface, coat or cutout (whose reflection is then at least that colour
// less its specular reflection). Empty when the surface is anything else or
// the albedo is under 0.05.
std::optional<std::array<float, 3>> ClearBaseAlbedo(const MaterialX::NodePtr& material)
{
    auto input = material->getInput("surfaceshader");
    auto surface = input ? input->getConnectedNode() : nullptr;
    if (!surface) return std::nullopt;
    auto value = [&](const char* name) { return ConstantOrDefault(surface, name); };
    auto zero = [&](std::initializer_list<const char*> names) {
        for (const char* name : names)
            if (!IsZero(value(name))) return false;
        return true;
    };
    std::string color, weight = "1";
    const std::string& category = surface->getCategory();
    if (category == "open_pbr_surface") {
        if (!zero({"base_metalness", "transmission_weight", "subsurface_weight", "coat_weight", "fuzz_weight"}) ||
            !IsOne(value("geometry_opacity")))
            return std::nullopt;
        color = value("base_color");
        weight = value("base_weight");
    } else if (category == "standard_surface") {
        if (!zero({"metalness", "transmission", "subsurface", "coat", "sheen"}) || !IsWhite(value("opacity")))
            return std::nullopt;
        color = value("base_color");
        weight = value("base");
    } else if (category == "gltf_pbr") {
        if (!zero({"metallic", "transmission", "clearcoat"}) || !IsBlack(value("sheen_color")) || !IsOne(value("alpha")))
            return std::nullopt;
        color = value("base_color");
    } else if (category == "UsdPreviewSurface") {
        if (!zero({"metallic", "useSpecularWorkflow", "clearcoat"}) || !IsOne(value("opacity"))) return std::nullopt;
        color = value("diffuseColor");
    } else {
        return std::nullopt;
    }
    try {
        const auto c = MaterialX::fromValueString<MaterialX::Color3>(color);
        const float w = std::stof(weight);
        std::array<float, 3> albedo{c[0] * w, c[1] * w, c[2] * w};
        if (std::max({albedo[0], albedo[1], albedo[2]}) < 0.05f) return std::nullopt;
        return albedo;
    } catch (...) {
        return std::nullopt;
    }
}
} // namespace materialx_repairs
