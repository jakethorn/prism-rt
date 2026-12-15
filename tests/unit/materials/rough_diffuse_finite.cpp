// Rough diffuse (open_pbr_surface base_diffuse_roughness 1: libbsdf's
// Oren-Nayar) stays finite when the view direction is almost the normal.
// libbsdf's oren_nayar_albedo takes acos of the cosine unclamped, so a cosine
// that rounds above 1 made a NaN sample and evaluation (the Typhoon suite's
// openPbr_parameter_parity with spheres as meshes, pixel 128,46 at 256 spp);
// MDLMaterial drops such a result (bsdf_inputs_finite). The recorded case is
// that render's camera hit; the sweep checks view directions within 1e-3 rad
// of normals whose lengths are a few ulps off 1. -v prints the counts.
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include "renderer/renderer_options.h"

namespace {
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

bool Finite(Float3 const& v) { return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z()); }

// A front-face hit with these normals, seen along -wo.
RayHit Hit(Float3 const& wo, Float3 const& n, Float3 const& ng)
{
    RTCRayHit raw{};
    raw.ray.org_x = wo.x(); raw.ray.org_y = wo.y(); raw.ray.org_z = wo.z();
    raw.ray.dir_x = -wo.x(); raw.ray.dir_y = -wo.y(); raw.ray.dir_z = -wo.z();
    raw.ray.tfar = 1.0f;
    raw.hit.Ng_x = ng.x(); raw.hit.Ng_y = ng.y(); raw.hit.Ng_z = ng.z();
    raw.hit.geomID = 0; raw.hit.primID = 0; raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    RayHit hit(raw, nullptr, RTC_GEOMETRY_TYPE_USER);
    hit.n = n;
    hit.n_g = ng;
    hit.n_s = n;
    hit.tangent = Float3(0.0f); // the UV-less mesh's fallback frame
    hit.u = hit.v = 0.0f;
    hit.front_face = true;
    return hit;
}

// Non-finite results of one sample (xi) and one evaluation (towards wi).
int NonFinite(MDLMaterial& material, RayHit const& hit, const float xi[4], Float3 const& wi)
{
    Material::PreparedShadingContext context;
    require(material.prepare(hit, context), "prepare failed");
    context.hasXi = true;
    for (int i = 0; i < 4; ++i) context.xi[i] = xi[i];
    unsigned seed = 7;
    const BRDFSample s = material.samplePrepared(hit, seed, context);
    int bad = 0;
    if (s.scattered && !(Finite(s.color) && Finite(s.wi) && std::isfinite(s.pdf))) ++bad;
    const BRDFEvaluation e = material.evaluatePrepared(hit, wi, context);
    if (!(Finite(e.value) && Finite(e.diffuse) && std::isfinite(e.pdf))) ++bad;
    return bad;
}

const char* kDocument =
    "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
    "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n"
    "    <input name=\"base_color\" type=\"color3\" value=\"0.78, 0.42, 0.18\" />\n"
    "    <input name=\"base_diffuse_roughness\" type=\"float\" value=\"1\" />\n"
    "    <input name=\"specular_weight\" type=\"float\" value=\"0.35\" />\n"
    "    <input name=\"specular_roughness\" type=\"float\" value=\"0.25\" />\n"
    "  </open_pbr_surface>\n"
    "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
    "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
    "  </surfacematerial>\n</materialx>\n";
} // namespace

int main(int argc, char** argv)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    const bool verbose = argc > 1 && std::strcmp(argv[1], "-v") == 0;
    try {
        mdl::Context context;
        require(context.is_valid(), "MDL context initialization failed");
        const auto dir = std::filesystem::temp_directory_path() / "prism-rough-diffuse-finite";
        std::filesystem::create_directories(dir);
        const auto path = dir / "rough_diffuse.mtlx";
        { std::ofstream out(path); out << kDocument; }
        MDLMaterial material(path.string(), context, libraries, mdlPath,
            prism::MaterialSettings{prism::color::ColorManagement::Create({}),
                                    prism::RendererOptions::FromEnvironment().CacheRoot()});
        require(material.is_valid(), "compile failed");

        // The render's camera hit: dot(wo, n) rounds to 1.00000012.
        const Float3 wo(-1.96142228e-05f, -0.109237611f, 0.994015694f);
        const Float3 n(0.000306186936f, -0.108940303f, 0.994048357f);
        const Float3 ng(0.000306186907f, -0.108940288f, 0.994048238f);
        const float xi[4] = {0.605764508f, 0.112434566f, 0.943944514f, 0.180485308f};
        const int recorded = NonFinite(material, Hit(wo, n, ng), xi, Float3(0.594585598f, 0.49445349f, 0.634021819f));

        // The sweep: normals scaled a few ulps off unit length, view
        // directions within 1e-3 rad of them.
        std::mt19937 generator(11);
        std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
        int swept = 0;
        const int count = 20000;
        for (int i = 0; i < count; ++i) {
            const float theta = 0.4f * uniform(generator), phi = 6.2831853f * uniform(generator);
            Float3 normal(std::sin(theta) * std::cos(phi), std::sin(theta) * std::sin(phi), std::cos(theta));
            normal = normal.normalize() * (1.0f + float(int(uniform(generator) * 4.0f)) * 1.1920929e-7f);
            const Float3 offset(1e-3f * (uniform(generator) - 0.5f), 1e-3f * (uniform(generator) - 0.5f),
                                1e-3f * (uniform(generator) - 0.5f));
            const Float3 view = (normal + offset).normalize();
            const Float3 light = Float3(uniform(generator) - 0.5f, uniform(generator) - 0.5f, 1.0f).normalize();
            const float u[4] = {uniform(generator), uniform(generator), uniform(generator), uniform(generator)};
            swept += NonFinite(material, Hit(view, normal, normal), u, light);
        }
        if (verbose || recorded || swept)
            std::printf("non-finite results: recorded hit %d, sweep %d of %d\n", recorded, swept, 2 * count);
        std::filesystem::remove_all(dir);
        require(recorded == 0 && swept == 0, "rough diffuse returned a non-finite sample or evaluation");
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("Rough diffuse finite near normal incidence\n");
    return 0;
}
