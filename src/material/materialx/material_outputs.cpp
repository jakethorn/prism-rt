// Material outputs: resolving a declared output in a MaterialX document
// (material_outputs.h).

#include "material_outputs.h"

#include <MaterialXCore/Definition.h>
#include <MaterialXCore/Material.h>
#include <MaterialXCore/Node.h>

namespace prism::materialx {
namespace {

// Where a value comes from: a node or nodegraph output in `scope`, or an
// unconnected value.
struct Connection {
    MaterialX::GraphElementPtr scope;
    std::string nodeName, nodeGraph, output;
    MaterialX::ValuePtr value;
    std::string colorSpace;
};

void Connect(MaterialX::PortElementPtr const& port, Connection const& c)
{
    if (!c.nodeName.empty()) port->setNodeName(c.nodeName);
    if (!c.nodeGraph.empty()) port->setNodeGraphString(c.nodeGraph);
    if (!c.output.empty()) port->setOutputString(c.output);
}

MaterialX::GraphElementPtr ScopeOf(MaterialX::ElementPtr const& element)
{
    // An input's node is in a document or a nodegraph; a nodegraph's own
    // input or output is in the nodegraph's parent scope for connections.
    MaterialX::ElementPtr owner = element->getParent();
    if (!owner) return nullptr;
    if (owner->isA<MaterialX::NodeGraph>() || owner->isA<MaterialX::Document>()) {
        // A nodegraph's interface input connects to nodes beside the nodegraph.
        if (element->isA<MaterialX::Input>() && owner->isA<MaterialX::NodeGraph>())
            return owner->getParent() ? owner->getParent()->asA<MaterialX::GraphElement>() : nullptr;
        return owner->asA<MaterialX::GraphElement>();
    }
    return owner->getParent() ? owner->getParent()->asA<MaterialX::GraphElement>() : nullptr;
}

// What feeds `input` (authored in a document, not a definition).
std::string Resolve(MaterialX::InputPtr input, Connection& c, int depth = 0)
{
    if (depth > 16) return "interface inputs nest too deeply";
    c.scope = ScopeOf(input);
    if (!c.scope) return "the input is not in a node graph";
    if (input->hasInterfaceName()) {
        auto graph = input->getParent() ? input->getParent()->getParent() : nullptr;
        auto nodeGraph = graph ? graph->asA<MaterialX::NodeGraph>() : nullptr;
        auto interface = nodeGraph ? nodeGraph->getInput(input->getInterfaceName()) : nullptr;
        if (!interface) return "its interface input '" + input->getInterfaceName() + "' does not exist";
        return Resolve(interface, c, depth + 1);
    }
    if (input->hasNodeName() || input->hasNodeGraphString()) {
        c.nodeName = input->getNodeName();
        c.nodeGraph = input->getNodeGraphString();
        c.output = input->getOutputString();
        return {};
    }
    if (input->hasValue()) {
        c.value = input->getValue();
        c.colorSpace = input->getActiveColorSpace();
        return {};
    }
    return "it has neither a value nor a connection";
}

} // namespace

unsigned OutputChannels(std::string const& type)
{
    if (type == "float" || type == "integer" || type == "boolean") return 1;
    if (type == "vector2") return 2;
    if (type == "vector3" || type == "color3") return 3;
    return 0;
}

std::string AddOutputElement(MaterialX::DocumentPtr const& doc, std::string const& materialName,
                             std::string const& source, std::string const& elementName, OutputElement& added)
{
    added = {};
    if (!doc) return "no document";
    if (source.empty()) return "the source is empty";
    try {
        Connection c;
        std::string type;
        std::string failure;
        if (source.find('/') != std::string::npos) {
            MaterialX::ElementPtr element = doc->getDescendant(source);
            if (!element) return "'" + source + "' is not an element of the document";
            if (auto output = element->asA<MaterialX::Output>()) {
                auto graph = output->getParent() ? output->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
                if (!graph) return "'" + source + "' is not a nodegraph output";
                type = output->getType();
                c.scope = graph->getParent() ? graph->getParent()->asA<MaterialX::GraphElement>() : nullptr;
                if (!c.scope) return "'" + source + "' is not in a document";
                c.nodeGraph = graph->getName();
                c.output = output->getName();
            } else if (auto input = element->asA<MaterialX::Input>()) {
                type = input->getType();
                failure = Resolve(input, c);
            } else {
                return "'" + source + "' is neither a nodegraph output nor a node input";
            }
        } else {
            MaterialX::NodePtr material = doc->getNode(materialName);
            if (!material) return "the material '" + materialName + "' is not in the document";
            std::vector<MaterialX::NodePtr> shaders = MaterialX::getShaderNodes(material);
            if (shaders.empty()) return "the material has no surface shader";
            MaterialX::NodePtr shader = shaders.front();
            if (MaterialX::InputPtr input = shader->getInput(source)) {
                type = input->getType();
                failure = Resolve(input, c);
            } else {
                MaterialX::NodeDefPtr def = shader->getNodeDef();
                MaterialX::InputPtr declared = def ? def->getActiveInput(source) : nullptr;
                if (!declared)
                    return "the surface shader '" + shader->getCategory() + "' has no input '" + source + "'";
                type = declared->getType();
                c.scope = shader->getParent()->asA<MaterialX::GraphElement>();
                if (!c.scope) return "the surface shader is not in a node graph";
                if (MaterialX::GeomPropDefPtr geomProp = declared->getDefaultGeomProp()) {
                    // A default geometric property (Nworld, UV0, ...): its node.
                    auto node = c.scope->addNode(geomProp->getGeomProp(), c.scope->createValidChildName(elementName + "_geomprop"),
                                                 type);
                    if (geomProp->hasSpace()) node->setInputValue("space", geomProp->getSpace(), "string");
                    if (geomProp->hasIndex()) node->setInputValue("index", geomProp->getIndex());
                    c.nodeName = node->getName();
                } else if (declared->hasValue()) {
                    c.value = declared->getValue();
                    c.colorSpace = declared->getColorSpace();
                } else {
                    failure = "the shader input has no default";
                }
            }
        }
        if (!failure.empty()) return "'" + source + "': " + failure;
        added.type = type;
        added.channels = OutputChannels(type);
        if (!added.channels)
            return "'" + source + "' is a " + type +
                   (type == "color4" || type == "vector4" ? " (not supported yet)" : ", not a value");
        if (c.value) {
            // An unconnected value: a constant node of it.
            auto constant = c.scope->addNode("constant", c.scope->createValidChildName(elementName + "_value"), type);
            auto value = constant->addInput("value", type);
            value->setValueString(c.value->getValueString());
            if (!c.colorSpace.empty() && (type == "color3")) value->setColorSpace(c.colorSpace);
            c = Connection{c.scope, constant->getName(), {}, {}, nullptr, {}};
        }
        if (!c.nodeGraph.empty()) {
            // A nodegraph output: MaterialX generates only outputs connected
            // by node name (a free-floating output's getConnectedNode ignores
            // nodegraph references), so the new elements go into the graph,
            // connected to what feeds its output.
            auto graph = c.scope->getDocument()->getNodeGraph(c.nodeGraph);
            auto graphOutput = graph ? graph->getOutput(c.output.empty() ? "out" : c.output) : nullptr;
            if (!graphOutput && graph && c.output.empty() && graph->getOutputs().size() == 1)
                graphOutput = graph->getOutputs().front();
            if (!graphOutput) return "'" + source + "': the nodegraph output it names does not exist";
            if (!graphOutput->hasNodeName())
                return "'" + source + "': the nodegraph output is not connected to a node";
            c = Connection{graph, graphOutput->getNodeName(), {}, graphOutput->getOutputString(), nullptr, {}};
        }
        std::string outputType = type;
        if (type == "integer" || type == "boolean") {
            // MaterialX's wrapper shows integers / 100 and booleans as red or
            // green: converted to float, the value itself.
            auto convert = c.scope->addNode("convert", c.scope->createValidChildName(elementName + "_float"), "float");
            Connect(convert->addInput("in", type), c);
            c = Connection{c.scope, convert->getName(), {}, {}, nullptr, {}};
            outputType = "float";
        }
        if (c.scope->getChild(elementName)) return "the document already has an element '" + elementName + "'";
        MaterialX::OutputPtr output = c.scope->addOutput(elementName, outputType);
        Connect(output, c);
        added.output = output;
        return {};
    } catch (std::exception const& error) {
        return "'" + source + "': " + error.what();
    }
}

bool HasOutputSource(MaterialX::DocumentPtr const& doc, std::string const& materialName, std::string const& source)
{
    if (!doc || source.empty()) return false;
    try {
        if (source.find('/') != std::string::npos) return bool(doc->getDescendant(source));
        MaterialX::NodePtr material = doc->getNode(materialName);
        if (!material) return false;
        std::vector<MaterialX::NodePtr> shaders = MaterialX::getShaderNodes(material);
        if (shaders.empty()) return false;
        if (shaders.front()->getInput(source)) return true;
        MaterialX::NodeDefPtr def = shaders.front()->getNodeDef();
        return def && def->getActiveInput(source);
    } catch (std::exception const&) {
        return false;
    }
}

bool UnscaleOutputIntensity(std::string& mdlSource)
{
    static constexpr std::string_view kScaled = "intensity : finalOutput__ * math::PI,";
    static constexpr std::string_view kValue = "intensity : finalOutput__,";
    const size_t at = mdlSource.find(kScaled);
    if (at == std::string::npos || mdlSource.find(kScaled, at + 1) != std::string::npos) return false;
    mdlSource.replace(at, kScaled.size(), kValue);
    return true;
}

} // namespace prism::materialx
