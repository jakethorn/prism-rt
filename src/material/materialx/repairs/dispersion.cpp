// Dispersion: gltf_pbr (KHR_materials_dispersion) and open_pbr_surface
// (transmission_dispersion_scale, transmission_dispersion_abbe_number) declare
// an IOR that varies with the wavelength, which MaterialX 1.39.5's graphs
// ignore (MDL has a single IOR per material). The renderer is RGB and picks a
// wavelength per path (shaders/integrator/dispersion.h); a dispersive node's
// private graph reads it as scene data and refracts with that wavelength's
// IOR. Cauchy's n(l) = A + B / l^2 through n_d = ior at 587.6 nm with the
// node's Abbe number V = (n_d - 1) / (n_F - n_C) (F 486.1 nm, C 656.3 nm):
//     n(l) = ior + (ior - 1) * (1 / l^2 - 1 / l_d^2) / (V * (1 / l_F^2 - 1 / l_C^2)).
// glTF defines V = 20 / dispersion, OpenPBR V = abbe_number / scale. The
// lookup's default, l_d, gives ior: a render that answers no wavelength sees
// the node's own IOR. An IOR of 1 does not disperse (n stays 1).
//
// Only refracting nodes change: transmissive (transmission not the constant
// 0), not thin-walled (a thin wall transmits without refraction), with a
// positive (or connected) dispersion. Runs after the other graph repairs, so
// it rewrites the graph they chose (coupled reflection and transmission
// included): every consumer of the IOR in it takes n(l).
#include "repairs.h"
#include "material/program/dispersion.h"

namespace materialx_repairs {

namespace {

constexpr float kLambdaD = 0.5876f, kLambdaF = 0.4861f, kLambdaC = 0.6563f;

struct DispersiveModel {
    const char* category;      // the library category
    const char* transmission;  // the transmission weight
    const char* ior;           // the interface input of the IOR
    const char* thinWalled;    // a constant true input: thin-walled
    // The inverse Abbe number's inputs: numerator / denominator (glTF:
    // dispersion / 20, the denominator a constant).
    const char* numerator;
    const char* denominator;
    float constantDenominator;
};

constexpr DispersiveModel kModels[] = {
    {"gltf_pbr", "transmission", "ior", nullptr, "dispersion", nullptr, 20.0f},
    {"open_pbr_surface", "transmission_weight", "specular_ior", "geometry_thin_walled",
     "transmission_dispersion_scale", "transmission_dispersion_abbe_number", 0.0f},
};

// Not the constant zero (bound inputs count as non-zero).
bool MaybeNonZero(const MaterialX::NodePtr& node, const char* name)
{
    if (auto input = node->getInput(name); input && IsBound(input)) return true;
    return !IsZero(ConstantOrDefault(node, name)) && !ConstantOrDefault(node, name).empty();
}

bool Refracts(const MaterialX::NodePtr& node, const DispersiveModel& model)
{
    if (!MaybeNonZero(node, model.transmission)) return false;
    if (model.thinWalled && IsTrueConstant(node->getInput(model.thinWalled))) return false;
    // gltf_pbr: without KHR_materials_volume (a constant zero thickness) the
    // surface is a thin wall (gltf-pbr-thin-walled).
    if (std::string_view(model.category) == "gltf_pbr") {
        auto thickness = node->getInput("thickness");
        if (!(thickness && IsBound(thickness)) && IsZero(ConstantOrDefault(node, "thickness"))) return false;
    }
    return true;
}

bool Disperses(const MaterialX::NodePtr& node, const DispersiveModel& model)
{
    if (!Refracts(node, model)) return false;
    // A constant non-positive dispersion or Abbe number: none.
    auto positive = [&](const char* name) {
        auto input = node->getInput(name);
        return (input && IsBound(input)) || IsPositive(ConstantOrDefault(node, name));
    };
    return positive(model.numerator) && (!model.denominator || positive(model.denominator));
}

// n(l) in `graph` from its interface inputs; returns the node of the result.
MaterialX::NodePtr AddDispersiveIor(const MaterialX::NodeGraphPtr& graph, const DispersiveModel& model)
{
    auto node = [&](const char* category, const char* name) {
        return graph->addNode(category, graph->createValidChildName(name), "float");
    };
    auto wavelength = node("geompropvalue", "dispersion_wavelength");
    wavelength->setInputValue("geomprop", std::string(prism::kDispersionWavelengthName));
    wavelength->setInputValue("default", kLambdaD);
    auto squared = node("multiply", "dispersion_wavelength2");
    squared->addInput("in1", "float")->setNodeName(wavelength->getName());
    squared->addInput("in2", "float")->setNodeName(wavelength->getName());
    auto inverse = node("divide", "dispersion_inverse2");
    inverse->setInputValue("in1", 1.0f);
    inverse->addInput("in2", "float")->setNodeName(squared->getName());
    // (1 / l^2 - 1 / l_d^2) / (1 / l_F^2 - 1 / l_C^2)
    auto offset = node("subtract", "dispersion_offset");
    offset->addInput("in1", "float")->setNodeName(inverse->getName());
    offset->setInputValue("in2", 1.0f / (kLambdaD * kLambdaD));
    auto relative = node("multiply", "dispersion_relative");
    relative->addInput("in1", "float")->setNodeName(offset->getName());
    relative->setInputValue("in2", 1.0f / (1.0f / (kLambdaF * kLambdaF) - 1.0f / (kLambdaC * kLambdaC)));
    // 1 / V
    auto inverseAbbe = node("divide", "dispersion_inverse_abbe");
    inverseAbbe->addInput("in1", "float")->setInterfaceName(model.numerator);
    if (model.denominator) {
        auto denominator = node("max", "dispersion_abbe");
        denominator->addInput("in1", "float")->setInterfaceName(model.denominator);
        denominator->setInputValue("in2", 1e-3f);
        inverseAbbe->addInput("in2", "float")->setNodeName(denominator->getName());
    } else {
        inverseAbbe->setInputValue("in2", model.constantDenominator);
    }
    auto excess = node("subtract", "dispersion_ior_excess");
    excess->addInput("in1", "float")->setInterfaceName(model.ior);
    excess->setInputValue("in2", 1.0f);
    auto strength = node("multiply", "dispersion_strength");
    strength->addInput("in1", "float")->setNodeName(excess->getName());
    strength->addInput("in2", "float")->setNodeName(inverseAbbe->getName());
    auto delta = node("multiply", "dispersion_delta");
    delta->addInput("in1", "float")->setNodeName(strength->getName());
    delta->addInput("in2", "float")->setNodeName(relative->getName());
    auto ior = node("add", "dispersion_ior");
    ior->addInput("in1", "float")->setInterfaceName(model.ior);
    ior->addInput("in2", "float")->setNodeName(delta->getName());
    return ior;
}

} // namespace

void DisperseIor(const MaterialX::DocumentPtr& doc)
{
    std::vector<std::pair<MaterialX::NodePtr, const DispersiveModel*>> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node) continue;
        // Nodes of implementation graphs (private copies) belong to the node
        // that uses the graph.
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        const std::string category = LibraryCategory(node->getCategory());
        for (auto const& model : kModels)
            if (category == model.category && Disperses(node, model)) nodes.emplace_back(node, &model);
    }
    for (auto const& [node, model] : nodes) {
        const std::string name = node->getNamePath();
        // MaterialX 1.39.5's modules refract with the IOR the base carries
        // (preserve_volume_ior keeps it under a coat), which comes from the
        // model's IOR input.
        const std::vector<std::string> interfaces = {model->ior};
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) {
            std::cerr << "[MaterialX] WARNING: no graph for " << name << "; its dispersion is ignored\n";
            continue;
        }
        std::vector<MaterialX::InputPtr> consumers;
        for (auto const& added : clone.graph->getNodes())
            for (auto const& input : added->getInputs())
                if (std::find(interfaces.begin(), interfaces.end(), input->getInterfaceName()) != interfaces.end())
                    consumers.push_back(input);
        if (consumers.empty()) {
            DiscardPrivateGraph(node, clone);
            std::cerr << "[MaterialX] WARNING: " << name << "'s graph reads no IOR; its dispersion is ignored\n";
            continue;
        }
        auto ior = AddDispersiveIor(clone.graph, *model);
        for (auto const& input : consumers) {
            input->removeAttribute(MaterialX::PortElement::INTERFACE_NAME_ATTRIBUTE);
            input->setNodeName(ior->getName());
        }
        FinishPrivateGraph(node, clone, true);
        if (VerboseMdl())
            std::cout << "[MaterialX] " << name << ": the IOR disperses (" << consumers.size() << " consumers)\n";
    }
}

} // namespace materialx_repairs
