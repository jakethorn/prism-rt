// DocumentLoader replaces a dielectric layered over a base that is black by
// constants with its reflection lobe (MDL picks between a Fresnel layer and
// its base by the Fresnel weight alone, so nearly every sample of such a
// surface went to the base and was absorbed): standard_surface and
// open_pbr_surface without base, transmission, subsurface or sheen get a
// private graph without the layer. Against MaterialX's own library; skipped
// without it.

#include "material/materialx/loader.h"
#include <MaterialXCore/Node.h>
#include <MaterialXFormat/Util.h>
#include <MaterialXFormat/XmlIo.h>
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

MaterialX::DocumentPtr Load(const std::string& name, const std::string& body)
{
    const auto path = std::filesystem::current_path() / ("black_base_" + name + ".mtlx");
    { std::ofstream out(path); out << "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" << body << "</materialx>\n"; }
    DocumentLoader loader(gLibrary, false, false);
    // Checks the repair's graphs: no pruning (repairs/prune.cpp) on top.
    loader.setPruneRules(DocumentLoader::PruneRules::None());
    // The layer split, the rough dielectric reflection and the specular layering (tested on
    // their own) rewrite the layers these checks inspect.
    loader.setRepairs(MaterialXRepairs::Parse("-layer-split,-rough-dielectric-reflection,-specular-layering"));
    auto doc = loader.load(path.string());
    std::filesystem::remove(path);
    require(bool(doc), name + ": load failed");
    for (auto element : doc->traverseTree())
        if (auto node = element->asA<MaterialX::Node>())
            require(bool(node->getNodeDef()), name + ": no definition for " + node->getNamePath());
    return doc;
}

MaterialX::NodeGraphPtr Graph(const MaterialX::NodePtr& node)
{
    auto graph = node->getImplementation("genmdl");
    require(graph && graph->isA<MaterialX::NodeGraph>(), node->getName() + " has no genmdl graph");
    return graph->asA<MaterialX::NodeGraph>();
}

void StandardSurface()
{
    auto doc = Load("standard_surface", R"(
  <standard_surface name="NoBase" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="specular_roughness" type="float" value="0.35" />
  </standard_surface>
  <standard_surface name="BlackColor" type="surfaceshader">
    <input name="base_color" type="color3" value="0, 0, 0" />
  </standard_surface>
  <standard_surface name="Dark" type="surfaceshader">
    <input name="base_color" type="color3" value="0.02, 0.02, 0.02" />
  </standard_surface>
  <standard_surface name="Glass" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="transmission" type="float" value="1" />
  </standard_surface>
  <standard_surface name="Subsurface" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="subsurface" type="float" value="0.5" />
  </standard_surface>
  <standard_surface name="Sheen" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="sheen" type="float" value="1" />
  </standard_surface>
  <constant name="Weight" type="float">
    <input name="value" type="float" value="0" />
  </constant>
  <standard_surface name="Bound" type="surfaceshader">
    <input name="base" type="float" nodename="Weight" />
  </standard_surface>
)");
    for (const char* name : {"NoBase", "BlackColor"}) {
        auto node = doc->getNode(name);
        require(node->getCategory().rfind("prism_standard_surface_", 0) == 0,
                std::string("standard_surface: ") + name + " uses a private graph");
        auto graph = Graph(node);
        require(!graph->getNode("specular_layer") && graph->getNode("specular_bsdf"),
                std::string("standard_surface: ") + name + " keeps the reflection lobe without its layer");
        require(!graph->getNode("diffuse_bsdf") && !graph->getNode("transmission_bsdf"),
                std::string("standard_surface: ") + name + "'s base lobes are gone");
        require(graph->getNode("metalness_mix")->getInput("bg")->getNodeName() == "specular_bsdf",
                std::string("standard_surface: ") + name + "'s lobe feeds the metal mix");
    }
    require(doc->getNode("NoBase")->getCategory() == doc->getNode("BlackColor")->getCategory(),
            "standard_surface: one graph for the repair");
    // Dark, transmissive, subsurface, sheen or bound bases keep the layer.
    for (const char* name : {"Dark", "Glass", "Subsurface", "Sheen", "Bound"})
        require(Graph(doc->getNode(name))->getNode("specular_layer") != nullptr,
                std::string("standard_surface: ") + name + " keeps its layer");
}

void OpenPbr()
{
    auto doc = Load("open_pbr", R"(
  <open_pbr_surface name="NoBase" type="surfaceshader">
    <input name="base_weight" type="float" value="0" />
  </open_pbr_surface>
  <open_pbr_surface name="Default" type="surfaceshader" />
  <open_pbr_surface name="Glass" type="surfaceshader">
    <input name="base_weight" type="float" value="0" />
    <input name="transmission_weight" type="float" value="1" />
  </open_pbr_surface>
  <open_pbr_surface name="ThinWalled" type="surfaceshader">
    <input name="base_weight" type="float" value="0" />
    <input name="geometry_thin_walled" type="boolean" value="true" />
  </open_pbr_surface>
)");
    auto graph = Graph(doc->getNode("NoBase"));
    require(!graph->getNode("dielectric_base") && graph->getNode("dielectric_reflection") &&
                !graph->getNode("diffuse_bsdf"),
            "open_pbr: the black base and its layer are gone");
    require(graph->getNode("base_substrate")->getInput("bg")->getNodeName() == "dielectric_reflection_tf_mix",
            "open_pbr: the reflection lobe feeds the metal mix");
    for (const char* name : {"Default", "Glass"})
        require(Graph(doc->getNode(name))->getNode("dielectric_base") != nullptr ||
                    doc->getNode(name)->getCategory() != doc->getNode("NoBase")->getCategory(),
                std::string("open_pbr: ") + name + " is not this repair's graph");
    require(doc->getNode("ThinWalled")->getCategory() != doc->getNode("NoBase")->getCategory(),
            "open_pbr: thin-walled surfaces are left to their own repair");
}
}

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
        StandardSurface();
        OpenPbr();
        std::cout << "materialx_loader_black_base passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
#endif
}
