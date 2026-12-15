// Layer split (opt-in): a layer weighted by a Fresnel curve over a base is
// sampled by what the two parts reflect, not only by the curve, with the BSDF
// unchanged.
//
// MaterialX's MDL library layers a reflection-only dielectric_bsdf (and a
// generalized_schlick_bsdf) over its base through libbsdf's curve layers
// (custom_curve_layer, color_custom_curve_layer, under df::thin_film), which
// pick the layer with the probability weight * curve(n.k1) and the base with
// the rest. Over a dark base that spends most samples on a part that reflects
// little: a coat of reflectance 0.04 over a base of albedo 0.02 gets 4% of
// the samples, each carrying 1, and the base 96%, each carrying 0.02.
//
// A curve layer with one side black evaluates exactly that side's term of
// the whole (libbsdf computes the same half vector and curve factors, and
// drops the black side):
//     curve_layer(w, L, B) = curve_layer(w, L, bsdf()) + curve_layer(w, bsdf(), B).
// Each layer becomes the sum of those two parts in a df::unbounded_mix whose
// weights and tints cancel,
//     unbounded_mix(1 / (1 - r): tint(1 - r, layer part), 1 / r: tint(r, base part)),
// which evaluates the sum (weights are not clamped above 1, tints are at most
// 1) and selects the layer part with probability r. Only the sampling
// densities change. r follows the layer's curve at the outgoing direction k1
// and the parts' albedos:
//     r = pc / 2 + pc aL / (2 (pc aL + (1 - pc) aB)),  pc = w curve(|n.k1|),
// clamped to [0.001, 0.999]: half the curve's own probability, so no sample
// weighs more than twice what it did, and half the share of the layer's
// albedo aL (its tint) against the base's aB. k1 is the renderer's scene data
// prism::kOutgoingDirectionName, the same for every query of a vertex, so
// sample, evaluate and pdf agree. aB is estimated from the base's inputs
// (colours times weights, mixes by their weights, nested split layers by
// their own curve), a few graph nodes beside the BSDF: an estimate moves
// variance, never the expectation.
//
// Applies to the layers over a BSDF whose top is a reflection-only
// dielectric_bsdf or generalized_schlick_bsdf (the coats and specular layers of open_pbr_surface,
// standard_surface and gltf_pbr through private copies of their graphs, and
// the document's own layers), after distributing a layer over a mix of tops
// as the MDL generator does. The helpers' MDL is the library's
// (mx_dielectric_bsdf, mx_generalized_schlick_bsdf of MaterialX 1.39.5) with
// the curve layer written twice (layer_split_helpers.h). Runs after pruning,
// on the graphs it left.
#include "repairs.h"
#include "layer_split_helpers.h"
#include "material/program/outgoing_direction.h"

#include <MaterialXFormat/XmlIo.h>

#include <map>

namespace materialx_repairs {

namespace {

const std::string kDielectricLayerSplit = "prism_dielectric_layer_split";
const std::string kSchlickLayerSplit = "prism_schlick_layer_split";
const std::string kDielectricCurveEstimate = "prism_dielectric_curve_estimate";
const std::string kSchlickCurveEstimate = "prism_schlick_curve_estimate";
const std::string kLayerProbability = "prism_layer_probability";

enum class Top { None, Dielectric, Schlick };

// A layer over a VDF (ND_layer_vdf) is not a curve layer: the MDL generator
// gives the material the top's surface and the base's medium, so there is no
// base lobe to sample and the split's BSDF base would not take the VDF.
bool IsBsdf(const MaterialX::NodePtr& base) { return base && base->getType() == "BSDF"; }

Top TopKind(const MaterialX::NodePtr& top)
{
    if (!top || top->getType() != "BSDF" || ConstantOrDefault(top, "scatter_mode") != "R") return Top::None;
    const std::string category = top->getCategory();
    if (category == "dielectric_bsdf") return Top::Dielectric;
    if (category == "generalized_schlick_bsdf") return Top::Schlick;
    return Top::None;
}

// The helper definitions (layer_split_helpers.h), parsed once and only read.
const MaterialX::DocumentPtr& Definitions()
{
    static const MaterialX::DocumentPtr definitions = [] {
        auto doc = MaterialX::createDocument();
        MaterialX::readFromXmlString(doc, kLayerSplitDefinitions);
        return doc;
    }();
    return definitions;
}

// Helper `category`'s definition and implementation, once per document.
void EnsureHelper(const MaterialX::DocumentPtr& doc, const std::string& category)
{
    const std::string nodedef = "ND_" + category, implementation = "IM_" + category + "_genmdl";
    if (doc->getNodeDef(nodedef)) return;
    doc->addNodeDef(nodedef, "", category)->copyContentFrom(Definitions()->getNodeDef(nodedef));
    doc->addImplementation(implementation)->copyContentFrom(Definitions()->getImplementation(implementation));
}

// The helpers the split layers of each kind need.
void EnsureSplitHelpers(const MaterialX::DocumentPtr& doc, bool dielectric, bool schlick)
{
    if (dielectric) {
        EnsureHelper(doc, kDielectricCurveEstimate);
        EnsureHelper(doc, kDielectricLayerSplit);
    }
    if (schlick) {
        EnsureHelper(doc, kSchlickCurveEstimate);
        EnsureHelper(doc, kSchlickLayerSplit);
    }
    EnsureHelper(doc, kLayerProbability);
}

// Feed input `name` of `to` with `from`'s input `fromName`: its connection or
// value, else its declared default (nothing for a geometric default, which
// the helper declares too).
void Feed(const MaterialX::NodePtr& to, const std::string& name, const MaterialX::NodePtr& from,
          const std::string& fromName)
{
    auto source = from->getInput(fromName);
    auto nodedef = from->getNodeDef();
    auto declared = nodedef ? nodedef->getActiveInput(fromName) : nullptr;
    if (!source && (!declared || !declared->hasValueString())) return;
    auto input = to->getInput(name);
    if (!input) input = to->addInput(name, source ? source->getType() : declared->getType());
    if (source) input->copyContentFrom(source);
    else input->setValueString(declared->getValueString());
    input->removeAttribute("uniform");
}

void Connect(const MaterialX::NodePtr& to, const std::string& name, const std::string& type,
             const MaterialX::NodePtr& from)
{
    auto input = to->getInput(name);
    if (!input) input = to->addInput(name, type);
    for (const char* attribute : {"value", "nodename", "nodegraph", "output", "interfacename"})
        input->removeAttribute(attribute);
    input->setNodeName(from->getName());
}

struct Layer {
    MaterialX::NodePtr layer, top, base;
    Top kind = Top::None;
    MaterialX::NodePtr curve; // pc (dielectric: with the weight; Schlick: the curve layer's own)
};

// One graph's split: the layers, their estimates, the albedo estimates.
class GraphSplit
{
public:
    // `instance`: the node whose private graph this is (its constants), or null.
    GraphSplit(MaterialX::GraphElementPtr graph, MaterialX::NodePtr instance)
        : m_graph(std::move(graph)), m_instance(std::move(instance)) {}

    // Splits the graph's eligible layers; returns how many.
    size_t run()
    {
        Distribute();
        std::vector<Layer> layers;
        for (auto const& node : m_graph->getChildrenOfType<MaterialX::Node>()) {
            if (node->getCategory() != "layer" || node->getType() != "BSDF") continue;
            Layer layer{node, Producer(node, "top"), Producer(node, "base")};
            layer.kind = TopKind(layer.top);
            if (layer.kind == Top::None || !IsBsdf(layer.base)) continue;
            // A constant zero weight: the curve layer is its base (the MDL
            // compiler folds it), and a split would keep a black part that
            // the mix still selects.
            if (auto weight = layer.top->getInput("weight")) {
                if (IsZero(ResolvedConstant(weight, m_instance))) continue;
            } else if (IsZero(ConstantOrDefault(layer.top, "weight"))) {
                continue;
            }
            layers.push_back(layer);
        }
        if (layers.empty()) return 0;
        auto doc = m_graph->getDocument();
        bool dielectric = false, schlick = false;
        for (auto& layer : layers) {
            (layer.kind == Top::Dielectric ? dielectric : schlick) = true;
            layer.curve = Curve(layer);
            m_layers[layer.layer->getName()] = layer;
        }
        EnsureSplitHelpers(doc, dielectric, schlick);
        // Every estimate before any layer is rewritten (an outer layer's base
        // albedo reads the inner layers).
        std::vector<MaterialX::NodePtr> probabilities;
        for (auto const& layer : layers) {
            auto probability = Add(kLayerProbability, layer.layer->getName() + "_split_probability", "float");
            Connect(probability, "curve", "float", layer.curve);
            if (layer.kind == Top::Dielectric) Feed(probability, "albedo_layer", layer.top, "tint");
            Connect(probability, "albedo_base", "color3", Albedo(layer.base, 0));
            probabilities.push_back(probability);
        }
        for (size_t i = 0; i < layers.size(); ++i) Rewrite(layers[i], probabilities[i]);
        return layers.size();
    }

private:
    MaterialX::NodePtr Add(const std::string& category, const std::string& name, const std::string& type)
    {
        return m_graph->addNode(category, m_graph->createValidChildName(name), type);
    }

    // The MDL generator layers a BSDF over a base by handing the base to the
    // top lobe, and distributes a layer over a mix of tops itself (1.39.5):
    // layer(mix(fg, bg, m), base) = mix(layer(fg, base), layer(bg, base), m).
    // Done here so each layer's top is a lobe the split can take.
    void Distribute()
    {
        for (size_t guard = 0; guard < 256; ++guard) {
            MaterialX::NodePtr layer, mix;
            for (auto const& node : m_graph->getChildrenOfType<MaterialX::Node>()) {
                if (node->getCategory() != "layer" || node->getType() != "BSDF") continue;
                auto top = Producer(node, "top");
                if (top && top->getCategory() == "mix" && top->getType() == "BSDF" && Producer(top, "fg") &&
                    Producer(top, "bg") && node->getInput("base") && node->getInput("base")->hasNodeName()) {
                    layer = node;
                    mix = top;
                    break;
                }
            }
            if (!layer) return;
            auto side = [&](const char* name) {
                auto result = Add("layer", layer->getName() + "_" + name, "BSDF");
                result->addInput("top", "BSDF")->setNodeName(Producer(mix, name)->getName());
                // A VDF base keeps its type (ND_layer_vdf).
                auto base = layer->getInput("base");
                result->addInput("base", base->getType())->setNodeName(base->getNodeName());
                return result;
            };
            auto fg = side("fg"), bg = side("bg");
            layer->removeInput("top");
            layer->removeInput("base");
            layer->setCategory("mix");
            if (layer->hasNodeDefString()) layer->setNodeDefString("ND_mix_bsdf");
            layer->addInput("fg", "BSDF")->setNodeName(fg->getName());
            layer->addInput("bg", "BSDF")->setNodeName(bg->getName());
            if (auto weight = mix->getInput("mix")) layer->addInput("mix", "float")->copyContentFrom(weight);
        }
    }

    MaterialX::NodePtr Outgoing()
    {
        if (m_outgoing) return m_outgoing;
        m_outgoing = Add("geompropvalue", "outgoing_direction", "vector3");
        m_outgoing->setInputValue("geomprop", std::string(prism::kOutgoingDirectionName));
        m_outgoing->setInputValue("default", MaterialX::Vector3(0.0f));
        return m_outgoing;
    }

    // pc: the probability the curve layer itself would select its layer with.
    MaterialX::NodePtr Curve(const Layer& layer)
    {
        const bool dielectric = layer.kind == Top::Dielectric;
        auto curve = Add(dielectric ? kDielectricCurveEstimate : kSchlickCurveEstimate,
                         layer.layer->getName() + "_split_curve", "float");
        const std::initializer_list<const char*> inputs = {"weight", "ior", "roughness", "normal"};
        const std::initializer_list<const char*> schlickInputs = {"color0", "color90", "exponent", "normal"};
        for (const char* name : dielectric ? inputs : schlickInputs) Feed(curve, name, layer.top, name);
        Connect(curve, "outgoing", "vector3", Outgoing());
        return curve;
    }

    MaterialX::NodePtr Constant(float value)
    {
        auto node = Add("constant", "split_albedo_constant", "color3");
        node->setInputValue("value", MaterialX::Color3(value));
        return node;
    }

    // colour (or white) times weight, from a lobe's inputs.
    MaterialX::NodePtr Scaled(const MaterialX::NodePtr& lobe, const char* color, const char* weight, float scale = 1.0f)
    {
        auto node = Add("multiply", lobe->getName() + "_split_albedo", "color3");
        if (color) Feed(node, "in1", lobe, color);
        if (!node->getInput("in1")) node->setInputValue("in1", MaterialX::Color3(scale));
        else if (scale != 1.0f) {
            auto scaled = Add("multiply", lobe->getName() + "_split_albedo_scaled", "color3");
            Connect(scaled, "in1", "color3", node);
            scaled->setInputValue("in2", scale);
            node->setInputValue("in2", 1.0f);
            if (weight) Feed(node, "in2", lobe, weight);
            return scaled;
        }
        node->setInputValue("in2", 1.0f);
        // a lobe without a weight input (null): the colour alone
        if (weight) Feed(node, "in2", lobe, weight);
        return node;
    }

    // An estimate of a BSDF node's directional albedo (a colour node): what
    // libbsdf's auxiliary functions roughly report, from the inputs.
    MaterialX::NodePtr Albedo(const MaterialX::NodePtr& node, int depth)
    {
        if (!node || depth > 32) return Constant(0.5f);
        if (auto found = m_albedos.find(node->getName()); found != m_albedos.end()) return found->second;
        MaterialX::NodePtr result;
        const std::string category = LibraryCategory(node->getCategory());
        if (category == "oren_nayar_diffuse_bsdf" || category == "burley_diffuse_bsdf" ||
            category == "translucent_bsdf" || category == "subsurface_bsdf" || category == "sheen_bsdf" ||
            category == kOrenNayarCompensated)
            result = Scaled(node, "color", "weight");
        else if (category == "conductor_bsdf")
            result = Scaled(node, nullptr, "weight");
        else if (category == "generalized_schlick_bsdf")
            result = Scaled(node, "color0", "weight");
        else if (category == "dielectric_bsdf")
            result = Scaled(node, "tint", "weight", ConstantOrDefault(node, "scatter_mode") == "R" ? 0.04f : 1.0f);
        else if (category == "mix" && node->getType() == "BSDF") {
            result = Add("mix", node->getName() + "_split_albedo", "color3");
            Connect(result, "fg", "color3", Albedo(Producer(node, "fg"), depth + 1));
            Connect(result, "bg", "color3", Albedo(Producer(node, "bg"), depth + 1));
            if (auto weight = node->getInput("mix")) result->addInput("mix", "float")->copyContentFrom(weight);
            else result->setInputValue("mix", 0.0f);
        } else if (category == "layer" && node->getType() == "BSDF") {
            auto found = m_layers.find(node->getName());
            if (found == m_layers.end()) {
                // Over a VDF the surface is the top's alone.
                auto base = Producer(node, "base");
                result = Albedo(IsBsdf(base) ? base : Producer(node, "top"), depth + 1);
            } else {
                // The curve layer's own auxiliary albedo: pc aL + (1 - pc) aB.
                auto const& layer = found->second;
                result = Add("mix", node->getName() + "_split_albedo", "color3");
                auto top = Add("multiply", node->getName() + "_split_albedo_top", "color3");
                top->setInputValue("in1", MaterialX::Color3(1.0f));
                top->setInputValue("in2", 1.0f);
                if (layer.kind == Top::Dielectric) Feed(top, "in1", layer.top, "tint");
                Connect(result, "fg", "color3", top);
                Connect(result, "bg", "color3", Albedo(layer.base, depth + 1));
                if (layer.kind == Top::Dielectric) {
                    Connect(result, "mix", "float", layer.curve);
                } else {
                    auto weighted = Add("multiply", node->getName() + "_split_albedo_weight", "float");
                    Connect(weighted, "in1", "float", layer.curve);
                    weighted->setInputValue("in2", 1.0f);
                    Feed(weighted, "in2", layer.top, "weight");
                    Connect(result, "mix", "float", weighted);
                }
            }
        } else if (category == "multiply" && node->getType() == "BSDF") {
            result = Add("multiply", node->getName() + "_split_albedo", "color3");
            Connect(result, "in1", "color3", Albedo(Producer(node, "in1"), depth + 1));
            result->setInputValue("in2", 1.0f);
            Feed(result, "in2", node, "in2");
        } else if (category == "add" && node->getType() == "BSDF") {
            result = Add("add", node->getName() + "_split_albedo", "color3");
            Connect(result, "in1", "color3", Albedo(Producer(node, "in1"), depth + 1));
            Connect(result, "in2", "color3", Albedo(Producer(node, "in2"), depth + 1));
        } else if (category == kFresnelLayer) {
            result = Albedo(Producer(node, "substrate"), depth + 1);
        } else if (category == kDielectricSplit) {
            result = Scaled(node, "transmission_tint", nullptr);
        } else {
            result = Constant(0.5f);
        }
        m_albedos[node->getName()] = result;
        return result;
    }

    void Rewrite(const Layer& layer, const MaterialX::NodePtr& probability)
    {
        const bool dielectric = layer.kind == Top::Dielectric;
        auto split = Add(dielectric ? kDielectricLayerSplit : kSchlickLayerSplit, layer.layer->getName() + "_split",
                         "BSDF");
        const std::initializer_list<const char*> inputs = {"weight", "tint", "ior", "roughness", "thinfilm_thickness",
                                                           "thinfilm_ior", "normal", "tangent"};
        const std::initializer_list<const char*> schlickInputs = {
            "weight", "color0", "color82", "color90", "exponent", "roughness", "thinfilm_thickness", "thinfilm_ior",
            "normal", "tangent"};
        for (const char* name : dielectric ? inputs : schlickInputs) Feed(split, name, layer.top, name);
        // The layer's base as it is now: an inner layer rewritten before
        // this one redirected it to its split.
        CopyInput(split, layer.layer, "base");
        Connect(split, "probability", "float", probability);
        RedirectConsumers(layer.layer->getDownstreamPorts(), split);
        m_graph->removeNode(layer.layer->getName());
        if (layer.top->getDownstreamPorts().empty()) m_graph->removeNode(layer.top->getName());
    }

    MaterialX::GraphElementPtr m_graph;
    MaterialX::NodePtr m_instance;
    MaterialX::NodePtr m_outgoing;
    std::map<std::string, Layer> m_layers;
    std::map<std::string, MaterialX::NodePtr> m_albedos;
};

bool HasSplittableLayer(const MaterialX::GraphElementPtr& graph)
{
    for (auto const& node : graph->getChildrenOfType<MaterialX::Node>()) {
        if (node->getCategory() != "layer" || !IsBsdf(Producer(node, "base"))) continue;
        auto top = Producer(node, "top");
        if (TopKind(top) != Top::None) return true;
        if (top && top->getCategory() == "mix" && top->getType() == "BSDF" &&
            (TopKind(Producer(top, "fg")) != Top::None || TopKind(Producer(top, "bg")) != Top::None))
            return true;
    }
    return false;
}

} // namespace

void SplitCurveLayers(const MaterialX::DocumentPtr& doc)
{
    size_t split = 0;
    // The document's own graphs, in place: not the shared standard library's
    // (a data library, whose graphs getNodeGraphs lists too), and not graph
    // implementations (also those an implementation element names).
    std::set<std::string> implementations;
    for (auto const& implementation : doc->getImplementations())
        if (implementation->hasNodeGraph()) implementations.insert(implementation->getNodeGraph());
    std::vector<MaterialX::GraphElementPtr> graphs = {doc};
    for (auto const& graph : doc->getChildrenOfType<MaterialX::NodeGraph>())
        if (!graph->hasNodeDefString() && !implementations.contains(graph->getName())) graphs.push_back(graph);
    for (auto const& graph : graphs)
        if (HasSplittableLayer(graph)) split += GraphSplit(graph, nullptr).run();
    // Library graphs (and other repairs' copies) through a private copy.
    std::vector<MaterialX::NodePtr> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node) continue;
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        nodes.push_back(node);
    }
    for (auto const& node : nodes) {
        auto implementation = node->getImplementation("genmdl");
        auto graph = implementation ? implementation->asA<MaterialX::NodeGraph>() : nullptr;
        if (!graph || !HasSplittableLayer(graph)) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        const size_t count = GraphSplit(clone.graph, node).run();
        const std::string name = node->getNamePath();
        FinishPrivateGraph(node, clone, count > 0);
        split += count;
        if (VerboseMdl() && count)
            std::cout << "[MaterialX] " << name << ": " << count << " curve layer(s) split for sampling\n";
    }
    if (VerboseMdl() && split) std::cout << "[MaterialX] " << split << " curve layer(s) split in all\n";
}

} // namespace materialx_repairs
