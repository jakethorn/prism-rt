// A material compiles the same under a locale whose decimal separator is a
// comma: hosts such as Qt applications call setlocale(LC_ALL, "") at start,
// and the MDL SDK reads and writes the generated module's float literals
// with the C library, so without the C numeric locale around the compile a
// literal such as 0.65 fails to convert ("failed to convert floating
// literal") and the material loses its colour.
//
//   prism_mdl_locale_test [global|thread]
// global (the default): the process locale (setlocale), as such hosts set it.
// thread: the calling thread's locale only (uselocale).
// Exits 77 (skipped) where the locale is not installed.
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <array>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>

#if !defined(_WIN32)
#include <locale.h>
#endif

namespace {

constexpr const char* kCommaLocales[] = {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "German_Germany.1252"};

// A hit on the plane z = 0 (normal +z) from straight above.
RayHit Hit()
{
    RTCRayHit raw{};
    raw.ray.org_z = 1.0f;
    raw.ray.dir_z = -1.0f;
    raw.ray.tfar = 1.0f;
    raw.hit.Ng_z = 1.0f;
    raw.hit.geomID = 0; raw.hit.primID = 0; raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    RayHit hit(raw, nullptr, RTC_GEOMETRY_TYPE_USER);
    hit.n_s = hit.n;
    hit.tangent = Float3(1.0f, 0.0f, 0.0f);
    hit.u = hit.v = 0.5f;
    return hit;
}

// The mean sampled weight per channel (reflection only).
std::array<double, 3> Albedo(MDLMaterial& material, int count)
{
    const RayHit hit = Hit();
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    Material::PreparedShadingContext context;
    std::array<double, 3> sum{};
    if (!material.prepare(hit, context)) return sum;
    context.hasXi = true;
    unsigned seed = 7;
    for (int i = 0; i < count; ++i) {
        for (float& x : context.xi) x = uniform(generator);
        const BRDFSample b = material.samplePrepared(hit, seed, context);
        if (!b.scattered || b.null_event || dot(b.wi, hit.n_g) <= 0.0f) continue;
        for (int c = 0; c < 3; ++c) sum[c] += b.color[c];
    }
    for (double& s : sum) s /= count;
    return sum;
}

// The Cornell box's red wall (assets/scenes/CornellBox.usda): a smooth
// diffuse base without specular reflects exactly its base colour. The colour
// is tagged with the working space (ACEScg), so the expected albedo does not
// depend on how untagged colours are read.
const char kRedWall[] = R"(<?xml version="1.0"?>
<materialx version="1.39">
  <open_pbr_surface name="Surface" type="surfaceshader">
    <input name="base_color" type="color3" value="0.65, 0.05, 0.05" colorspace="acescg" />
    <input name="base_diffuse_roughness" type="float" value="0" />
    <input name="base_metalness" type="float" value="0" />
    <input name="base_weight" type="float" value="1" />
    <input name="coat_weight" type="float" value="0" />
    <input name="emission_luminance" type="float" value="0" />
    <input name="specular_weight" type="float" value="0" />
    <input name="transmission_weight" type="float" value="0" />
  </open_pbr_surface>
  <surfacematerial name="PrismMaterial" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="Surface" />
  </surfacematerial>
</materialx>
)";

} // namespace

int main(int argc, char** argv)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) {
        std::puts("SKIP: PRISM_MATERIALX_LIBRARY_PATH / PRISM_MATERIALX_MDL unset");
        return 77;
    }
    const bool threadOnly = argc > 1 && std::strcmp(argv[1], "thread") == 0;

    // A cache of its own: a program compiled under the C locale must not
    // stand in for this compile.
    std::error_code ec;
    // One directory per mode: CTest runs both modes at once, and each removes its own.
    const auto root = std::filesystem::temp_directory_path(ec) /
                      (threadOnly ? "prism_mdl_locale_test_thread" : "prism_mdl_locale_test_global");
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "cache", ec);
#if defined(_WIN32)
    _putenv_s("PRISM_CACHE_DIR", (root / "cache").string().c_str());
#else
    setenv("PRISM_CACHE_DIR", (root / "cache").c_str(), 1);
#endif
    const auto file = root / "red_wall.mtlx";
    std::ofstream(file) << kRedWall;

    const char* name = nullptr;
    if (threadOnly) {
#if defined(_WIN32)
        std::puts("SKIP: thread mode is POSIX only");
        return 77;
#else
        for (const char* candidate : kCommaLocales)
            if (locale_t l = newlocale(LC_ALL_MASK, candidate, nullptr)) {
                uselocale(l);
                name = candidate;
                break;
            }
#endif
    } else {
        for (const char* candidate : kCommaLocales)
            if (std::setlocale(LC_ALL, candidate)) {
                name = candidate;
                break;
            }
    }
    if (!name) {
        std::puts("SKIP: no locale with a comma decimal separator is installed (de_DE)");
        return 77;
    }
    char formatted[32];
    std::snprintf(formatted, sizeof formatted, "%.2f", 0.5);
    std::printf("locale %s (%s): 0.5 prints as %s\n", name, threadOnly ? "calling thread" : "process", formatted);
    if (std::strchr(formatted, ',') == nullptr) {
        std::puts("SKIP: the locale does not use a comma decimal separator");
        return 77;
    }

    mdl::Context context;
    MDLMaterial material(file.string(), context, libraries, mdlPath,
                         prism::MaterialSettings{prism::color::ColorManagement::Create({"", "acescg", "", ""}),
                                                 prism::RendererOptions::FromEnvironment().CacheRoot()});
    const std::array<double, 3> albedo = Albedo(material, 4096);
    std::printf("albedo %.4f %.4f %.4f (expected 0.65 0.05 0.05)\n", albedo[0], albedo[1], albedo[2]);
    std::filesystem::remove_all(root, ec);

    // A diffuse base samples its colour exactly (the weight is the albedo).
    const std::array<double, 3> expected = {0.65, 0.05, 0.05};
    for (int c = 0; c < 3; ++c)
        if (std::fabs(albedo[c] - expected[c]) > 0.02) {
            std::puts("FAIL: the material lost its colour under the comma locale");
            return 1;
        }
    std::puts("PASS");
    return 0;
}
