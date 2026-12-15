// The caustic pass weighs a path at its diffuse vertex z with two densities
// of the same direction pair: the path tracer's from the sample it drew at z
// (BRDFSample::pdf), the light paths' from evaluating the BSDF there
// (BRDFEvaluation::pdf with misDensity, as CpuBackend::evaluate asks for
// light-tracing connections). The weights sum to one only if the two agree.
// Checked on rough receivers through the full MaterialX -> MDL -> native
// pipeline: diffuse, rough dielectric specular, rough metal and a rough coat,
// at several incidence angles.
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

prism::MaterialSettings Settings()
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    return settings;
}

std::string Document(std::string const& inputs)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n" + inputs +
           "  </open_pbr_surface>\n"
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

// A hit on the plane z = 0 (normal +z) along d (d.z < 0: the front face).
RayHit Hit(Float3 d)
{
    RTCRayHit raw{};
    raw.ray.org_x = -d.x(); raw.ray.org_y = -d.y(); raw.ray.org_z = -d.z();
    raw.ray.dir_x = d.x(); raw.ray.dir_y = d.y(); raw.ray.dir_z = d.z();
    raw.ray.tfar = 1.0f;
    raw.hit.Ng_x = 0.0f; raw.hit.Ng_y = 0.0f; raw.hit.Ng_z = 1.0f;
    raw.hit.geomID = 0; raw.hit.primID = 0; raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    RayHit hit(raw, nullptr, RTC_GEOMETRY_TYPE_USER);
    hit.n_s = hit.n;
    hit.tangent = Float3(1.0f, 0.0f, 0.0f);
    hit.u = hit.v = 0.5f;
    return hit;
}

struct Agreement {
    double worst = 0.0; // largest relative difference of the two densities
    int compared = 0;
};

Agreement Compare(MDLMaterial& material, RayHit const& hit, int count)
{
    Agreement a;
    std::mt19937 generator(5);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    Material::PreparedShadingContext context;
    require(material.prepare(hit, context), "prepare failed");
    context.hasXi = true;
    unsigned seed = 5;
    for (int i = 0; i < count; ++i) {
        for (float& x : context.xi) x = uniform(generator);
        context.misDensity = false;
        const BRDFSample b = material.samplePrepared(hit, seed, context);
        if (!b.scattered || b.null_event || b.delta || !(b.pdf > 1e-3f)) continue;
        context.misDensity = true;
        const BRDFEvaluation e = material.evaluatePrepared(hit, b.wi, context);
        require(e.valid, "the sampled direction does not evaluate");
        a.worst = std::max(a.worst, std::abs(double(e.pdf) / b.pdf - 1.0));
        ++a.compared;
    }
    return a;
}
} // namespace

int main()
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    try {
        mdl::Context context;
        require(context.is_valid(), "MDL context initialization failed");
        const auto dir = std::filesystem::temp_directory_path() / "prism-caustic-pdf";
        std::filesystem::create_directories(dir);
        struct Case {
            const char* name;
            std::string inputs;
        };
        const Case cases[] = {
            {"diffuse", Input("specular_weight", "float", "0")},
            {"rough_specular", Input("specular_roughness", "float", "0.3")},
            {"rough_metal", Input("base_metalness", "float", "1") + Input("specular_roughness", "float", "0.3")},
            {"rough_coat", Input("coat_weight", "float", "1") + Input("coat_roughness", "float", "0.2") +
                               Input("specular_roughness", "float", "0.4")},
        };
        for (auto const& test : cases) {
            const auto path = dir / (std::string(test.name) + ".mtlx");
            { std::ofstream out(path); out << Document(test.inputs); }
            MDLMaterial material(path.string(), context, libraries, mdlPath, Settings());
            require(material.is_valid(), std::string("compile failed: ") + test.name);
            for (const double degrees : {0.0, 30.0, 60.0, 80.0}) {
                const double theta = degrees * 3.14159265358979 / 180.0;
                const RayHit hit = Hit(Float3(float(std::sin(theta)), 0.0f, -float(std::cos(theta))).normalize());
                const Agreement a = Compare(material, hit, 4000);
                std::printf("%s at %.0f degrees: %d samples, largest relative difference %.2e\n", test.name, degrees,
                            a.compared, a.worst);
                require(a.compared > 1000, std::string(test.name) + ": too few samples compared");
                require(a.worst <= 1e-3, std::string(test.name) + ": sample and evaluated densities differ");
            }
        }
        std::filesystem::remove_all(dir);
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("caustic pdf ok\n");
    return 0;
}
