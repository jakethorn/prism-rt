// The thin-walled subsurface sheet of open_pbr_surface through the full
// MaterialX -> MDL -> native pipeline: OpenPBR's specification ("Thin-walled
// mode") splits the scattered fraction S = subsurface_color into a diffuse
// reflection of albedo S (1 - g) / 2 and a diffuse transmission of albedo
// S (1 + g) / 2 (g = subsurface_scatter_anisotropy), so R + T = S. MaterialX
// 1.39.5's graph applies S twice (S^2); the thin-walled-subsurface-color
// repair applies it once (docs/materialx_compatibility.md).
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <array>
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

// Untagged colours are working-space values: S is what the checks expect.
prism::MaterialSettings Settings()
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    settings.generationCache = false;
    return settings;
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

std::string Document(std::string const& inputs)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n" +
           inputs +
           "  </open_pbr_surface>\n"
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// A hit on the plane z = 0 (normal +z) at `degrees` from the normal, from
// the front.
RayHit HitAt(double degrees)
{
    const double theta = degrees * 3.14159265358979 / 180.0;
    const Float3 d = Float3(float(std::sin(theta)), 0.0f, float(-std::cos(theta))).normalize();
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

// Reflected and transmitted albedo per channel, by sampling.
struct Albedo {
    std::array<double, 3> r{}, t{};
};

Albedo Measure(MDLMaterial& material, RayHit const& hit, int count)
{
    Albedo a;
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    Material::PreparedShadingContext context;
    require(material.prepare(hit, context), "prepare failed");
    context.hasXi = true;
    unsigned seed = 7;
    for (int i = 0; i < count; ++i) {
        for (float& x : context.xi) x = uniform(generator);
        const BRDFSample b = material.samplePrepared(hit, seed, context);
        if (!b.scattered || b.null_event) continue;
        auto& side = dot(b.wi, hit.n_g) >= 0.0f ? a.r : a.t;
        for (int c = 0; c < 3; ++c) side[c] += b.color[c];
    }
    for (int c = 0; c < 3; ++c) {
        a.r[c] /= count;
        a.t[c] /= count;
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
        const auto dir = std::filesystem::temp_directory_path() /
                         ("prism-thin-walled-subsurface-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(dir);
        const std::array<double, 3> s = {0.2, 0.5, 0.8};
        int failures = 0, serial = 0;
        // specular_weight 0: no dielectric reflection over the sheet (IOR 1),
        // so the sheet's lobes are all there is. Lambertian lobes (roughness
        // 0) have albedo 1 at every angle.
        for (double g : {0.0, 0.5, -0.4}) {
            const std::string inputs =
                Input("geometry_thin_walled", "boolean", "true") + Input("subsurface_weight", "float", "1") +
                Input("subsurface_color", "color3", "0.2, 0.5, 0.8") +
                Input("subsurface_scatter_anisotropy", "float", std::to_string(g)) +
                Input("specular_weight", "float", "0") + Input("base_diffuse_roughness", "float", "0");
            const auto path = dir / ("sheet_" + std::to_string(serial++) + ".mtlx");
            {
                std::ofstream out(path);
                out << Document(inputs);
            }
            MDLMaterial material(path.string(), context, libraries, mdlPath, Settings());
            require(material.is_valid(), "the thin-walled subsurface material does not compile");
            for (double degrees : {0.0, 45.0, 75.0}) {
                const int count = 40000;
                const Albedo a = Measure(material, HitAt(degrees), count);
                for (int c = 0; c < 3; ++c) {
                    const double er = 0.5 * s[c] * (1.0 - g), et = 0.5 * s[c] * (1.0 + g);
                    // Sampling noise: each sample carries S into one of the
                    // two sides (weight S over its probability).
                    const double tolerance = 4.0 * s[c] / std::sqrt(double(count)) + 2e-3;
                    const bool ok = std::abs(a.r[c] - er) <= tolerance && std::abs(a.t[c] - et) <= tolerance;
                    if (!ok) ++failures;
                    if (!ok || c == 1)
                        std::printf("%s g %.1f, %2.0f deg, channel %d: R %.4f (expected %.4f), T %.4f (expected "
                                    "%.4f)\n",
                                    ok ? "ok  " : "FAIL", g, degrees, c, a.r[c], er, a.t[c], et);
                }
            }
        }
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        if (failures) {
            std::printf("FAILED: %d channel(s) off OpenPBR's thin-walled subsurface albedos\n", failures);
            return 1;
        }
        std::printf("thin-walled subsurface: R + T = subsurface_color, split by the anisotropy\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
