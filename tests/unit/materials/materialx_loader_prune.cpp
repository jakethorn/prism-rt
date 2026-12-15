// The pruning after DocumentLoader's repairs (repairs/prune.cpp): a surface's
// constant inputs remove the branches they disable from a private copy of its
// graph; connected, animated (time-driven) and kept inputs, and values that
// enable the branch, leave them. Each rule is tested on its own. Against
// MaterialX's own library; skipped without it.

#include "material/materialx/loader.h"
#include "material/materialx/repairs/repairs.h"
#include "material/materialx/tangent_rules.h"
#include <MaterialXCore/Node.h>
#include <MaterialXFormat/Util.h>
#include <MaterialXFormat/XmlIo.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

MaterialX::DocumentPtr gLibrary;

using Rules = DocumentLoader::PruneRules;

// Loads a document with `rules` (default: none, so a test applies its rule itself).
MaterialX::DocumentPtr Load(const std::string& name, const std::string& body, const Rules& rules = Rules::None())
{
    const auto path = std::filesystem::current_path() / ("prune_" + name + ".mtlx");
    {
        std::ofstream out(path);
        out << "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" << body << "</materialx>\n";
    }
    DocumentLoader loader(gLibrary, false, false);
    loader.setPruneRules(rules);
    // The layer split, the rough dielectric reflection, the coat layering and darkening and the
    // specular layering (tested on their own) rewrite the graphs these checks inspect.
    loader.setRepairs(MaterialXRepairs::Parse(
        "-layer-split,-rough-dielectric-reflection,-coat-layering,-coat-darkening,-specular-layering"));
    auto doc = loader.load(path.string());
    std::filesystem::remove(path);
    require(bool(doc), name + ": load failed");
    return doc;
}

// The nodes of `surface`'s genmdl graph.
std::vector<std::string> GraphNodes(const MaterialX::DocumentPtr& doc, const std::string& surface)
{
    std::string errors;
    require(doc->validate(&errors), "invalid document: " + errors);
    auto node = doc->getNode(surface);
    require(bool(node), "no node " + surface);
    auto graph = node->getImplementation("genmdl");
    require(graph && graph->isA<MaterialX::NodeGraph>(), surface + " has no genmdl graph");
    std::vector<std::string> names;
    for (auto const& n : graph->asA<MaterialX::NodeGraph>()->getNodes()) names.push_back(n->getName());
    return names;
}

// The nodes of `surface`'s graph after pruning with `spec` (a PRISM_MATERIALX_PRUNE value).
std::vector<std::string> Pruned(const MaterialX::DocumentPtr& doc, const std::string& surface, const std::string& spec)
{
    materialx_repairs::PruneConstantBranches(doc, Rules::Parse(spec));
    return GraphNodes(doc, surface);
}

bool Has(const std::vector<std::string>& names, const std::string& name)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

std::string Surface(const std::string& name, const std::string& inputs, const std::string& category = "open_pbr_surface")
{
    return "  <" + category + " name=\"" + name + "\" type=\"surfaceshader\">\n" + inputs + "  </" + category + ">\n";
}

std::string Input(const std::string& name, const std::string& value)
{
    return "    <input name=\"" + name + "\" type=\"float\" value=\"" + value + "\" />\n";
}

// An input connected to another node (a constant node: data, not structure).
std::string Connected(const std::string& name)
{
    return "    <input name=\"" + name + "\" type=\"float\" nodename=\"c\" />\n";
}
const std::string kConstantNode = R"(  <constant name="c" type="float">
    <input name="value" type="float" value="0" />
  </constant>
)";

// An input driven by the scene time (an animated value).
std::string Animated(const std::string& name)
{
    return "    <input name=\"" + name + "\" type=\"float\" nodename=\"t\" />\n";
}
const std::string kTimeNode = R"(  <time name="t" type="float" />
)";

// A coat colour that is not white, so only a zero coat weight makes the coat
// attenuation white.
const std::string kPlastic = R"(    <input name="base_color" type="color3" value="0.5, 0.4, 0.3" />
    <input name="coat_color" type="color3" value="0.8, 0.7, 0.6" />
)";

// One rule: pruned when `input` is the constant `off`, kept when it is `on`,
// connected, animated or kept (a template value), and kept when the rule is off.
void CheckRule(const std::string& rule, const std::string& spec, const std::string& input, const std::string& off,
               const std::string& on, const std::string& node)
{
    const std::string what = rule + " (" + input + "): ";
    require(!Has(Pruned(Load(rule + "_off", Surface("S", kPlastic + Input(input, off))), "S", spec), node),
            what + "a disabling constant kept " + node);
    require(Has(Pruned(Load(rule + "_rule_off", Surface("S", kPlastic + Input(input, off))), "S",
                       spec + ",-" + rule),
                node),
            what + "the rule disabled still pruned " + node);
    require(Has(Pruned(Load(rule + "_on", Surface("S", kPlastic + Input(input, on))), "S", spec), node),
            what + "an enabling constant lost " + node);
    require(Has(Pruned(Load(rule + "_connected", kConstantNode + Surface("S", kPlastic + Connected(input))), "S", spec),
                node),
            what + "a connected input lost " + node);
    require(Has(Pruned(Load(rule + "_animated", kTimeNode + Surface("S", kPlastic + Animated(input))), "S", spec), node),
            what + "an animated input lost " + node);
    {
        DocumentLoader::PruneKeep keep({input});
        require(Has(Pruned(Load(rule + "_kept", Surface("S", kPlastic + Input(input, off))), "S", spec), node),
                what + "a kept input lost " + node);
    }
}

void Parsing()
{
    const Rules defaults;
    require(defaults.mix && defaults.sheen && defaults.unitIor && defaults.multiply && !defaults.layer && !defaults.log,
            "the default rules are not mix, sheen, unit-ior and multiply");
    const Rules empty = Rules::Parse("");
    require(empty.mix && empty.sheen && empty.unitIor && empty.multiply && !empty.layer, "an empty value is not the default");
    for (const char* off : {"0", "off", "none"}) require(!Rules::Parse(off).any(), std::string(off) + " leaves a rule on");
    const Rules all = Rules::Parse("all");
    require(all.mix && all.sheen && all.unitIor && all.multiply && all.layer, "all leaves a rule off");
    const Rules layer = Rules::Parse("+layer");
    require(layer.layer && layer.mix && layer.sheen && layer.unitIor && layer.multiply, "+layer is not the default plus layer");
    const Rules noMix = Rules::Parse("-mix,log");
    require(!noMix.mix && noMix.sheen && noMix.log, "-mix,log");
    const Rules only = Rules::Parse("none,sheen");
    require(only.sheen && !only.mix && !only.multiply && !only.unitIor && !only.layer, "none,sheen");
    require(Rules::Parse("1").mix && !Rules::Parse("1").layer, "1 is not the default");
}

void Rules_()
{
    // mix: a constant metalness 0 keeps the dielectric side only.
    CheckRule("mix", "none,mix", "base_metalness", "0", "0.5", "metal_bsdf");
    // ... and transmission 0 the opaque base.
    CheckRule("mix", "none,mix", "transmission_weight", "0", "0.5", "dielectric_transmission");
    // sheen: fuzz weight 0.
    CheckRule("sheen", "none,sheen", "fuzz_weight", "0", "0.5", "fuzz_bsdf");
    // multiply: coat weight 0 makes the coat attenuation white.
    CheckRule("multiply", "none,multiply", "coat_weight", "0", "0.5", "coat_substrate_attenuated");
    // unit-ior: specular weight 0 makes the dielectric reflection's IOR
    // exactly 1 (its thin-film mix goes with mix).
    CheckRule("unit-ior", "none,mix,unit-ior", "specular_weight", "0", "0.5", "dielectric_reflection");
    // layer (opt-in): coat weight 0.
    CheckRule("layer", "none,layer", "coat_weight", "0", "0.5", "coat_bsdf");

    // unit-ior needs the IOR exactly 1.
    require(Has(Pruned(Load("ior_near_1", Surface("S", kPlastic + Input("specular_weight", "0.001"))), "S",
                       "none,mix,unit-ior"),
                "dielectric_reflection"),
            "unit-ior pruned a reflection of IOR above 1");

    // gltf_pbr: a black sheen colour gives the sheen weight 0 (its
    // normalised colour is NaN, so MDL never folds it away).
    const std::string gltf = R"(    <input name="base_color" type="color3" value="0.5, 0.4, 0.3" />
)";
    require(!Has(Pruned(Load("gltf_sheen", Surface("S", gltf, "gltf_pbr")), "S", "none,sheen"), "sheen_bsdf"),
            "gltf_pbr: a black sheen kept its lobe");
    require(Has(Pruned(Load("gltf_sheen_on",
                            Surface("S", gltf + R"(    <input name="sheen_color" type="color3" value="0.5, 0.5, 0.5" />
)",
                                    "gltf_pbr")),
                       "S", "none,sheen"),
                "sheen_bsdf"),
            "gltf_pbr: a sheen colour lost its lobe");
}

void Defaults()
{
    // load() prunes with the default rules: no metal, fuzz or transmission
    // left, the zero-weight coat kept (layer is opt-in).
    auto names = GraphNodes(Load("default", Surface("S", kPlastic), Rules{}), "S");
    require(!Has(names, "metal_bsdf") && !Has(names, "fuzz_bsdf") && !Has(names, "dielectric_transmission") &&
                !Has(names, "subsurface_bsdf"),
            "the default rules keep a disabled lobe");
    require(Has(names, "coat_bsdf"), "the default rules pruned the coat (layer is opt-in)");
    require(Has(names, "dielectric_reflection") && Has(names, "diffuse_bsdf"), "the default rules lost a lobe");

    // multiply is a default rule: the zero-weight coat's attenuation goes.
    require(!Has(names, "coat_substrate_attenuated"), "the default rules kept the white coat attenuation");
    // The defaults apply to every program, class-compiled ones (glTF, OBJ,
    // Scene API) too: the same as naming the four rules.
    const auto named = GraphNodes(
        Load("default_named", Surface("S", kPlastic), Rules::Parse("none,mix,sheen,multiply,unit-ior")), "S");
    require(named == names, "the default rules differ from mix, sheen, multiply and unit-ior");

    // Off: the library's graph, untouched.
    auto doc = Load("off", Surface("S", kPlastic), Rules::None());
    require(doc->getNode("S")->getCategory() == "open_pbr_surface", "PRISM_MATERIALX_PRUNE=0 still pruned");

    // Class compilation (every input a runtime argument): nothing pruned.
    {
        DocumentLoader::PruneKeep keep({}, true);
        doc = Load("class", Surface("S", kPlastic), Rules{});
        require(doc->getNode("S")->getCategory() == "open_pbr_surface", "class compilation pruned");
    }

    // Surfaces with the same pruned graph share one definition, which names
    // the library definition it copies (tangent_rules.h reads it).
    doc = Load("shared",
               Surface("A", kPlastic) + Surface("B", R"(    <input name="base_color" type="color3" value="0.1, 0.2, 0.3" />
)"),
               Rules{});
    const auto category = doc->getNode("A")->getCategory();
    require(category == doc->getNode("B")->getCategory() && category.rfind("prism_open_pbr_surface_", 0) == 0,
            "equal pruned graphs do not share a definition");
    doc = Load("gltf_marked", Surface("S", R"(    <input name="metallic" type="float" value="0" />
)", "gltf_pbr"),
               Rules{});
    auto def = doc->getNode("S")->getNodeDef();
    require(def && def->getAttribute(DocumentLoader::kPrunedFromAttribute) == "ND_gltf_pbr_surfaceshader",
            "a pruned gltf_pbr does not name its library definition");
    // A pruned copy reads the tangent frame where its library definition
    // does: free here, as the unpruned surfaces are.
    std::string why;
    require(prism::materialx::tangent::FreeDocument(*doc, &why), "a pruned gltf_pbr reads the tangent frame: " + why);
    doc = Load("tangent_free", Surface("S", kPlastic), Rules{});
    require(doc->getNode("S")->getCategory() != "open_pbr_surface" &&
                prism::materialx::tangent::FreeDocument(*doc, &why),
            "a pruned open_pbr_surface reads the tangent frame: " + why);
    doc = Load("tangent_aniso", Surface("S", kPlastic + Input("specular_roughness_anisotropy", "0.5")), Rules{});
    require(!prism::materialx::tangent::FreeDocument(*doc), "a pruned anisotropic surface is free of the tangent frame");

    // On graphs a repair already rewrote (black bases): a valid document,
    // with a copy that names no library definition.
    doc = Load("repaired", Surface("A", Input("base", "0"), "standard_surface") +
                               Surface("B", Input("base_weight", "0")) +
                               Surface("C", Input("base_weight", "0") + Input("transmission_weight", "1")),
               Rules{});
    for (const char* name : {"A", "B", "C"}) {
        GraphNodes(doc, name);
        auto node = doc->getNode(name);
        require(node->getCategory().rfind("prism_", 0) == 0, std::string(name) + " was not pruned");
    }
    require(doc->getNode("A")->getNodeDef()->getAttribute(DocumentLoader::kPrunedFromAttribute).empty(),
            "a pruned copy of a repaired graph names a library definition");
}
} // namespace

int main()
{
#ifndef PRISM_TEST_MATERIALX_ROOT
    std::cout << "no MaterialX libraries\n";
    return 77;
#else
    try {
        const std::filesystem::path root = PRISM_TEST_MATERIALX_ROOT;
        if (!std::filesystem::exists(root / "libraries" / "bxdf" / "open_pbr_surface.mtlx")) {
            std::cout << "no MaterialX libraries at " << root.string() << "\n";
            return 77;
        }
        gLibrary = MaterialX::createDocument();
        MaterialX::loadLibraries({"libraries"}, MaterialX::FileSearchPath(root.string()), gLibrary);
        Parsing();
        Rules_();
        Defaults();
        std::cout << "materialx_loader_prune passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
#endif
}
