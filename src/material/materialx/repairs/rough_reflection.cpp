// Rough dielectric reflection: the reflection-only dielectric_bsdf reflects as
// a rough dielectric interface does.
//
// MaterialX's MDL library (pbrlib mx_dielectric_bsdf, scatter mode R) weights
// its GGX reflection lobe by a custom curve layer of normal reflectivity
// F0 = ((ior - 1) / (ior + 1))^2, grazing reflectivity 1 - average roughness
// and exponent 5. libbsdf compensates the lobe's multiple scattering, so the
// head-on albedo is F0 at every roughness, while a rough dielectric interface
// (Heitz et al. 2016, "Multiple-Scattering Microfacet BSDFs with the Smith
// Model", a random walk) reflects less head-on (most of its multiply scattered
// light is transmitted) and more at grazing angles: at IOR 1.5 and alpha 0.5
// the library reflects 0.040 head-on against 0.030, and 58% of the truth at
// 85 degrees. Rough coats and specular layers carried a grey veil.
//
// The repair gives such lobes the curve
//     normal reflectivity  F0 g(a),  g(a) = 1 - 1.34 a^2 + 0.72 a^3,
//     grazing reflectivity 1 (0 where F0 is 0: IOR 1 reflects nothing),
//     exponent             5 - a,
// with a the average roughness (alpha) clamped to [0, 1]. g is the ratio of
// the random walk's head-on reflectance to F0, which hardly depends on the IOR
// (within 2% over IOR 1.3 to 2.0); the grazing value and the exponent follow
// the walk's angular shape. At a = 0 the curve is the library's. Measured
// through MDL over IOR 1.3 to 2.0 and alpha up to 1: head-on within 4% of the
// walk, the hemispherical albedo within 16% (the library's: up to 1.86x).
//
// The base under such a lobe is attenuated by the library's curve with the
// repaired normal reflectivity (grazing reflectivity 1 - average roughness,
// exponent 5). libbsdf attenuates a curve layer's base by the curve at the
// directions in and out, so the whole repaired curve would darken the base at
// grazing angles (a coat of alpha 0.5 over a white diffuse base: 0.42 of the
// light at 85 degrees, against the library's 0.73); with the library's grazing
// part the base keeps at least the library's energy (within 0.2%) and takes
// what the lobe no longer reflects head-on. A layer is therefore written as
// its two parts, the lobe over bsdf() and bsdf() over the base, in the layer
// split's form (layer_split.cpp).
//
// The lobe keeps the library's semantics otherwise: the tint scales the lobe
// and not the curve that attenuates the base, the weight weights both curves,
// and the material IOR is the library's preserve_volume_ior. The helpers
// prism_dielectric_reflection (no base) and prism_dielectric_reflection_split
// (layer_split_helpers.h) are mx_dielectric_bsdf's reflection with the curves
// as inputs, fed by graph nodes that compute them from the IOR and roughness.
//
// Rewritten, after pruning and after the layer split: the layer split's
// prism_dielectric_layer_split nodes (their curves; the split probability
// keeps its estimate of the library's curve), layers whose top is such a
// dielectric_bsdf over a BSDF base (split with probability 1/2: the layer
// split is disabled or left them), and lobes outside a layer (the bare lobe
// of a black base). The document's own graphs in place, library graphs
// through a private copy; a layer over a mix of such lobes is distributed over
// the mix first. Not rewritten: lobes of a constant zero weight (they
// reflect nothing and leave the base whole either way), lobes with a thin
// film (libbsdf derives the
// film's substrate IOR from the curve's normal reflectivity, so a lowered
// curve would move the interference colours), layers over a VDF, and lobes
// that still reach the top of a layer through an add or multiply.
#include "repairs.h"
#include "layer_split_helpers.h"

namespace materialx_repairs {

namespace {

const std::string kReflection = "prism_dielectric_reflection";
const std::string kReflectionSplit = "prism_dielectric_reflection_split";
const std::string kDielectricLayerSplit = "prism_dielectric_layer_split";

const MaterialX::DocumentPtr& Definitions()
{
    static const MaterialX::DocumentPtr definitions = [] {
        auto doc = MaterialX::createDocument();
        MaterialX::readFromXmlString(doc, kLayerSplitDefinitions);
        return doc;
    }();
    return definitions;
}

void EnsureHelper(const MaterialX::DocumentPtr& doc, const std::string& category)
{
    const std::string nodedef = "ND_" + category, implementation = "IM_" + category + "_genmdl";
    if (doc->getNodeDef(nodedef)) return;
    doc->addNodeDef(nodedef, "", category)->copyContentFrom(Definitions()->getNodeDef(nodedef));
    doc->addImplementation(implementation)->copyContentFrom(Definitions()->getImplementation(implementation));
}

// Input `name` of `to` from `from`'s input `fromName`: its connection or value,
// else its declared default (nothing for a geometric default, which the
// helper declares too).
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

bool IsCombiner(const MaterialX::NodePtr& node)
{
    const std::string& category = node->getCategory();
    return node->getType() == "BSDF" && (category == "mix" || category == "add" || category == "multiply");
}

// Whether `node`'s result reaches the top of a layer through mixes, adds or
// multiplies (or directly).
bool FeedsLayerTop(const MaterialX::NodePtr& node, int depth = 0)
{
    if (depth > 32) return true;
    for (auto const& port : node->getDownstreamPorts()) {
        auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
        if (!consumer) continue;
        if (consumer->getCategory() == "layer" && port->getName() == "top") return true;
        if (IsCombiner(consumer) && FeedsLayerTop(consumer, depth + 1)) return true;
    }
    return false;
}

// No thin film: a thickness that is (or resolves to) a constant 0.
bool WithoutThinFilm(const MaterialX::NodePtr& node, const MaterialX::NodePtr& instance)
{
    auto input = node->getInput("thinfilm_thickness");
    return input ? IsZero(FoldedConstant(input, instance)) : IsZero(ConstantOrDefault(node, "thinfilm_thickness"));
}

// A constant zero weight: the lobe reflects nothing and its base is whole
// with either curve (left alone, as the layer split leaves such layers).
bool WithoutWeight(const MaterialX::NodePtr& node, const MaterialX::NodePtr& instance)
{
    auto input = node->getInput("weight");
    return input ? IsZero(FoldedConstant(input, instance)) : IsZero(ConstantOrDefault(node, "weight"));
}

bool IsReflection(const MaterialX::NodePtr& node, const MaterialX::NodePtr& instance)
{
    return node->getCategory() == "dielectric_bsdf" && node->getType() == "BSDF" &&
           ConstantOrDefault(node, "scatter_mode") == "R" && WithoutThinFilm(node, instance) &&
           !WithoutWeight(node, instance);
}

// The rough dielectric curve of a lobe (its ior and roughness inputs), as
// graph nodes, made once per lobe.
class Curve
{
public:
    Curve(const MaterialX::GraphElementPtr& graph, const MaterialX::NodePtr& lobe) : m_graph(graph), m_lobe(lobe) {}

    // Feed the helper's normal_reflectivity, grazing_reflectivity and
    // exponent, and over a base its base_grazing_reflectivity.
    void feed(const MaterialX::NodePtr& helper, bool base)
    {
        if (!m_normal) build();
        Connect(helper, "normal_reflectivity", "float", m_normal);
        Connect(helper, "grazing_reflectivity", "float", m_grazing);
        Connect(helper, "exponent", "float", m_exponent);
        if (base) Connect(helper, "base_grazing_reflectivity", "float", m_baseGrazing);
    }

private:
    MaterialX::NodePtr add(const std::string& category, const std::string& suffix, const std::string& nodedef)
    {
        auto node = m_graph->addNode(category, m_graph->createValidChildName(m_lobe->getName() + "_rough_" + suffix),
                                     "float");
        node->setNodeDefString(nodedef);
        return node;
    }

    // a binary float node of two operands (a node, or a constant when null)
    MaterialX::NodePtr binary(const std::string& category, const std::string& suffix, const MaterialX::NodePtr& in1,
                              float value1, const MaterialX::NodePtr& in2, float value2)
    {
        auto node = add(category, suffix, "ND_" + category + "_float");
        if (in1) Connect(node, "in1", "float", in1);
        else node->setInputValue("in1", value1);
        if (in2) Connect(node, "in2", "float", in2);
        else node->setInputValue("in2", value2);
        return node;
    }

    void build()
    {
        // F0 = ((ior - 1) / (ior + 1))^2
        auto below = add("subtract", "ior_minus_1", "ND_subtract_float");
        Feed(below, "in1", m_lobe, "ior");
        below->setInputValue("in2", 1.0f);
        auto above = add("add", "ior_plus_1", "ND_add_float");
        Feed(above, "in1", m_lobe, "ior");
        above->setInputValue("in2", 1.0f);
        auto root = binary("divide", "r", below, 0.0f, above, 0.0f);
        auto f0 = binary("multiply", "f0", root, 0.0f, root, 0.0f);
        // a = clamp(average roughness, 0, 1)
        auto average = add("dotproduct", "average", "ND_dotproduct_vector2");
        Feed(average, "in1", m_lobe, "roughness");
        average->setInputValue("in2", MaterialX::Vector2(0.5f, 0.5f));
        auto alpha = add("clamp", "alpha", "ND_clamp_float");
        Connect(alpha, "in", "float", average);
        alpha->setInputValue("low", 0.0f);
        alpha->setInputValue("high", 1.0f);
        // g = 1 + a^2 (0.72 a - 1.34)
        auto square = binary("multiply", "alpha2", alpha, 0.0f, alpha, 0.0f);
        auto slope = binary("multiply", "g3", alpha, 0.0f, nullptr, 0.72f);
        auto inner = binary("add", "g2", slope, 0.0f, nullptr, -1.34f);
        auto scaled = binary("multiply", "g23", inner, 0.0f, square, 0.0f);
        auto g = binary("add", "g", scaled, 0.0f, nullptr, 1.0f);
        m_normal = binary("multiply", "normal_reflectivity", f0, 0.0f, g, 0.0f);
        m_grazing = add("ifgreater", "grazing_reflectivity", "ND_ifgreater_float");
        Connect(m_grazing, "value1", "float", f0);
        m_grazing->setInputValue("value2", 0.0f);
        m_grazing->setInputValue("in1", 1.0f);
        m_grazing->setInputValue("in2", 0.0f);
        m_exponent = binary("subtract", "exponent", nullptr, 5.0f, alpha, 0.0f);
        // the library's grazing reflectivity, max(1 - average roughness, 0), 0 where F0 is
        auto rest = binary("subtract", "rest", nullptr, 1.0f, alpha, 0.0f);
        m_baseGrazing = add("ifgreater", "base_grazing_reflectivity", "ND_ifgreater_float");
        Connect(m_baseGrazing, "value1", "float", f0);
        m_baseGrazing->setInputValue("value2", 0.0f);
        Connect(m_baseGrazing, "in1", "float", rest);
        m_baseGrazing->setInputValue("in2", 0.0f);
    }

    MaterialX::GraphElementPtr m_graph;
    MaterialX::NodePtr m_lobe;
    MaterialX::NodePtr m_normal, m_grazing, m_exponent, m_baseGrazing;
};

// A prism_dielectric_reflection of `lobe`'s inputs, or over the base of
// `layer` a prism_dielectric_reflection_split (probability 1/2).
MaterialX::NodePtr Reflection(const MaterialX::GraphElementPtr& graph, const MaterialX::NodePtr& lobe, Curve& curve,
                              const std::string& name, const MaterialX::NodePtr& layer = nullptr)
{
    const std::string& category = layer ? kReflectionSplit : kReflection;
    EnsureHelper(graph->getDocument(), category);
    auto helper = graph->addNode(category, graph->createValidChildName(name), "BSDF");
    helper->setNodeDefString("ND_" + category);
    for (const char* input : {"weight", "tint", "ior", "roughness", "normal", "tangent"}) Feed(helper, input, lobe, input);
    curve.feed(helper, bool(layer));
    if (layer) {
        if (layer->getInput("base")) CopyInput(helper, layer, "base");
        helper->setInputValue("probability", 0.5f);
    }
    return helper;
}

// Rewrite one graph; `instance` is the node whose private copy it is (null
// for the document's own graphs). Returns the lobes rewritten.
size_t RewriteGraph(const MaterialX::GraphElementPtr& graph, const MaterialX::NodePtr& instance)
{
    size_t count = 0;
    // A layer over a mix of tops distributes over the mix first, as the MDL
    // generator does (and the layer split, where it runs), so the lobes in
    // the mix take the layer's base.
    for (auto const& node : graph->getNodes())
        if (IsReflection(node, instance) && !node->getDownstreamPorts().empty()) {
            bool underMix = false;
            for (auto const& port : node->getDownstreamPorts()) {
                auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
                underMix = underMix || (consumer && IsCombiner(consumer) && FeedsLayerTop(consumer));
            }
            if (underMix) {
                DistributeLayersOverMixes(graph);
                break;
            }
        }
    const std::vector<MaterialX::NodePtr> nodes = graph->getNodes();
    for (auto const& node : nodes) {
        // The layer split's dielectric layers: their curve, in place.
        if (node->getCategory() == kDielectricLayerSplit) {
            if (!WithoutThinFilm(node, instance) || WithoutWeight(node, instance)) continue;
            EnsureHelper(graph->getDocument(), kReflectionSplit);
            Curve curve(graph, node);
            node->setCategory(kReflectionSplit);
            node->setNodeDefString("ND_" + kReflectionSplit);
            node->removeInput("thinfilm_thickness");
            node->removeInput("thinfilm_ior");
            curve.feed(node, true);
            ++count;
            continue;
        }
        if (!IsReflection(node, instance)) continue;
        Curve curve(graph, node);
        MaterialX::NodePtr bare;
        bool rewritten = false;
        for (auto const& port : node->getDownstreamPorts()) {
            auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
            if (consumer && consumer->getCategory() == "layer" && port->getName() == "top") {
                // A layer over a BSDF: the split helper with the layer's base.
                auto base = Producer(consumer, "base");
                if ((base && base->getType() != "BSDF") || FeedsLayerTop(consumer)) continue;
                auto helper = Reflection(graph, node, curve, consumer->getName(), consumer);
                RedirectConsumers(consumer->getDownstreamPorts(), helper);
                graph->removeNode(consumer->getName());
                rewritten = true;
                continue;
            }
            if (consumer && IsCombiner(consumer) && FeedsLayerTop(consumer)) continue;
            if (!bare) {
                bare = Reflection(graph, node, curve, node->getName() + "_rough");
            }
            port->setNodeName(bare->getName());
            port->removeAttribute("output");
            rewritten = true;
        }
        if (!rewritten) continue;
        if (node->getDownstreamPorts().empty()) graph->removeNode(node->getName());
        ++count;
    }
    return count;
}

bool HasRewritable(const MaterialX::GraphElementPtr& graph)
{
    for (auto const& node : graph->getNodes())
        if (node->getCategory() == kDielectricLayerSplit ||
            (node->getCategory() == "dielectric_bsdf" && ConstantOrDefault(node, "scatter_mode") == "R"))
            return true;
    return false;
}

} // namespace

void CorrectRoughDielectricReflection(const MaterialX::DocumentPtr& doc)
{
    size_t total = 0;
    // The document's own graphs, in place (not graph implementations).
    std::set<std::string> implementations;
    for (auto const& implementation : doc->getImplementations())
        if (implementation->hasNodeGraph()) implementations.insert(implementation->getNodeGraph());
    std::vector<MaterialX::GraphElementPtr> graphs = {doc};
    for (auto const& graph : doc->getChildrenOfType<MaterialX::NodeGraph>())
        if (!graph->hasNodeDefString() && !implementations.contains(graph->getName())) graphs.push_back(graph);
    for (auto const& graph : graphs)
        if (HasRewritable(graph)) total += RewriteGraph(graph, nullptr);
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
        if (!graph || !HasRewritable(graph)) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        const size_t count = RewriteGraph(clone.graph, node);
        const std::string name = node->getNamePath();
        FinishPrivateGraph(node, clone, count > 0);
        total += count;
        if (VerboseMdl() && count)
            std::cout << "[MaterialX] " << name << ": " << count << " rough dielectric reflection(s)\n";
    }
    if (VerboseMdl() && total) std::cout << "[MaterialX] " << total << " rough dielectric reflection(s) in all\n";
}

} // namespace materialx_repairs
