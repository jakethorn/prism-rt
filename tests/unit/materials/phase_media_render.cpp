// Media with the phase functions MDL's VDFs name (shaders/integrator/phase.h):
// spheres of a df::fog_vdf, of mixed VDFs (constant weights, weights and
// anisotropies of arguments) and of a single anisotropic_vdf, compiled from
// MDL. On the CPU each renders another picture than the isotropic medium (and
// a mix than its components); on a GPU device the same picture as the CPU.
//   prism_phase_media_render_test <cpu|vulkan|metal>
#include <prism/renderer.h>
#include <prism/scene.h>
#include <prism/session.h>

#include "material/material_environment.h"
#include "material/materialx/mdl_generator.h"
#include "material/materialx/shared_mdl_context.h"
#include "material/mdl/backend_compiler.h"
#include "material/mdl/context.h"
#include "material/mdl/material_compiler.h"
#include "material/mdl/mdl_material.h"
#include "scene/scene_internal.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, std::string const& what)
{
    if (ok) return;
    std::printf("FAILED: %s\n", what.c_str());
    ++failures;
}

std::shared_ptr<MDLMaterial> Medium(mdl::Context& context, std::string const& mdlPath, std::string const& name,
                                    std::string const& parameters, std::string const& vdf)
{
    GeneratedMDL generated;
    generated.module_name = "::prism_phase_media_" + name;
    generated.mdl_source = "mdl 1.8;\nimport ::df::*;\nexport material probe(" + parameters + ") = material(\n"
        "    surface: material_surface(scattering: df::specular_bsdf(mode: df::scatter_transmit)),\n"
        "    volume: material_volume(scattering: " + vdf + ",\n"
        "        absorption_coefficient: color(0.05), scattering_coefficient: color(2.0, 1.5, 1.0)));\n";
    generated.success = true;
    mdl::MaterialCompiler compiler(context, mdlPath);
    auto compiled = compiler.compile(generated);
    if (!compiled.compiled_material) throw std::runtime_error(name + " does not compile");
    mdl::BackendCompiler backend(context);
    auto target = backend.generate_target_code(compiled);
    // The class is stored for the GPU devices: released and committed, as a material's compile does.
    compiled.release();
    auto material = std::make_shared<MDLMaterial>(std::move(target));
    if (!material->is_valid()) throw std::runtime_error(name + " has no native code");
    return material;
}

std::vector<float> Render(prism::Renderer const& renderer, std::shared_ptr<MDLMaterial> const& material,
                          prism::DevicePreference device, unsigned seed)
{
    prism::Scene scene = renderer.createScene();
    const std::vector<float> centers = {0, 0, 0}, radii = {1};
    prism::SpheresDesc spheres;
    spheres.centers = prism::Constant(prism::BufferView::Of(centers, 3, prism::DataType::Float32));
    spheres.radii = prism::BufferView::Of(radii, 1, prism::DataType::Float32);
    prism::InstanceDesc instance;
    instance.prototype = scene.addSpheres(spheres);
    instance.materials = {prism::detail::SceneAccess::addCompiledMaterial(scene, material, "medium")};
    scene.addInstance(instance);
    auto translate = [](double x, double y, double z) {
        prism::Matrix4d m;
        m[3][0] = x;
        m[3][1] = y;
        m[3][2] = z;
        return m;
    };
    // A bright panel behind the sphere's edge: forward lobes show it.
    prism::LightDesc light;
    light.shape = prism::LightDesc::Shape::Sphere;
    light.radius = 1.0f;
    light.intensity = 6.0f;
    light.transform = prism::Constant(translate(1.5, 1.0, -5));
    scene.addLight(light);
    prism::EnvironmentDesc environment;
    environment.kind = prism::EnvironmentDesc::Kind::Constant;
    environment.color = Color3(0.15f, 0.2f, 0.3f);
    scene.addEnvironment(environment);
    prism::CameraDesc camera;
    camera.cameraToWorld = prism::Constant(translate(0, 0, 4));
    camera.focalLength = 28;
    prism::SessionOptions options;
    options.device = device;
    options.width = options.height = 64;
    options.camera = scene.addCamera(camera);
    options.aovs = {prism::Aov::Color};
    options.settings.samples = 256;
    options.settings.seed = int(seed);
    options.settings.adaptiveThreshold = 0.0f;
    options.settings.nee.mediumGuiding = false;
    scene.commit();
    prism::Session session = renderer.createSession(scene, options);
    const prism::DeviceKind expected = device == prism::DevicePreference::Cpu   ? prism::DeviceKind::Cpu
                                     : device == prism::DevicePreference::Metal ? prism::DeviceKind::Metal
                                                                                : prism::DeviceKind::Vulkan;
    if (session.device().kind != expected) throw std::runtime_error("no such device: " + session.deviceNote());
    const prism::RenderResult result = session.render();
    prism::Image const& image = result.aov(prism::Aov::Color);
    return std::vector<float>(image.floats(), image.floats() + size_t(image.width()) * image.height() * image.channels());
}

double Rmse(std::vector<float> const& a, std::vector<float> const& b)
{
    double sum = 0.0;
    for (size_t i = 0; i < a.size(); ++i) sum += double(a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(sum / double(a.size()));
}

double Mean(std::vector<float> const& a)
{
    double sum = 0.0;
    for (size_t i = 0; i < a.size(); i += 4) sum += a[i] + a[i + 1] + a[i + 2];
    return sum / double(a.size() / 4 * 3);
}

} // namespace

int main(int argc, char** argv)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    const std::string device = argc > 1 ? argv[1] : "cpu";
    try {
        prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
        options.color = {};
        const prism::Renderer renderer(options);
        mdl::Context& context = prism::materials::SharedMdlContext();
        if (!context.is_valid()) throw std::runtime_error("no MDL");
        struct Case {
            const char* name;
            const char* parameters;
            const char* vdf;
        };
        const Case cases[] = {
            {"isotropic", "", "df::anisotropic_vdf(0.0)"},
            {"single", "", "df::anisotropic_vdf(0.6)"},
            {"fog", "", "df::fog_vdf(10.0)"},
            {"fog_argument", "uniform float size = 3.0", "df::fog_vdf(size)"},
            {"mix", "", "df::normalized_mix(df::vdf_component[](df::vdf_component(0.7, df::anisotropic_vdf(0.8)), "
                        "df::vdf_component(0.3, df::anisotropic_vdf(-0.4))))"},
            {"mix_argument", "float w = 0.4, float a = 0.85, float b = -0.5",
             "df::clamped_mix(df::vdf_component[](df::vdf_component(w, df::anisotropic_vdf(a)), "
             "df::vdf_component(1.0 - w, df::anisotropic_vdf(b))))"},
            {"fog_mix", "", "df::normalized_mix(df::vdf_component[](df::vdf_component(0.5, df::fog_vdf(8.0)), "
                            "df::vdf_component(0.5, df::anisotropic_vdf(-0.3))))"},
        };
        std::map<std::string, std::vector<float>> images;
        for (Case const& c : cases) {
            auto material = Medium(context, mdlPath, c.name, c.parameters, c.vdf);
            const auto cpu = Render(renderer, material, prism::DevicePreference::Cpu, 1);
            const auto other = Render(renderer, material, prism::DevicePreference::Cpu, 2);
            const double noise = Rmse(cpu, other);
            Check(Mean(cpu) > 1e-2 && std::isfinite(Mean(cpu)), std::string(c.name) + ": black or not finite");
            images[c.name] = cpu;
            if (device == "cpu") {
                std::printf("%-14s mean %.5f noise %.5f\n", c.name, Mean(cpu), noise);
                continue;
            }
            const auto gpu = Render(renderer, material, device == "metal" ? prism::DevicePreference::Metal
                                                                          : prism::DevicePreference::Vulkan, 1);
            const double difference = Rmse(cpu, gpu);
            std::printf("%-14s cpu %.5f %s %.5f rmse %.5f noise %.5f\n", c.name, Mean(cpu), device.c_str(), Mean(gpu),
                        difference, noise);
            Check(difference < 0.5 * noise, std::string(c.name) + ": the devices differ");
            Check(std::abs(Mean(cpu) - Mean(gpu)) < 0.01 * Mean(cpu), std::string(c.name) + ": the devices' means differ");
        }
        if (device == "cpu") {
            const double noise = Rmse(images["isotropic"], Render(renderer,
                Medium(context, mdlPath, "isotropic_again", "", "df::anisotropic_vdf(0.0)"),
                prism::DevicePreference::Cpu, 2));
            for (const char* name : {"single", "fog", "fog_argument", "mix", "mix_argument", "fog_mix"})
                Check(Rmse(images["isotropic"], images[name]) > 1.2 * noise,
                      std::string(name) + " renders as the isotropic medium");
        }
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    return failures ? 1 : 0;
}
