// Media units (material/materialx/media_units.h, docs/site/media_units.md):
// - the openpbr-length-units repair tags OpenPBR's lengths in centimetres in
//   auto mode only: a value gets the tag, an authored unit is kept, a
//   connected input (node or graph interface) reads a multiply whose tagged 1
//   carries the unit, an absent subsurface_radius gets its default with the
//   tag, and the repair can be switched off;
// - the generator converts tagged lengths to metres in auto mode only (the
//   generated MDL multiplies by MaterialX's ratio);
// - through the whole pipeline, an OpenPBR transmission depth or subsurface
//   radius (a value, connected, absent) gives a medium 100 times denser in
//   auto mode than in scene mode (centimetres read as metres versus as scene
//   units), and a raw VDF's coefficients are the same in both.
#include "material/material_pipeline.h"
#include "material/materialx/loader.h"
#include "material/materialx/mdl_generator.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <MaterialXFormat/XmlIo.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

int failures = 0;

void Check(bool ok, std::string const& what)
{
    std::cout << (ok ? "ok: " : "FAILED: ") << what << "\n";
    if (!ok) ++failures;
}

using prism::materials::MediaUnits;

std::string Document(std::string const& body)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" + body +
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

std::string OpenPbr(std::string const& inputs)
{
    return "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n" + inputs + "  </open_pbr_surface>\n";
}

const std::string kGlass = "    <input name=\"transmission_weight\" type=\"float\" value=\"1\" />\n"
                           "    <input name=\"specular_ior\" type=\"float\" value=\"1.5\" />\n"
                           "    <input name=\"transmission_color\" type=\"color3\" value=\"0.5, 0.8, 0.25\" />\n";

struct Files {
    std::filesystem::path dir;
    std::string write(std::string const& name, std::string const& text) const
    {
        const auto path = dir / (name + ".mtlx");
        std::ofstream(path) << text;
        return path.string();
    }
};

MaterialX::DocumentPtr Load(MaterialX::DocumentPtr const& stdlib, std::string const& path, MediaUnits units,
                            std::string const& repairs = "all")
{
    DocumentLoader loader(stdlib, true);
    loader.setMediaUnits(units);
    loader.setRepairs(MaterialXRepairs::Parse(repairs));
    auto doc = loader.load(path);
    if (!doc) throw std::runtime_error("cannot load " + path);
    return doc;
}

MaterialX::InputPtr SurfaceInput(MaterialX::DocumentPtr const& doc, std::string const& name)
{
    for (auto const& element : doc->traverseTree())
        if (auto node = element->asA<MaterialX::Node>(); node && node->getName() == "Surface")
            return node->getInput(name);
    return nullptr;
}

prism::MaterialSettings Settings(MediaUnits units)
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    settings.mediaUnits = units;
    return settings;
}

// The medium a path entering the front face of `path`'s material gets.
std::optional<SurfaceMedium> Medium(mdl::Context& context, std::string const& path, MediaUnits units)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    MDLMaterial material(path, context, libraries, mdlPath, Settings(units));
    if (!material.is_valid()) throw std::runtime_error("cannot compile " + path);
    RTCRayHit raw{};
    raw.ray.org_z = 1.0f;
    raw.ray.dir_z = -1.0f;
    raw.ray.tfar = 1.0f;
    raw.hit.Ng_z = 1.0f;
    raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    RayHit hit(raw, nullptr, RTC_GEOMETRY_TYPE_USER);
    hit.n_s = hit.n;
    hit.tangent = Float3(1.0f, 0.0f, 0.0f);
    hit.u = hit.v = 0.5f;
    Material::PreparedShadingContext prepared;
    material.prepare(hit, prepared);
    return material.medium(hit, prepared);
}

bool Ratio(Color3 a, Color3 b, double ratio)
{
    for (int i = 0; i < 3; ++i) {
        if (b[i] == 0.0f && a[i] == 0.0f) continue;
        if (!(b[i] > 0.0f) || std::abs(a[i] / b[i] / ratio - 1.0) > 1e-3) return false;
    }
    return true;
}

} // namespace

int main()
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    try {
        const Files files{std::filesystem::temp_directory_path() / "prism-media-units"};
        std::filesystem::create_directories(files.dir);
        auto generator = MDLGenerator::shared(libraries);
        const auto stdlib = generator->get_stdlib();

        // ── The repair.
        const std::string valued = files.write("valued", Document(OpenPbr(
            kGlass + "    <input name=\"transmission_depth\" type=\"float\" value=\"2\" />\n")));
        {
            auto doc = Load(stdlib, valued, MediaUnits::Auto);
            auto depth = SurfaceInput(doc, "transmission_depth");
            Check(depth && depth->getUnit() == "centimeter" && depth->getUnitType() == "distance" &&
                      depth->getValueString() == "2",
                  "auto: a depth value is tagged centimetres");
            auto radius = SurfaceInput(doc, "subsurface_radius");
            Check(radius && radius->getUnit() == "centimeter" && radius->getValue() &&
                      radius->getValue()->asA<float>() == 1.0f,
                  "auto: an absent subsurface radius gets its default (1) tagged centimetres");
            Check(DocumentLoader::HasUnitConversions(doc), "auto: the document converts units");
            doc = Load(stdlib, valued, MediaUnits::Scene);
            depth = SurfaceInput(doc, "transmission_depth");
            Check(depth && !depth->hasUnit() && !SurfaceInput(doc, "subsurface_radius"),
                  "scene: nothing is tagged or added");
            Check(!DocumentLoader::HasUnitConversions(doc), "scene: the document converts no unit");
            doc = Load(stdlib, valued, MediaUnits::Auto, "-openpbr-length-units");
            Check(!SurfaceInput(doc, "transmission_depth")->hasUnit(), "auto without the repair: no tag");
        }
        const std::string millimetres = files.write("millimetres", Document(OpenPbr(
            kGlass + "    <input name=\"transmission_depth\" type=\"float\" value=\"20\" unit=\"millimeter\" />\n")));
        {
            auto depth = SurfaceInput(Load(stdlib, millimetres, MediaUnits::Auto), "transmission_depth");
            Check(depth && depth->getUnit() == "millimeter" && depth->getUnitType() == "distance",
                  "auto: an authored unit is kept (and given its unit type)");
        }
        const std::string connected = files.write("connected", Document(
            "  <constant name=\"Depth\" type=\"float\">\n    <input name=\"value\" type=\"float\" value=\"2\" />\n"
            "  </constant>\n" +
            OpenPbr(kGlass + "    <input name=\"transmission_depth\" type=\"float\" nodename=\"Depth\" />\n")));
        {
            auto doc = Load(stdlib, connected, MediaUnits::Auto);
            auto depth = SurfaceInput(doc, "transmission_depth");
            auto scale = depth && depth->hasNodeName() ? doc->getNode(depth->getNodeName()) : nullptr;
            Check(scale && scale->getCategory() == "multiply" && !depth->hasUnit(),
                  "auto: a connected depth reads a multiply");
            auto in1 = scale ? scale->getInput("in1") : nullptr;
            auto in2 = scale ? scale->getInput("in2") : nullptr;
            Check(in1 && in1->getNodeName() == "Depth" && in2 && in2->getValueString() == "1" &&
                      in2->getUnit() == "centimeter" && in2->getUnitType() == "distance",
                  "auto: the multiply reads the connection and a tagged 1");
        }
        const std::string graph = files.write("graph", "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
            "  <nodegraph name=\"Look\">\n"
            "    <input name=\"depth\" type=\"float\" value=\"2\" />\n" +
            OpenPbr(kGlass + "    <input name=\"transmission_depth\" type=\"float\" interfacename=\"depth\" />\n") +
            "    <output name=\"out\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
            "  </nodegraph>\n"
            "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
            "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodegraph=\"Look\" output=\"out\" />\n"
            "  </surfacematerial>\n</materialx>\n");
        {
            auto doc = Load(stdlib, graph, MediaUnits::Auto);
            auto depth = SurfaceInput(doc, "transmission_depth");
            auto look = doc->getNodeGraph("Look");
            auto scale = depth && depth->hasNodeName() && look ? look->getNode(depth->getNodeName()) : nullptr;
            Check(scale && scale->getCategory() == "multiply" && scale->getInput("in1")->getInterfaceName() == "depth",
                  "auto: a depth read from the graph's interface reads a multiply in the graph");
        }

        // ── Generation: MaterialX's ratio in auto mode only.
        {
            auto doc = Load(stdlib, valued, MediaUnits::Auto);
            const auto color = prism::color::ColorManagement::Create({});
            const GeneratedMDL autoMdl = generator->generate(doc, "PrismMaterial", *color, false, MediaUnits::Auto);
            Check(autoMdl.success && autoMdl.mdl_source.find("transmission_depth_unit") != std::string::npos &&
                      autoMdl.mdl_source.find("0.01") != std::string::npos,
                  "auto: the generated MDL multiplies the depth by 0.01");
            doc = Load(stdlib, valued, MediaUnits::Scene);
            const GeneratedMDL sceneMdl = generator->generate(doc, "PrismMaterial", *color, false, MediaUnits::Scene);
            Check(sceneMdl.success && sceneMdl.mdl_source.find("_unit") == std::string::npos,
                  "scene: the generated MDL converts nothing");
            // An authored tag is ignored in scene mode.
            doc = Load(stdlib, millimetres, MediaUnits::Scene);
            const GeneratedMDL ignored = generator->generate(doc, "PrismMaterial", *color, false, MediaUnits::Scene);
            Check(ignored.success && ignored.mdl_source.find("_unit") == std::string::npos,
                  "scene: an authored unit is not converted");
        }

        // ── The compiled media.
        mdl::Context context;
        if (!context.is_valid()) throw std::runtime_error("MDL context initialization failed");
        for (auto const& [name, path] : {std::pair{"a depth value", valued}, std::pair{"a connected depth", connected},
                                         std::pair{"a depth from the graph interface", graph}}) {
            const auto scene = Medium(context, path, MediaUnits::Scene);
            const auto metres = Medium(context, path, MediaUnits::Auto);
            Check(scene && metres && Ratio(metres->absorption, scene->absorption, 100.0),
                  std::string("auto reads ") + name + " in centimetres (absorption x100)");
            if (scene && name == std::string("a depth value"))
                Check(std::abs(scene->absorption.x() - float(-std::log(0.5) / 2.0)) < 1e-3f,
                      "scene reads the depth in scene units");
        }
        {
            const auto mm = Medium(context, millimetres, MediaUnits::Auto);
            const auto scene = Medium(context, valued, MediaUnits::Scene);
            // 20 mm = 2 cm: as the 2 cm depth in auto mode, 100 times the scene-mode medium of depth 2.
            Check(mm && scene && Ratio(mm->absorption, scene->absorption, 100.0),
                  "auto converts an authored millimetre depth");
        }
        const std::string skin = files.write("skin", Document(OpenPbr(
            "    <input name=\"subsurface_weight\" type=\"float\" value=\"1\" />\n"
            "    <input name=\"subsurface_color\" type=\"color3\" value=\"0.8, 0.5, 0.3\" />\n")));
        {
            const auto scene = Medium(context, skin, MediaUnits::Scene);
            const auto metres = Medium(context, skin, MediaUnits::Auto);
            Check(scene && metres && Ratio(metres->scattering, scene->scattering, 100.0) &&
                      Ratio(metres->absorption, scene->absorption, 100.0),
                  "auto reads the default subsurface radius (1) as 1 cm");
        }
        const std::string vdf = files.write("vdf", "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
            "  <dielectric_bsdf name=\"Glass\" type=\"BSDF\">\n"
            "    <input name=\"ior\" type=\"float\" value=\"1.5\" />\n"
            "    <input name=\"scatter_mode\" type=\"string\" value=\"RT\" />\n  </dielectric_bsdf>\n"
            "  <anisotropic_vdf name=\"Volume\" type=\"VDF\">\n"
            "    <input name=\"absorption\" type=\"vector3\" value=\"1, 2, 4\" />\n"
            "    <input name=\"scattering\" type=\"vector3\" value=\"0.5, 0.5, 0.5\" />\n  </anisotropic_vdf>\n"
            "  <layer name=\"Layer\" type=\"BSDF\">\n"
            "    <input name=\"top\" type=\"BSDF\" nodename=\"Glass\" />\n"
            "    <input name=\"base\" type=\"VDF\" nodename=\"Volume\" />\n  </layer>\n"
            "  <surface name=\"Surface\" type=\"surfaceshader\">\n"
            "    <input name=\"bsdf\" type=\"BSDF\" nodename=\"Layer\" />\n  </surface>\n"
            "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
            "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
            "  </surfacematerial>\n</materialx>\n");
        {
            const auto scene = Medium(context, vdf, MediaUnits::Scene);
            const auto metres = Medium(context, vdf, MediaUnits::Auto);
            Check(scene && metres && Ratio(metres->absorption, scene->absorption, 1.0) &&
                      Ratio(metres->scattering, scene->scattering, 1.0) &&
                      std::abs(scene->absorption.z() - 4.0f) < 1e-4f,
                  "a raw VDF's coefficients are the same in both modes (per metre in auto, per unit in scene)");
        }
        std::filesystem::remove_all(files.dir);
    } catch (std::exception const& e) {
        std::cerr << "FAILED: " << e.what() << "\n";
        return 1;
    }
    if (failures) return 1;
    std::cout << "media units ok\n";
    return 0;
}
