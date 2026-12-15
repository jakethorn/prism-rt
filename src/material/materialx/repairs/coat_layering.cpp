// Coat layering: the coats of open_pbr_surface and standard_surface attenuate
// their base as the OpenPBR specification layers a coat, by the coat's albedo
// in the outgoing direction only, with a curve that follows the coat IOR.
//
// OpenPBR layers the coat by albedo scaling,
//     f = f_coat + T^2 (1 - E_coat(wo)) f_sub,
// and MaterialX's graph applies coat_color (T^2) and the coat darkening factor
// (which already holds the light the coat keeps on the way in) to the base
// once, as specified; MaterialX's GLSL reference attenuates by 1 - E(wo).
// MaterialX's MDL library writes the layer as libbsdf's custom_curve_layer,
// which weights the base by 1 - weight * max(c(n.k1), c(n.k2)): the curve at
// the incoming direction counts the entry loss a second time. A smooth coat
// of IOR 1.5 over a white base returns 0.954 head-on, not 1; a coloured base
// is 3 to 7% dark at most angles. The curve's exponent 5 also ignores the
// IOR: at IOR 1.2 its cosine-weighted average is 0.055 against the Fresnel
// albedo 0.044, at IOR 1.05 0.048 against 0.014.
//
// The repair writes each coat layer as the layer split's two parts
// (prism_coat_reflection_split, layer_split_helpers.h): the coat lobe over
// bsdf(), as the library or the rough-dielectric-reflection repair weights
// it, and the base tinted by
//     1 - saturate(weight) E(|n.k1|),
// E the coat lobe's directional albedo at the outgoing direction k1 (the
// scene data prism::kOutgoingDirectionName, which the renderer sets for every
// query of a vertex), so the BSDF is f_coat + (1 - E(wo)) f_base. For a smooth
// coat E is the lobe's curve (libbsdf weights a smooth lobe by its curve at
// n.k1), and over a white base the coat returns all the light at every angle.
// A rough lobe reflects less than its curve at grazing angles and a little
// more in between (libbsdf evaluates the curve at the half vector), so E is
// the lobe's albedo measured through MDL (prism_coat_albedo,
// coat_albedo_table.h). The lobe's curve N + (G - N) (1 - k.h)^X is affine
// in N and G, and libbsdf weights the lobe by it linearly, so
//     E(mu, alpha) = N E_1(mu, alpha) + (G - N) E_w(mu, alpha, X),
// E_1 the lobe's albedo under the curve 1 and E_w under (1 - k.h)^X. The
// exponent X is the curve's own, after the scaling below: it depends on the
// IOR, so the specular layering's two F0 tables (a fixed exponent per alpha)
// do not apply, and the coat's table holds E_w over X (3 to 32,
// logarithmically; the IORs 1.3 to 3 give 3.6 to 5.1). The coat curve's
// exponent (5, or 5 - alpha after rough-dielectric-reflection) is scaled by
// p(ior) / 5, where p is the exponent whose curve from F0 to 1 has the
// hemispherical Fresnel albedo E_F of the IOR (a rational fit, within 3% of
// E_F from IOR 1.001 to 3; IOR beyond 3 takes 3's, below 1 its inverse's).
// p is 5.9 at IOR 1.2, 4.6 at 1.5, 4.5 at 2.0 and 24 at 1.01.
//
// Applies to the coat (the reflection-only dielectric_bsdf whose IOR is the
// surface's coat_ior or coat_IOR) of open_pbr_surface and standard_surface
// graphs through a private copy, after the layer split and rough dielectric
// reflection, in whichever form they left it: their split nodes, a plain
// layer (split with probability 1/2), and the bare lobe of a black base (its
// exponent only). Not rewritten: coats of a constant zero weight (the
// default: the layer is its base), coats with a thin film (none of the two
// graphs has one), and every other dielectric layer (OpenPBR's and
// standard_surface's specular layers, gltf_pbr's clearcoat, the document's
// own layers; the specular layers are the specular layering's, below).
//
// Specular layering (a repair of its own, specular-layering): the specular
// layer of both graphs (the reflection-only dielectric layer that is not the
// coat) is layered the same way, f = f_spec + (1 - E_spec(wo)) f_diffuse, as
// OpenPBR specifies and MaterialX's GLSL does; MaterialX's MDL library counts
// the entry loss twice there too (an IOR 1.5 layer over a white diffuse base
// returns 0.955 head-on). The layer becomes prism_specular_reflection_split:
// the lobe over bsdf() with its curve unchanged (no IOR-scaled exponent, so
// the lobe and the transmission under it stay as they were) and the opaque
// part of the base tinted by 1 - saturate(weight) E(|n.k1|). With the
// rough-dielectric-reflection curve (the default), E is the lobe's albedo
// measured through MDL (prism_specular_albedo, specular_albedo_table.h: the
// lobe depends on alpha and F0 alone); with the library's curve, an analytic
// estimate (prism_coat_attenuation, layer_split_helpers.h: the curve from the
// same normal reflectivity N to N + (G - N) s(a, X), of exponent X h(a),
// fitted to the lobe's albedo; it errs toward darkening at grazing angles).
// The opaque part is found
// through the base's mixes (diffuse and sheen lobes and their combinations,
// background first; a layer of an opaque top over a mix, standard_surface's
// sheen, is distributed over the mix first); when the base holds more (transmission, subsurface),
// prism_specular_reflection_split_mixed weighs the opaque part by its share
// of the mixes (the product of their saturated weights along the way, as
// mx_mix_bsdf weighs them) against the rest, mixes rebuilt without the
// opaque part and normalized, under the library's curve layer; at a share of
// 1 it samples as the split over the opaque part alone, so a program that
// keeps the mixes (class compilation) samples as the folded one. Subsurface stays there
// too: the walk enters and leaves through the surface. Not rewritten:
// layers of a folded zero weight or with a thin film (as for the coat), and
// bases without an opaque part. Runs after the coat repairs; the darkening
// reads the coat's own attenuation.
//
// Coat darkening (a repair of its own, coat-darkening): open_pbr_surface
// scales its base by the darkening factor (1 - K) / (1 - E_b K), E_b the base
// albedo estimate, K the coat's internal diffuse reflection coefficient.
// MaterialX's graph takes K = K_r = 1 - (1 - F0) / ior^2 (the specification's
// rough-base value, with F0 for the hemispherical Fresnel albedo) for every
// base. The specification blends
//     K = lerp(K_s, K_r, r_b),
// K_s = F(wo) the coat's reflectance at the outgoing direction (exact for a
// smooth base: a smooth coat over a smooth base of albedo b returns
// E + (1 - E)^2 b / (1 - b E)), r_b = lerp(r_d, r, base_metalness) the base
// roughness estimate, r = specular_roughness, r_d = lerp(1, r,
// clamp(specular_weight F_s)) with F_s the coat-adjusted specular F0 (the
// graph's scaled_specular_F0_clamped). MaterialX's K darkens a smooth gold
// base under an IOR 1.5 coat about 1.3x too much in green, 1.8x in blue.
// K_s is the coat lobe's albedo at k1 as the coat-layering repair measures
// it (prism_coat_albedo of weight 1, from the same curve, roughness and
// normal), so the light the base is attenuated by and the light the coat
// keeps inside are the same; without that repair, the library's smooth
// curve (F0 to 1, exponent 5). K is clamped to 0.9999 and E_b to [0, 1]
// (K reaches 1 at grazing, where E_b = 1 would give 0 / 0 and E_b > 1 a
// negative denominator). Not rewritten (the graph stays the library's):
// coats of a constant zero weight or darkening, and bases whose r_b is a
// constant 1 (specular_roughness at least 1, or base_metalness 0 with
// specular_weight 0 or a pruned unit-IOR specular reflection), where K is
// K_r; an input the program keeps as a runtime argument (class compilation,
// a template's kept values) is not a constant there (for the coat layering's
// weight and thin-film checks, a template's kept values). K_r keeps
// MaterialX's F0.
// standard_surface has no darkening term.
#include "repairs.h"
#include "layer_split_helpers.h"
#include "material/program/outgoing_direction.h"

namespace materialx_repairs {

namespace {

const std::string kCoatSplit = "prism_coat_reflection_split";
const std::string kCoatExponent = "prism_coat_exponent";
const std::string kCoatAttenuation = "prism_coat_attenuation";
const std::string kCoatAlbedo = "prism_coat_albedo";
const std::string kSpecularAlbedo = "prism_specular_albedo";
const std::string kSpecularAlbedoAnisotropic = "prism_specular_albedo_anisotropic";
const std::string kReflection = "prism_dielectric_reflection";
const std::string kReflectionSplit = "prism_dielectric_reflection_split";
const std::string kDielectricLayerSplit = "prism_dielectric_layer_split";
const std::string kSpecularSplit = "prism_specular_reflection_split";
const std::string kSpecularSplitMixed = "prism_specular_reflection_split_mixed";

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

bool IsCoated(const std::string& category)
{
    const std::string library = LibraryCategory(category);
    return library == "open_pbr_surface" || library == "standard_surface";
}

// The surface's coat: a node whose IOR is the coat IOR of the interface.
bool IsCoat(const MaterialX::NodePtr& node)
{
    auto ior = node->getInput("ior");
    if (!ior || !ior->hasInterfaceName()) return false;
    const std::string& name = ior->getInterfaceName();
    return name == "coat_ior" || name == "coat_IOR";
}

// Whether the program keeps the surface input `name` as a runtime argument
// (class compilation, a template's kept values): another material or an edit
// may bind a different value to it without a new compilation, so the graph's
// structure must not depend on its value.
bool KeptArgument(const std::string& name)
{
    return DocumentLoader::PruneKeep::all() || DocumentLoader::PruneKeep::kept(name);
}

// No thin film: no thickness input (the rough repair's helpers have none), or
// one that is (or resolves to) a folded constant 0.
bool WithoutThinFilm(const MaterialX::NodePtr& node, const MaterialX::NodePtr& instance)
{
    if (auto input = node->getInput("thinfilm_thickness")) return IsZero(FoldedConstant(input, instance));
    auto nodedef = node->getNodeDef();
    if (!nodedef || !nodedef->getActiveInput("thinfilm_thickness")) return true;
    return IsZero(ConstantOrDefault(node, "thinfilm_thickness"));
}

// A folded zero weight (coat_weight 0, the default): the layer is its base
// and stays the library's, as the layer split and rough repair leave it.
bool WithoutWeight(const MaterialX::NodePtr& node, const MaterialX::NodePtr& instance)
{
    auto input = node->getInput("weight");
    return input ? IsZero(FoldedConstant(input, instance)) : IsZero(ConstantOrDefault(node, "weight"));
}

bool IsReflectionLobe(const MaterialX::NodePtr& node)
{
    return node && node->getCategory() == "dielectric_bsdf" && node->getType() == "BSDF" &&
           ConstantOrDefault(node, "scatter_mode") == "R";
}

class CoatRewrite
{
public:
    CoatRewrite(MaterialX::GraphElementPtr graph, MaterialX::NodePtr instance, std::string prefix = "coat_layering_")
        : m_graph(std::move(graph)), m_instance(std::move(instance)), m_prefix(std::move(prefix)) {}

    // Rewrites the graph's coat; returns the coats rewritten (0 or 1).
    size_t run()
    {
        size_t count = 0;
        const std::vector<MaterialX::NodePtr> nodes = m_graph->getNodes();
        for (auto const& node : nodes) {
            if (!IsCoat(node) || !WithoutThinFilm(node, m_instance) || WithoutWeight(node, m_instance)) continue;
            const std::string& category = node->getCategory();
            if (category == kReflectionSplit) {
                // The rough repair's curve; the base attenuated by the lobe's
                // albedo instead of the library's curve in and out.
                Retype(node);
                node->removeInput("base_grazing_reflectivity");
                ScaleExponent(node);
                Attenuation(node);
                ++count;
            } else if (category == kReflection) {
                ScaleExponent(node);
                ++count;
            } else if (category == kDielectricLayerSplit) {
                Retype(node);
                node->removeInput("thinfilm_thickness");
                node->removeInput("thinfilm_ior");
                LibraryCurve(node);
                ScaleExponent(node);
                Attenuation(node);
                ++count;
            } else if (IsReflectionLobe(node)) {
                count += RewriteLobe(node);
            }
        }
        return count;
    }

protected:
    MaterialX::NodePtr Add(const std::string& category, const std::string& suffix, const std::string& type,
                           const std::string& nodedef)
    {
        auto node = m_graph->addNode(category, m_graph->createValidChildName(m_prefix + suffix), type);
        node->setNodeDefString(nodedef);
        return node;
    }

    void Retype(const MaterialX::NodePtr& node, const std::string& category = kCoatSplit)
    {
        EnsureHelper(m_graph->getDocument(), category);
        node->setCategory(category);
        node->setNodeDefString("ND_" + category);
    }

    // The exponent input (connected or a value, else the helper's 5) times
    // p(ior) / 5.
    void ScaleExponent(const MaterialX::NodePtr& node)
    {
        EnsureHelper(m_graph->getDocument(), kCoatExponent);
        auto scaled = Add(kCoatExponent, "exponent", "float", "ND_" + kCoatExponent);
        if (auto exponent = node->getInput("exponent")) scaled->addInput("exponent", "float")->copyContentFrom(exponent);
        else scaled->setInputValue("exponent", 5.0f);
        Feed(scaled, "ior", node, "ior");
        Connect(node, "exponent", "float", scaled);
    }

    // The base attenuated by the lobe's albedo at k1: the coat's measured
    // one (prism_coat_albedo, from the lobe's curve and roughness), or
    // (`estimate`) the analytic estimate (prism_coat_attenuation).
    void Attenuation(const MaterialX::NodePtr& node, bool estimate = false)
    {
        const std::string& category = estimate ? kCoatAttenuation : kCoatAlbedo;
        EnsureHelper(m_graph->getDocument(), category);
        auto attenuation = Add(category, "attenuation", "float", "ND_" + category);
        for (const char* input : {"weight", "normal_reflectivity", "grazing_reflectivity", "exponent", "roughness",
                                  "normal"})
            CopyInput(attenuation, node, input);
        Connect(attenuation, "outgoing", "vector3", Outgoing());
        Connect(node, "attenuation", "float", attenuation);
    }

    MaterialX::NodePtr Outgoing()
    {
        if (m_outgoing) return m_outgoing;
        m_outgoing = Add("geompropvalue", "outgoing_direction", "vector3", "ND_geompropvalue_vector3");
        m_outgoing->setInputValue("geomprop", std::string(prism::kOutgoingDirectionName));
        m_outgoing->setInputValue("default", MaterialX::Vector3(0.0f));
        return m_outgoing;
    }

    // The library's curve of a lobe's IOR and roughness: normal reflectivity
    // F0 = ((ior - 1) / (ior + 1))^2, grazing reflectivity max(1 - average
    // roughness, 0) (0 where F0 is), exponent 5. Returns the grazing
    // reflectivity's node.
    MaterialX::NodePtr LibraryCurve(const MaterialX::NodePtr& node)
    {
        auto binary = [&](const std::string& category, const std::string& suffix, const MaterialX::NodePtr& in1,
                          float value1, const MaterialX::NodePtr& in2, float value2) {
            auto result = Add(category, suffix, "float", "ND_" + category + "_float");
            if (in1) Connect(result, "in1", "float", in1);
            else result->setInputValue("in1", value1);
            if (in2) Connect(result, "in2", "float", in2);
            else result->setInputValue("in2", value2);
            return result;
        };
        auto below = Add("subtract", "ior_minus_1", "float", "ND_subtract_float");
        Feed(below, "in1", node, "ior");
        below->setInputValue("in2", 1.0f);
        auto above = Add("add", "ior_plus_1", "float", "ND_add_float");
        Feed(above, "in1", node, "ior");
        above->setInputValue("in2", 1.0f);
        auto root = binary("divide", "r", below, 0.0f, above, 0.0f);
        auto f0 = binary("multiply", "f0", root, 0.0f, root, 0.0f);
        auto average = Add("dotproduct", "average", "float", "ND_dotproduct_vector2");
        Feed(average, "in1", node, "roughness");
        average->setInputValue("in2", MaterialX::Vector2(0.5f, 0.5f));
        auto rest = binary("subtract", "rest", nullptr, 1.0f, average, 0.0f);
        auto positive = binary("max", "rest_positive", rest, 0.0f, nullptr, 0.0f);
        auto grazing = Add("ifgreater", "grazing_reflectivity", "float", "ND_ifgreater_float");
        Connect(grazing, "value1", "float", f0);
        grazing->setInputValue("value2", 0.0f);
        Connect(grazing, "in1", "float", positive);
        grazing->setInputValue("in2", 0.0f);
        Connect(node, "normal_reflectivity", "float", f0);
        Connect(node, "grazing_reflectivity", "float", grazing);
        node->setInputValue("exponent", 5.0f);
        return grazing;
    }

    // A coat dielectric_bsdf the layer split and the rough repair left: over
    // a BSDF base, a split of probability 1/2; alone (a black base's), a
    // prism_dielectric_reflection.
    size_t RewriteLobe(const MaterialX::NodePtr& lobe)
    {
        size_t count = 0;
        MaterialX::NodePtr bare;
        for (auto const& port : lobe->getDownstreamPorts()) {
            auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
            if (!consumer) continue;
            const bool layerTop = consumer->getCategory() == "layer" && port->getName() == "top";
            if (layerTop) {
                auto base = Producer(consumer, "base");
                if (!base || base->getType() != "BSDF") continue;
                EnsureHelper(m_graph->getDocument(), kCoatSplit);
                auto split = Add(kCoatSplit, "split", "BSDF", "ND_" + kCoatSplit);
                for (const char* input : {"weight", "tint", "ior", "roughness", "normal", "tangent"})
                    Feed(split, input, lobe, input);
                CopyInput(split, consumer, "base");
                split->setInputValue("probability", 0.5f);
                LibraryCurve(split);
                ScaleExponent(split);
                Attenuation(split);
                RedirectConsumers(consumer->getDownstreamPorts(), split);
                m_graph->removeNode(consumer->getName());
                ++count;
                continue;
            }
            if (!bare) {
                EnsureHelper(m_graph->getDocument(), kReflection);
                bare = Add(kReflection, "reflection", "BSDF", "ND_" + kReflection);
                for (const char* input : {"weight", "tint", "ior", "roughness", "normal", "tangent"})
                    Feed(bare, input, lobe, input);
                LibraryCurve(bare);
                ScaleExponent(bare);
            }
            port->setNodeName(bare->getName());
            port->removeAttribute("output");
            ++count;
        }
        if (lobe->getDownstreamPorts().empty()) m_graph->removeNode(lobe->getName());
        return count ? 1 : 0;
    }

    MaterialX::GraphElementPtr m_graph;
    MaterialX::NodePtr m_instance;
    std::string m_prefix;
    MaterialX::NodePtr m_outgoing;
};

// Whether a BSDF only reflects, without transmission or a medium: diffuse
// and sheen lobes, and their mixes, sums, products and layers (anything else,
// subsurface, translucency, transmitting dielectrics, VDFs or an unknown
// node, is not).
bool IsOpaque(const MaterialX::NodePtr& node, int depth = 0)
{
    if (!node || node->getType() != "BSDF" || depth > 32) return false;
    const std::string& category = node->getCategory();
    if (category == "oren_nayar_diffuse_bsdf" || category == kOrenNayarCompensated ||
        category == "burley_diffuse_bsdf" || category == "sheen_bsdf")
        return true;
    if (category != "mix" && category != "add" && category != "multiply" && category != "layer") return false;
    for (auto const& input : node->getInputs()) {
        if (input->getType() == "VDF") return false;
        if (input->getType() != "BSDF") continue;
        if (input->hasNodeGraphString() || input->hasInterfaceName()) return false;
        if (!input->hasNodeName()) continue; // unconnected: black
        if (!IsOpaque(Producer(node, input->getName().c_str()), depth + 1)) return false;
    }
    return true;
}

// The opaque part of a specular layer's base: the base itself, or reached
// from it through mixes (the background first, which holds the diffuse lobe
// of both graphs), with the mixes on the way and the side taken at each
// (SpecularRewrite::FindOpaqueLeaf).
struct OpaqueLeaf {
    MaterialX::NodePtr node;
    std::vector<std::pair<MaterialX::NodePtr, std::string>> path;
};

// The specular layer (the reflection-only dielectric layer that is not the
// coat) of open_pbr_surface and standard_surface: its opaque base part
// attenuated by the lobe's albedo at k1, as the coat's base; the rest of the
// base (transmission, subsurface) keeps the library's curve layer.
class SpecularRewrite : public CoatRewrite
{
public:
    SpecularRewrite(MaterialX::GraphElementPtr graph, MaterialX::NodePtr instance)
        : CoatRewrite(std::move(graph), std::move(instance), "specular_layering_") {}

    size_t run()
    {
        // A layer over a mix of reflection lobes (the specular lobe and its
        // thin-film variant, where the layer split and the rough repair did
        // not distribute it) is distributed over the mix first, as the MDL
        // generator does, so each lobe takes the layer's base.
        for (auto const& node : m_graph->getNodes()) {
            auto top = node->getCategory() == "layer" ? Producer(node, "top") : nullptr;
            if (top && top->getCategory() == "mix" && top->getType() == "BSDF" &&
                (IsReflectionLobe(Producer(top, "fg")) || IsReflectionLobe(Producer(top, "bg")))) {
                DistributeLayersOverMixes(m_graph);
                break;
            }
        }
        size_t count = 0;
        const std::vector<MaterialX::NodePtr> nodes = m_graph->getNodes();
        for (auto const& node : nodes) {
            if (IsCoat(node) || !m_graph->getNode(node->getName())) continue;
            const std::string& category = node->getCategory();
            if (category == kReflectionSplit) {
                // The rough repair's curves: the base part's grazing
                // reflectivity is already the library's.
                if (WithoutWeight(node, m_instance)) continue;
                OpaqueLeaf leaf;
                if (!FindOpaqueLeaf(Producer(node, "base"), leaf)) continue;
                Split(node, leaf, true);
                ++count;
            } else if (category == kDielectricLayerSplit) {
                if (!WithoutThinFilm(node, m_instance) || WithoutWeight(node, m_instance)) continue;
                OpaqueLeaf leaf;
                if (!FindOpaqueLeaf(Producer(node, "base"), leaf)) continue;
                node->removeInput("thinfilm_thickness");
                node->removeInput("thinfilm_ior");
                Connect(node, "base_grazing_reflectivity", "float", LibraryCurve(node));
                Split(node, leaf);
                ++count;
            } else if (category == "layer" && node->getType() == "BSDF") {
                auto lobe = Producer(node, "top");
                if (!IsReflectionLobe(lobe) || IsCoat(lobe) || !WithoutThinFilm(lobe, m_instance) ||
                    WithoutWeight(lobe, m_instance))
                    continue;
                OpaqueLeaf leaf;
                if (!FindOpaqueLeaf(Producer(node, "base"), leaf)) continue;
                auto split = Add(kSpecularSplit, "split", "BSDF", "ND_" + kSpecularSplit);
                for (const char* input : {"weight", "tint", "ior", "roughness", "normal", "tangent"})
                    Feed(split, input, lobe, input);
                CopyInput(split, node, "base");
                split->setInputValue("probability", 0.5f);
                Connect(split, "base_grazing_reflectivity", "float", LibraryCurve(split));
                RedirectConsumers(node->getDownstreamPorts(), split);
                m_graph->removeNode(node->getName());
                if (lobe->getDownstreamPorts().empty()) m_graph->removeNode(lobe->getName());
                Split(split, leaf);
                ++count;
            }
        }
        return count;
    }

private:
    bool FindOpaqueLeaf(const MaterialX::NodePtr& node, OpaqueLeaf& leaf, int depth = 0)
    {
        if (!node || depth > 32) return false;
        if (IsOpaque(node)) {
            leaf.node = node;
            return true;
        }
        MaterialX::NodePtr mix = node;
        if (node->getCategory() == "layer" && node->getType() == "BSDF") {
            auto top = Producer(node, "top"), base = Producer(node, "base");
            if (!IsOpaque(top) || !base || base->getCategory() != "mix" || base->getType() != "BSDF") return false;
            mix = DistributeOverBase(node, top, base);
        }
        if (mix->getCategory() != "mix" || mix->getType() != "BSDF") return false;
        for (const char* side : {"bg", "fg"}) {
            leaf.path.emplace_back(mix, side);
            if (FindOpaqueLeaf(Producer(mix, side), leaf, depth + 1)) return true;
            leaf.path.pop_back();
        }
        return false;
    }

    // A layer of an opaque top over a mix (standard_surface's sheen over its
    // subsurface mix) as the mix of the top layered over each side:
    // layer(S, mix(X, D, s)) = mix(layer(S, X), layer(S, D), s), exact as the
    // top layers its base affinely and the mix weights sum to 1. Class
    // compilation keeps the mix that pruning removes from a folded program,
    // where the base is layer(S, D): both find the same opaque part.
    MaterialX::NodePtr DistributeOverBase(const MaterialX::NodePtr& layer, const MaterialX::NodePtr& top,
                                          const MaterialX::NodePtr& base)
    {
        auto mix = Add("mix", "layer_mix", "BSDF", "ND_mix_bsdf");
        CopyInput(mix, base, "mix");
        for (const char* side : {"fg", "bg"}) {
            MaterialX::NodePtr partTop = top;
            if (std::string(side) == "fg") {
                partTop = m_graph->addNode(top->getCategory(), m_graph->createValidChildName(top->getName() + "_fg"),
                                           top->getType());
                partTop->copyContentFrom(top);
            }
            auto part = Add("layer", std::string("layer_") + side, "BSDF", "ND_layer_bsdf");
            Connect(part, "top", "BSDF", partTop);
            CopyInput(part, base, side, "base");
            Connect(mix, side, "BSDF", part);
        }
        RedirectConsumers(layer->getDownstreamPorts(), mix);
        m_graph->removeNode(layer->getName());
        if (base->getDownstreamPorts().empty()) m_graph->removeNode(base->getName());
        return mix;
    }

    // `node` (a split with the lobe's curve, base_grazing_reflectivity and
    // base) as a specular split: over the leaf alone, or over the leaf and
    // the rest of the base. `measured`: the lobe has the rough repair's
    // curve, whose albedo is tabulated.
    void Split(const MaterialX::NodePtr& node, const OpaqueLeaf& leaf, bool measured = false)
    {
        if (leaf.path.empty()) {
            Retype(node, kSpecularSplit);
            CopyInput(node, node, "base", "diffuse");
            node->removeInput("base");
            node->removeInput("base_grazing_reflectivity");
        } else {
            Retype(node, kSpecularSplitMixed);
            CopyInput(node, node, "base", "substrate");
            MaterialX::NodePtr share;
            Connect(node, "base", "BSDF", Rest(leaf, share));
            Connect(node, "diffuse", "BSDF", leaf.node);
            Connect(node, "diffuse_share", "float", share);
        }
        if (measured) MeasuredAttenuation(node);
        else Attenuation(node, true);
    }

    // The base attenuated by the lobe's measured albedo at k1
    // (prism_specular_albedo: the rough-dielectric-reflection curve over
    // libbsdf's GGX lobe depends on F0 and alpha alone). A lobe whose
    // anisotropy is not a folded 0 is looked up at its roughness along k1
    // (prism_specular_albedo_anisotropic, which needs the lobe's tangent);
    // isotropic ones keep the average roughness's node.
    void MeasuredAttenuation(const MaterialX::NodePtr& node)
    {
        const std::string& category = Isotropic() ? kSpecularAlbedo : kSpecularAlbedoAnisotropic;
        EnsureHelper(m_graph->getDocument(), category);
        auto attenuation = Add(category, "attenuation", "float", "ND_" + category);
        for (const char* input : {"weight", "ior", "roughness", "normal"}) CopyInput(attenuation, node, input);
        if (category == kSpecularAlbedoAnisotropic) CopyInput(attenuation, node, "tangent");
        Connect(attenuation, "outgoing", "vector3", Outgoing());
        Connect(node, "attenuation", "float", attenuation);
    }

    // Whether the surface's specular anisotropy is a folded 0 (the default):
    // not an input a template keeps as a runtime argument, nor connected.
    bool Isotropic() const
    {
        // The instance is a private copy here (its category the draft's), so
        // the surface is told by its declaration.
        auto nodedef = m_instance->getNodeDef();
        const std::string name = nodedef && nodedef->getActiveInput("specular_roughness_anisotropy")
                                     ? "specular_roughness_anisotropy"
                                     : "specular_anisotropy";
        return !KeptArgument(name) && IsZero(ConstantOrDefault(m_instance, name));
    }

    // The rest of the base without the leaf, normalized to 1, and the leaf's
    // share of the base. Going up the path, level k's sibling (the side not
    // toward the leaf) has weight s_k and the leaf share below is L_k =
    // (1 - s_k) L_(k+1); the rest of level k's subtree is
    //     R_k = mix(fg: sibling_k, bg: R_(k+1), mix: s_k / (1 - L_k)),
    // the deepest one the sibling alone (its bg left black, of weight 0).
    // The base is L_0 leaf + (1 - L_0) R_0.
    MaterialX::NodePtr Rest(const OpaqueLeaf& leaf, MaterialX::NodePtr& share)
    {
        MaterialX::NodePtr rest, below;
        auto binary = [&](const std::string& category, const std::string& suffix, const MaterialX::NodePtr& in1,
                          float value1, const MaterialX::NodePtr& in2, float value2) {
            auto result = Add(category, suffix, "float", "ND_" + category + "_float");
            if (in1) Connect(result, "in1", "float", in1);
            else result->setInputValue("in1", value1);
            if (in2) Connect(result, "in2", "float", in2);
            else result->setInputValue("in2", value2);
            return result;
        };
        for (auto it = leaf.path.rbegin(); it != leaf.path.rend(); ++it) {
            auto const& [mix, side] = *it;
            const std::string sibling = side == "bg" ? "fg" : "bg";
            // mx_mix_bsdf weighs fg by saturate(mix), bg by the rest.
            auto weight = Add("clamp", "share_mix", "float", "ND_clamp_float");
            Feed(weight, "in", mix, "mix");
            weight->setInputValue("low", 0.0f);
            weight->setInputValue("high", 1.0f);
            auto complement = binary("subtract", "share_complement", nullptr, 1.0f, weight, 0.0f);
            const MaterialX::NodePtr s = sibling == "fg" ? weight : complement;
            const MaterialX::NodePtr keep = sibling == "fg" ? complement : weight;
            auto level = below ? binary("multiply", "share", keep, 0.0f, below, 0.0f) : keep;
            auto others = binary("subtract", "rest_share", nullptr, 1.0f, level, 0.0f);
            auto denominator = binary("max", "rest_share_positive", others, 0.0f, nullptr, 1.0e-6f);
            auto part = m_graph->addNode("mix", m_graph->createValidChildName(mix->getName() + "_specular_rest"),
                                         "BSDF");
            part->setNodeDefString("ND_mix_bsdf");
            CopyInput(part, mix, sibling, "fg");
            if (rest) Connect(part, "bg", "BSDF", rest);
            Connect(part, "mix", "float", binary("divide", "rest_weight", s, 0.0f, denominator, 0.0f));
            rest = part;
            below = level;
        }
        share = below;
        return rest;
    }
};

bool HasCoat(const MaterialX::GraphElementPtr& graph)
{
    for (auto const& node : graph->getNodes())
        if (IsCoat(node) && node->getType() == "BSDF") return true;
    return false;
}

bool AtLeastOne(const std::string& value)
{
    try { return !value.empty() && std::stod(value) >= 1.0; } catch (...) { return false; }
}

class DarkeningRewrite
{
public:
    DarkeningRewrite(MaterialX::GraphElementPtr graph, MaterialX::NodePtr instance)
        : m_graph(std::move(graph)), m_instance(std::move(instance)) {}

    // Feeds the darkening factor K = lerp(K_s, K_r, r_b); false when the
    // graph keeps the library's K (see the header).
    bool run()
    {
        auto kr = m_graph->getNode("Kcoat");
        auto factor = m_graph->getNode("coat_weight_times_coat_darkening");
        auto specularF0 = m_graph->getNode("scaled_specular_F0_clamped");
        if (!kr || !factor) return false;
        // Pruning removes xi_s F_s only with the dielectric reflection it
        // feeds: under a folded metal (r_b = r whatever r_d), or when the
        // reflection's IOR folds to 1 (unit-ior: xi_s F_s = 0, as for
        // specular_weight 0 or a specular IOR equal to the coat's), where
        // r_d = 1. A kept base_metalness still mixes r_b between r_d and r.
        const bool metal = IsOne(Folded("base_metalness"));
        const bool unscaled = !specularF0 || IsZero(Folded("specular_weight"));
        const std::vector<MaterialX::PortElementPtr> consumers = kr->getDownstreamPorts();
        if (consumers.empty()) return false;
        for (const char* input : {"in1", "in2"})
            if (auto port = factor->getInput(input); port && port->hasInterfaceName() &&
                                                     IsZero(Folded(port->getInterfaceName())))
                return false;
        if (AtLeastOne(Folded("specular_roughness")) ||
            (IsZero(Folded("base_metalness")) && unscaled))
            return false;
        auto ks = SmoothBaseK();
        if (!ks) return false;
        // r_d = lerp(1, r, xi_s F_s), r_b = lerp(r_d, r, M), K = lerp(K_s, K_r, r_b).
        auto k = Add("mix", "K", "float", "ND_mix_float");
        Connect(k, "bg", "float", ks);
        Connect(k, "fg", "float", kr);
        if (metal) {
            Interface(k, "mix", "float", "specular_roughness");
        } else {
            auto rb = Add("mix", "r_b", "float", "ND_mix_float");
            if (specularF0) {
                auto rd = Add("mix", "r_d", "float", "ND_mix_float");
                rd->setInputValue("bg", 1.0f);
                Interface(rd, "fg", "float", "specular_roughness");
                Connect(rd, "mix", "float", specularF0);
                Connect(rb, "bg", "float", rd);
            } else {
                rb->setInputValue("bg", 1.0f);
            }
            Interface(rb, "fg", "float", "specular_roughness");
            Interface(rb, "mix", "float", "base_metalness");
            Connect(k, "mix", "float", rb);
        }
        auto clamped = Add("clamp", "K_clamped", "float", "ND_clamp_float");
        Connect(clamped, "in", "float", k);
        clamped->setInputValue("low", 0.0f);
        clamped->setInputValue("high", 0.9999f);
        RedirectConsumers(consumers, clamped);
        // E_b in [0, 1] where it multiplies K.
        for (auto const& port : consumers) {
            auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
            if (!consumer || consumer->getType() != "color3") continue;
            for (auto const& input : consumer->getInputs()) {
                if (input->getName() == port->getName() || input->getType() != "color3") continue;
                auto ebase = Add("clamp", "E_base_clamped", "color3", "ND_clamp_color3FA");
                ebase->addInput("in", "color3")->copyContentFrom(input);
                ebase->setInputValue("low", 0.0f);
                ebase->setInputValue("high", 1.0f);
                Connect(consumer, input->getName(), "color3", ebase);
            }
        }
        return true;
    }

private:
    MaterialX::NodePtr Add(const std::string& category, const std::string& suffix, const std::string& type,
                           const std::string& nodedef)
    {
        auto node = m_graph->addNode(category, m_graph->createValidChildName("coat_darkening_" + suffix), type);
        node->setNodeDefString(nodedef);
        return node;
    }

    // The surface input's constant, empty where the program keeps it as a
    // runtime argument (class compilation, a template's kept values: another
    // value may be bound to it without a new compilation).
    std::string Folded(const std::string& name) const
    {
        if (KeptArgument(name)) return {};
        return ConstantOrDefault(m_instance, name);
    }

    static void Interface(const MaterialX::NodePtr& to, const std::string& name, const std::string& type,
                          const std::string& interfaceName)
    {
        auto input = to->addInput(name, type);
        input->setInterfaceName(interfaceName);
    }

    // K_s: the coat lobe's albedo at k1, as the coat-layering repair's
    // attenuation measures it, at weight 1; without it, the library's
    // smooth curve from the coat's F0.
    MaterialX::NodePtr SmoothBaseK()
    {
        EnsureHelper(m_graph->getDocument(), kCoatAttenuation);
        for (auto const& node : m_graph->getNodes()) {
            if (node->getCategory() != kCoatAlbedo || !FeedsCoat(node)) continue;
            EnsureHelper(m_graph->getDocument(), kCoatAlbedo);
            auto ks = Add(kCoatAlbedo, "K_s", "float", "ND_" + kCoatAlbedo);
            for (auto const& input : node->getInputs())
                if (input->getName() != "weight") ks->addInput(input->getName(), input->getType())->copyContentFrom(input);
            ks->setInputValue("weight", 1.0f);
            return ks;
        }
        auto f0 = m_graph->getNode("coat_ior_to_F0");
        MaterialX::NodePtr coat;
        for (auto const& node : m_graph->getNodes())
            if (IsCoat(node) && node->getType() == "BSDF") coat = node;
        if (!f0 || !coat) return nullptr;
        auto ks = Add(kCoatAttenuation, "K_s", "float", "ND_" + kCoatAttenuation);
        Connect(ks, "normal_reflectivity", "float", f0);
        ks->setInputValue("grazing_reflectivity", 1.0f);
        ks->setInputValue("exponent", 5.0f);
        ks->setInputValue("roughness", MaterialX::Vector2(0.0f));
        Feed(ks, "normal", coat, "normal");
        auto outgoing = Add("geompropvalue", "outgoing_direction", "vector3", "ND_geompropvalue_vector3");
        outgoing->setInputValue("geomprop", std::string(prism::kOutgoingDirectionName));
        outgoing->setInputValue("default", MaterialX::Vector3(0.0f));
        Connect(ks, "outgoing", "vector3", outgoing);
        return ks;
    }

    // Whether an attenuation is the coat's (the specular layer has one too).
    static bool FeedsCoat(const MaterialX::NodePtr& attenuation)
    {
        for (auto const& port : attenuation->getDownstreamPorts()) {
            auto consumer = port->getParent() ? port->getParent()->asA<MaterialX::Node>() : nullptr;
            if (consumer && IsCoat(consumer)) return true;
        }
        return false;
    }

    MaterialX::GraphElementPtr m_graph;
    MaterialX::NodePtr m_instance;
};

bool HasSpecularLayer(const MaterialX::GraphElementPtr& graph)
{
    for (auto const& node : graph->getNodes()) {
        if (IsCoat(node)) continue;
        const std::string& category = node->getCategory();
        if (category == kReflectionSplit || category == kDielectricLayerSplit) return true;
        if (category != "layer") continue;
        auto top = Producer(node, "top");
        if (IsReflectionLobe(top) || (top && top->getCategory() == "mix" && top->getType() == "BSDF")) return true;
    }
    return false;
}

} // namespace

void LayerCoatsBySpecification(const MaterialX::DocumentPtr& doc)
{
    size_t total = 0;
    std::vector<MaterialX::NodePtr> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node || !IsCoated(node->getCategory())) continue;
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        nodes.push_back(node);
    }
    for (auto const& node : nodes) {
        auto implementation = node->getImplementation("genmdl");
        auto graph = implementation ? implementation->asA<MaterialX::NodeGraph>() : nullptr;
        if (!graph || !HasCoat(graph)) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        const size_t count = CoatRewrite(clone.graph, node).run();
        const std::string name = node->getNamePath();
        FinishPrivateGraph(node, clone, count > 0);
        total += count;
        if (VerboseMdl() && count) std::cout << "[MaterialX] " << name << ": coat layered by the specification\n";
    }
    if (VerboseMdl() && total) std::cout << "[MaterialX] " << total << " coat(s) layered by the specification\n";
}

void LayerSpecularBySpecification(const MaterialX::DocumentPtr& doc)
{
    size_t total = 0;
    std::vector<MaterialX::NodePtr> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node || !IsCoated(node->getCategory())) continue;
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        nodes.push_back(node);
    }
    for (auto const& node : nodes) {
        auto implementation = node->getImplementation("genmdl");
        auto graph = implementation ? implementation->asA<MaterialX::NodeGraph>() : nullptr;
        if (!graph || !HasSpecularLayer(graph)) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        const size_t count = SpecularRewrite(clone.graph, node).run();
        const std::string name = node->getNamePath();
        FinishPrivateGraph(node, clone, count > 0);
        total += count;
        if (VerboseMdl() && count) std::cout << "[MaterialX] " << name << ": specular layered by the specification\n";
    }
    if (VerboseMdl() && total) std::cout << "[MaterialX] " << total << " specular layer(s) layered by the specification\n";
}

void DarkenCoatsBySpecification(const MaterialX::DocumentPtr& doc)
{
    std::vector<MaterialX::NodePtr> nodes;
    for (auto element : doc->traverseTree()) {
        auto node = element->asA<MaterialX::Node>();
        if (!node || LibraryCategory(node->getCategory()) != "open_pbr_surface") continue;
        auto parent = node->getParent() ? node->getParent()->asA<MaterialX::NodeGraph>() : nullptr;
        if (parent && parent->hasNodeDefString()) continue;
        nodes.push_back(node);
    }
    for (auto const& node : nodes) {
        auto implementation = node->getImplementation("genmdl");
        auto graph = implementation ? implementation->asA<MaterialX::NodeGraph>() : nullptr;
        if (!graph || !graph->getNode("Kcoat")) continue;
        PrivateGraph clone = ClonePrivateGraph(node);
        if (!clone) continue;
        const bool repaired = DarkeningRewrite(clone.graph, node).run();
        const std::string name = node->getNamePath();
        FinishPrivateGraph(node, clone, repaired);
        if (VerboseMdl() && repaired) std::cout << "[MaterialX] " << name << ": coat darkening by the specification\n";
    }
}

} // namespace materialx_repairs
