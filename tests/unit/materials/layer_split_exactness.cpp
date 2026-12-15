// The layer-split repair (repairs/layer_split.cpp) changes how a curve
// layer's sample is chosen, never the BSDF. For each layered construct the
// test compiles the document with and without the repair through the full
// MaterialX -> MDL -> native pipeline and, at a flat surface seen from many
// outgoing directions:
// - evaluates both at directions over the whole sphere: the values agree to
//   float rounding;
// - checks the split material's own consistency: a sample's weight is the
//   value over the density evaluated at its direction, and the densities
//   agree;
// - compares the directional albedos (sample means), which agree within
//   their noise;
// - checks the loaded document has the split nodes (the repair took effect;
//   with an SDK whose libbsdf already selects layers by albedo the densities
//   can match the unsplit material's exactly).
// -v prints every case's numbers.
#include "../scoped_cache_dir.h"
#include "material/materialx/loader.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <MaterialXFormat/Util.h>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

prism::MaterialSettings Settings(bool split)
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    // The specular layering rewrites the specular layers the split would sample
    // (tested on its own): off in both.
    settings.materialxRepairs = split ? "-specular-layering" : "-layer-split,-specular-layering";
    return settings;
}

std::string Document(std::string const& body)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" + body +
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

std::string Link(std::string const& name, std::string const& node)
{
    return "    <input name=\"" + name + "\" type=\"BSDF\" nodename=\"" + node + "\" />\n";
}

std::string Node(std::string const& category, std::string const& name, std::string const& inputs)
{
    return "  <" + category + " name=\"" + name + "\" type=\"BSDF\">\n" + inputs + "  </" + category + ">\n";
}

std::string Shader(std::string const& node, std::string const& inputs)
{
    return "  <" + node + " name=\"Surface\" type=\"surfaceshader\">\n" + inputs + "  </" + node + ">\n";
}

// A surface of the BSDF node "Top".
std::string Bsdf(std::string const& nodes)
{
    return nodes + "  <surface name=\"Surface\" type=\"surfaceshader\">\n"
                   "    <input name=\"bsdf\" type=\"BSDF\" nodename=\"Top\" />\n  </surface>\n";
}

// A hit on the plane z = 0 (normal +z) along d; d.z > 0 hits the back face.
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

struct Result {
    double valueError = 0.0;   // largest |split - original| / (max(|original|) + 1e-3), per channel
    double absoluteError = 0.0;
    double pdfChange = 0.0;    // largest |pdf split / pdf original - 1|
    // Largest |value / pdf - sample weight| / max(1, weight) and |evaluated pdf /
    // sampled pdf - 1| at the samples' directions, of [original, split]
    // (libbsdf's multiscatter weights are not value / pdf exactly).
    double weightError[2] = {0.0, 0.0};
    double pdfError[2] = {0.0, 0.0};
    double albedoGap = 0.0;    // largest |albedo split - albedo original| in noise sigmas
    int evaluations = 0;
};

double Mean(Color3 const& c) { return (double(c.x()) + c.y() + c.z()) / 3.0; }

void Compare(MDLMaterial& original, MDLMaterial& split, RayHit const& hit, int directions, int samples, Result& r)
{
    Material::PreparedShadingContext a, b;
    require(original.prepare(hit, a) && split.prepare(hit, b), "prepare failed");
    a.hasXi = b.hasXi = true;
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    for (int i = 0; i < directions; ++i) {
        const float z = 1.0f - 2.0f * uniform(generator), phi = 6.2831853f * uniform(generator);
        const float s = std::sqrt(std::max(0.0f, 1.0f - z * z));
        const Float3 wi(s * std::cos(phi), s * std::sin(phi), z);
        const BRDFEvaluation e0 = original.evaluatePrepared(hit, wi, a);
        const BRDFEvaluation e1 = split.evaluatePrepared(hit, wi, b);
        require(e0.valid == e1.valid, "valid differs");
        if (!e0.valid) continue;
        ++r.evaluations;
        const double scale = std::max({std::abs(double(e0.value.x())), std::abs(double(e0.value.y())),
                                       std::abs(double(e0.value.z()))}) + 1e-3;
        for (int k = 0; k < 3; ++k) {
            const double d = std::abs(double(e1.value[k]) - double(e0.value[k]));
            r.valueError = std::max(r.valueError, d / scale);
            r.absoluteError = std::max(r.absoluteError, d);
        }
        if (e0.pdf > 1e-4f) r.pdfChange = std::max(r.pdfChange, std::abs(double(e1.pdf) / e0.pdf - 1.0));
    }
    // Directional albedo (mean sample weight) of both, and the split's
    // sample / evaluate agreement.
    double sum[2] = {0.0, 0.0}, square[2] = {0.0, 0.0};
    unsigned seed = 3;
    for (int m = 0; m < 2; ++m) {
        MDLMaterial& material = m == 0 ? original : split;
        Material::PreparedShadingContext& context = m == 0 ? a : b;
        std::mt19937 xi(19);
        for (int i = 0; i < samples; ++i) {
            for (float& x : context.xi) x = uniform(xi);
            const BRDFSample sample = material.samplePrepared(hit, seed, context);
            if (!sample.scattered || sample.null_event) continue;
            const double w = Mean(sample.color);
            sum[m] += w;
            square[m] += w * w;
            if (sample.delta || !(sample.pdf > 1e-3f)) continue;
            const BRDFEvaluation e = material.evaluatePrepared(hit, sample.wi, context);
            if (!e.valid || !(e.pdf > 0.0f)) continue;
            r.pdfError[m] = std::max(r.pdfError[m], std::abs(double(e.pdf) / sample.pdf - 1.0));
            for (int k = 0; k < 3; ++k)
                r.weightError[m] = std::max(r.weightError[m], std::abs(double(e.value[k]) / e.pdf - sample.color[k]) /
                                                                  std::max(1.0, double(sample.color[k])));
        }
    }
    double mean[2], variance[2];
    for (int m = 0; m < 2; ++m) {
        mean[m] = sum[m] / samples;
        variance[m] = std::max(0.0, square[m] / samples - mean[m] * mean[m]) / samples;
    }
    const double sigma = std::sqrt(variance[0] + variance[1]) + 1e-6;
    r.albedoGap = std::max(r.albedoGap, std::abs(mean[1] - mean[0]) / sigma);
}
} // namespace

int main(int argc, char** argv)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    const bool verbose = argc > 1 && std::strcmp(argv[1], "-v") == 0;
    const char* only = verbose && argc > 2 ? argv[2] : nullptr;
    try {
        auto library = MaterialX::createDocument();
        MaterialX::loadLibraries({"targets", "stdlib", "pbrlib", "bxdf", "lights"}, MaterialX::FileSearchPath(libraries),
                                 library);
        // The split nodes of a loaded document: in it and its private graphs.
        auto splits = [&](std::filesystem::path const& file) {
            DocumentLoader loader(library);
            loader.setRepairs(MaterialXRepairs::Parse("+layer-split,-specular-layering"));
            auto doc = loader.load(file.string());
            size_t count = 0;
            for (auto element : doc->traverseTree())
                if (auto node = element->asA<MaterialX::Node>();
                    node && (node->getCategory() == "prism_dielectric_layer_split" ||
                             node->getCategory() == "prism_dielectric_reflection_split" ||
                             node->getCategory() == "prism_schlick_layer_split"))
                    ++count;
            return count;
        };
        mdl::Context context;
        require(context.is_valid(), "MDL context initialization failed");
        // Per-process folder: parallel runs of this test must not share files.
        const ScopedCacheDir scratch("layer-split-exactness", false);
        const auto& dir = scratch.path();

        const std::string darkDiffuse =
            Node("oren_nayar_diffuse_bsdf", "Base", Input("color", "color3", "0.02, 0.025, 0.03"));
        auto dielectric = [](std::string const& name, std::string const& extra) {
            return Node("dielectric_bsdf", name,
                        Input("ior", "float", "1.5") + Input("roughness", "vector2", "0.15, 0.15") + extra);
        };
        auto layer = [](std::string const& name, std::string const& top, std::string const& base) {
            return Node("layer", name, Link("top", top) + Link("base", base));
        };
        struct Case {
            const char* name;
            std::string body;
        };
        const Case cases[] = {
            {"dielectric_over_diffuse", Bsdf(darkDiffuse + dielectric("Coat", "") + layer("Top", "Coat", "Base"))},
            {"dielectric_tinted_weighted",
             Bsdf(darkDiffuse +
                  dielectric("Coat", Input("tint", "color3", "0.9, 0.6, 0.3") + Input("weight", "float", "0.7")) +
                  layer("Top", "Coat", "Base"))},
            {"dielectric_thin_film",
             Bsdf(darkDiffuse +
                  dielectric("Coat", Input("thinfilm_thickness", "float", "450") + Input("thinfilm_ior", "float", "1.35")) +
                  layer("Top", "Coat", "Base"))},
            {"dielectric_smooth",
             Bsdf(darkDiffuse + Node("dielectric_bsdf", "Coat", Input("ior", "float", "1.5") +
                                                                    Input("roughness", "vector2", "0, 0")) +
                  layer("Top", "Coat", "Base"))},
            {"schlick_over_diffuse",
             Bsdf(darkDiffuse +
                  Node("generalized_schlick_bsdf", "Coat",
                       Input("color0", "color3", "0.04, 0.04, 0.04") + Input("roughness", "vector2", "0.2, 0.2")) +
                  layer("Top", "Coat", "Base"))},
            {"schlick_colored_weighted",
             Bsdf(darkDiffuse +
                  Node("generalized_schlick_bsdf", "Coat",
                       Input("color0", "color3", "0.9, 0.5, 0.2") + Input("color82", "color3", "0.8, 0.9, 1.0") +
                           Input("color90", "color3", "1, 0.9, 0.8") + Input("exponent", "float", "4") +
                           Input("weight", "float", "0.6") + Input("roughness", "vector2", "0.3, 0.1")) +
                  layer("Top", "Coat", "Base"))},
            {"schlick_thin_film",
             Bsdf(darkDiffuse +
                  Node("generalized_schlick_bsdf", "Coat",
                       Input("color0", "color3", "0.05, 0.05, 0.05") + Input("roughness", "vector2", "0.1, 0.1") +
                           Input("thinfilm_thickness", "float", "380") + Input("thinfilm_ior", "float", "1.45")) +
                  layer("Top", "Coat", "Base"))},
            {"nested_coats",
             Bsdf(darkDiffuse + dielectric("Specular", Input("ior", "float", "1.4")) +
                  layer("Inner", "Specular", "Base") +
                  dielectric("Coat", Input("roughness", "vector2", "0.05, 0.05")) + layer("Top", "Coat", "Inner"))},
            {"mixed_tops",
             Bsdf(darkDiffuse + dielectric("CoatA", "") +
                  dielectric("CoatB", Input("thinfilm_thickness", "float", "300")) +
                  "  <mix name=\"Tops\" type=\"BSDF\">\n" + Link("fg", "CoatA") + Link("bg", "CoatB") +
                  Input("mix", "float", "0.3") + "  </mix>\n" + layer("Top", "Tops", "Base"))},
            {"open_pbr_coat",
             Shader("open_pbr_surface", Input("base_color", "color3", "0.03, 0.02, 0.02") +
                                            Input("specular_roughness", "float", "0.3") +
                                            Input("coat_weight", "float", "1") +
                                            Input("coat_roughness", "float", "0.1"))},
            {"open_pbr_thin_film_metal",
             Shader("open_pbr_surface", Input("base_color", "color3", "0.9, 0.6, 0.3") +
                                            Input("base_metalness", "float", "0.5") +
                                            Input("specular_roughness", "float", "0.2") +
                                            Input("thin_film_weight", "float", "0.7") +
                                            Input("thin_film_thickness", "float", "0.4") +
                                            Input("coat_weight", "float", "0.8"))},
            {"standard_surface_coat",
             Shader("standard_surface", Input("base_color", "color3", "0.02, 0.02, 0.03") +
                                            Input("specular_roughness", "float", "0.25") +
                                            Input("coat", "float", "1") + Input("coat_roughness", "float", "0.05"))},
            {"gltf_pbr_clearcoat",
             Shader("gltf_pbr", Input("base_color", "color3", "0.03, 0.03, 0.02") + Input("metallic", "float", "0") +
                                    Input("roughness", "float", "0.35") + Input("clearcoat", "float", "1") +
                                    Input("clearcoat_roughness", "float", "0.05"))},
            {"gltf_pbr_iridescence",
             Shader("gltf_pbr", Input("base_color", "color3", "0.2, 0.3, 0.6") + Input("metallic", "float", "0") +
                                    Input("roughness", "float", "0.25") + Input("iridescence", "float", "1") +
                                    Input("iridescence_thickness", "float", "420"))},
            {"gltf_pbr_iridescence_clearcoat",
             Shader("gltf_pbr", Input("base_color", "color3", "0.2, 0.3, 0.6") + Input("metallic", "float", "0") +
                                    Input("roughness", "float", "0.25") + Input("iridescence", "float", "1") +
                                    Input("iridescence_thickness", "float", "420") + Input("clearcoat", "float", "1"))},
            {"schlick_film_unit_mix",
             Bsdf(darkDiffuse +
                  Node("generalized_schlick_bsdf", "Coat",
                       Input("color0", "color3", "0.04, 0.04, 0.04") + Input("roughness", "vector2", "0.25, 0.25") +
                           Input("thinfilm_thickness", "float", "420") + Input("thinfilm_ior", "float", "1.3")) +
                  layer("Top", "Coat", "Base"))},
        };
        const std::vector<double> angles = {0.0, 25.0, 45.0, 60.0, 75.0, 85.0};
        const int directions = 4000, samples = 20000;
        int failures = 0;
        for (auto const& test : cases) {
            if (only && std::strcmp(only, test.name) != 0) continue;
            const auto path = dir / (std::string(test.name) + ".mtlx");
            { std::ofstream out(path); out << Document(test.body); }
            MDLMaterial original(path.string(), context, libraries, mdlPath, Settings(false));
            MDLMaterial split(path.string(), context, libraries, mdlPath, Settings(true));
            require(original.is_valid() && split.is_valid(), std::string("compile failed: ") + test.name);
            Result r;
            std::mt19937 azimuths(5);
            std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
            for (double degrees : angles) {
                const double theta = degrees * 3.14159265358979 / 180.0;
                const float phi = 6.2831853f * uniform(azimuths);
                const Float3 d(float(std::sin(theta) * std::cos(phi)), float(std::sin(theta) * std::sin(phi)),
                               float(-std::cos(theta)));
                Compare(original, split, Hit(d.normalize()), directions, samples, r);
            }
            // Float rounding of the parts' sum and of the weights' and tints'
            // product (1 / (1 - r) times 1 - r): a few ulps of the value.
            // The split's sample / evaluate agreement is the original's (or
            // better): the parts are the original's lobes.
            const size_t splitNodes = splits(path);
            // An SDK whose sampled and evaluated densities or sample weights differ for
            // the original (stock libbsdf: a multiple-scattering lobe's sample weight is
            // not its evaluated value over the pdf function's density) differs for the
            // split too: each check (densities; sample weights, values over the
            // sampled density) applies where the original agrees.
            const bool densities = r.pdfError[0] > 1e-2 || r.pdfError[1] <= r.pdfError[0] + 1e-3;
            const bool weights = r.pdfError[0] > 1e-2 || r.weightError[0] > 1e-2 ||
                                 r.weightError[1] <= r.weightError[0] + 1e-3;
            const bool consistent = densities && weights;
            const bool ok = r.valueError < 2e-5 && consistent && r.albedoGap < 5.0 && splitNodes > 0 && r.evaluations > 0;
            if (verbose || !ok)
                std::printf("%-28s %zu split | value rel %.2e abs %.2e | pdf change %.3f | weight error %.2e (unsplit "
                            "%.2e) pdf error %.2e (%.2e) | albedo gap %.2f sigma%s\n",
                            test.name, splitNodes, r.valueError, r.absoluteError, r.pdfChange, r.weightError[1],
                            r.weightError[0], r.pdfError[1], r.pdfError[0], r.albedoGap, ok ? "" : "  FAIL");
            if (!ok) ++failures;
        }
        require(failures == 0, std::to_string(failures) + " cases differ");
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("layer split exact\n");
    return 0;
}
