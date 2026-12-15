// Units of OpenPBR's lengths (auto media units, material/materialx/media_units.h).
#include "repairs.h"

namespace materialx_repairs {

namespace {

// OpenPBR's unit of lengths without unit metadata.
constexpr const char* kOpenPbrLengthUnit = "centimeter";
constexpr const char* kDistance = "distance";

// The definition's default of `input` of open_pbr_surface (empty if unknown).
std::string OpenPbrDefault(const MaterialX::DocumentPtr& library, const std::string& input)
{
    if (!library) return {};
    for (const auto& nodedef : library->getMatchingNodeDefs("open_pbr_surface"))
        if (auto declared = nodedef->getActiveInput(input)) return declared->getValueString();
    return {};
}

} // namespace

// OpenPBR states subsurface_radius and transmission_depth in centimetres
// unless metadata names another unit ("lengths are in centimeters by
// default"); MaterialX's open_pbr_surface declares no unit for them and its
// graph passes them to volume coefficients per metre. Tagging them lets
// MaterialX's unit system (auto media units: target metres) convert them:
//  - a value without a unit gets unit="centimeter"; an authored unit is
//    kept; unittype="distance" is added where missing;
//  - MaterialX converts values only, not connections: a connected input
//    (texture, node, graph output or interface) reads multiply(connection,
//    1 [unit]) instead, whose tagged 1 carries the ratio;
//  - an absent subsurface_radius takes its definition's default (1) with the
//    tag, so the default radius is 1 cm as well (an absent transmission_depth
//    is 0: no medium).
// Returns the inputs tagged.
size_t TagOpenPbrLengthUnits(const MaterialX::DocumentPtr& doc, const MaterialX::DocumentPtr& library)
{
    std::vector<MaterialX::NodePtr> surfaces;
    for (const auto& element : doc->traverseTree())
        if (auto node = element->asA<MaterialX::Node>(); node && node->getCategory() == "open_pbr_surface")
            surfaces.push_back(node);
    size_t tagged = 0;
    for (const auto& node : surfaces) {
        for (const std::string name : {"subsurface_radius", "transmission_depth"}) {
            MaterialX::InputPtr input = node->getInput(name);
            if (!input) {
                if (name != "subsurface_radius") continue;
                const std::string fallback = OpenPbrDefault(library, name);
                if (fallback.empty()) continue;
                input = node->addInput(name, "float");
                input->setValueString(fallback);
            }
            const std::string unit = input->hasUnit() ? input->getUnit() : std::string(kOpenPbrLengthUnit);
            if (IsBound(input)) {
                auto graph = node->getParent() ? node->getParent()->asA<MaterialX::GraphElement>() : nullptr;
                if (!graph) continue;
                auto scale = graph->addNode("multiply", graph->createValidChildName(node->getName() + "_" + name + "_unit"),
                                            "float");
                auto in1 = scale->addInput("in1", "float");
                for (const char* attribute : {"nodename", "nodegraph", "output", "interfacename"}) {
                    if (input->hasAttribute(attribute)) in1->setAttribute(attribute, input->getAttribute(attribute));
                    input->removeAttribute(attribute);
                }
                auto in2 = scale->addInput("in2", "float");
                in2->setValue(1.0f);
                in2->setUnitType(kDistance);
                in2->setUnit(unit);
                input->removeAttribute(MaterialX::ValueElement::UNIT_ATTRIBUTE);
                input->removeAttribute(MaterialX::ValueElement::UNITTYPE_ATTRIBUTE);
                input->setNodeName(scale->getName());
            } else {
                input->setUnit(unit);
                if (!input->hasUnitType()) input->setUnitType(kDistance);
            }
            ++tagged;
            if (VerboseMdl())
                std::cout << "[MaterialX] " << node->getNamePath() << "." << name << " in " << unit
                          << (IsBound(input) ? " (connected: scaled by a tagged multiply)\n" : "\n");
        }
    }
    return tagged;
}

} // namespace materialx_repairs
