// Specular layering: directional albedo of open_pbr_surface and
// standard_surface dielectrics (a specular layer over a diffuse base) through
// the full MaterialX -> MDL -> native pipeline, against the OpenPBR
// specification's layering (the specular-layering repair,
// docs/materialx_compatibility.md).
//
// Reference model (OpenPBR 1.1, "Dielectric base"; standard_surface's
// specular layer is layered the same way): the specular reflection is layered
// over the diffuse base by albedo scaling in the outgoing direction only,
//
//     f = f_spec + (1 - E_spec(wo)) f_diffuse,
//
// so a diffuse base of albedo b returns
//
//     A(wo) = E_spec(wo) + (1 - E_spec(wo)) b,
//
// with E_spec the specular lobe's own directional albedo, measured from the
// same surface over a black base. A white base returns at most all the light
// (the white furnace). The light the library's layering loses on the way in
// counts once: head-on, an IOR 1.5 specular layer over a white base returns
// 1, not about 0.96.
//
// An anisotropic lobe's albedo depends on the outgoing direction's azimuth in
// its tangent frame: with anisotropy 0.9 at 80 degrees, from 0.24 along the
// tangent to 0.41 across it. The base follows the lobe at each azimuth (the
// tangent along, across and at 45 degrees to the incidence plane).
//
// Transmission and subsurface stay on the library's layering: a base of
// transmission_weight (or subsurface_weight) 0.5 changes by half of what the
// opaque base changes (the reflected light of the diffuse half only), and a
// fully transmissive base does not change.
//
// -s [spec...]: survey, print the tables with and without the repair (or
//     with the repair specs given; never fails).
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;

void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

std::string Document(std::string const& node, std::string const& inputs)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n  <" + node +
           " name=\"Surface\" type=\"surfaceshader\">\n" + inputs + "  </" + node +
           ">\n  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

std::string Number(double value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

using Rgb = std::array<double, 3>;

std::string Color(Rgb const& c) { return Number(c[0]) + ", " + Number(c[1]) + ", " + Number(c[2]); }

// A hit on the plane z = 0 (normal +z) from above, at `degrees` from the normal.
RayHit Hit(double degrees)
{
    const double theta = degrees * kPi / 180.0;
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

// The mean sampled weight per channel of the reflected samples.
Rgb Albedo(MDLMaterial& material, double degrees, int count)
{
    const RayHit hit = Hit(degrees);
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    Material::PreparedShadingContext context;
    require(material.prepare(hit, context), "prepare failed");
    context.hasXi = true;
    unsigned seed = 7;
    Rgb sum{};
    for (int i = 0; i < count; ++i) {
        for (float& x : context.xi) x = uniform(generator);
        const BRDFSample b = material.samplePrepared(hit, seed, context);
        if (!b.scattered || b.null_event || dot(b.wi, hit.n_g) <= 0.0f) continue;
        for (int c = 0; c < 3; ++c) sum[c] += b.color[c];
    }
    for (double& s : sum) s /= count;
    return sum;
}

double Mean(Rgb const& v) { return (v[0] + v[1] + v[2]) / 3.0; }

prism::MaterialSettings Settings(std::string const& repairs)
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    // The documents' untagged colours are the albedos the checks expect.
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    settings.materialxRepairs = repairs;
    settings.generationCache = false;
    return settings;
}

struct Harness {
    mdl::Context context;
    const char* libraries = nullptr;
    const char* mdlPath = nullptr;
    std::filesystem::path dir;
    int serial = 0;

    std::unique_ptr<MDLMaterial> Compile(std::string const& document, std::string const& repairs)
    {
        const auto path = dir / ("specular_" + std::to_string(serial++) + ".mtlx");
        {
            std::ofstream out(path);
            out << document;
        }
        auto material = std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, Settings(repairs));
        require(material->is_valid(), "compile failed: " + path.string());
        return material;
    }
};

// A dielectric: a specular layer of the given IOR, roughness and weight over
// a diffuse base, without a coat.
struct Specular {
    bool standardSurface = false;
    double ior = 1.5, roughness = 0.0, weight = 1.0;
    Rgb color{1.0, 1.0, 1.0}; // specular_color
    double transmission = 0.0, subsurface = 0.0, coat = 0.0;
    double anisotropy = 0.0;
    std::string tangent = "1, 0, 0"; // the incidence plane is x-z
};

// The anisotropy and the tangent, where the lobe has an anisotropy.
std::string Anisotropy(Specular const& s)
{
    if (s.anisotropy == 0.0) return "";
    if (s.standardSurface)
        return Input("specular_anisotropy", "float", Number(s.anisotropy)) + Input("tangent", "vector3", s.tangent);
    return Input("specular_roughness_anisotropy", "float", Number(s.anisotropy)) +
           Input("geometry_tangent", "vector3", s.tangent);
}

std::string SpecularDocument(Specular const& s, Rgb const& base)
{
    if (s.standardSurface)
        return Document("standard_surface",
                        Input("base", "float", "1") + Input("base_color", "color3", Color(base)) +
                            Input("diffuse_roughness", "float", "0") + Input("specular", "float", Number(s.weight)) +
                            Input("specular_color", "color3", Color(s.color)) +
                            Input("specular_roughness", "float", Number(s.roughness)) +
                            Input("specular_IOR", "float", Number(s.ior)) +
                            Input("transmission", "float", Number(s.transmission)) +
                            Input("subsurface", "float", Number(s.subsurface)) + Input("coat", "float", Number(s.coat)) +
                            Anisotropy(s));
    return Document("open_pbr_surface",
                    Input("base_weight", "float", "1") + Input("base_color", "color3", Color(base)) +
                        Input("base_diffuse_roughness", "float", "0") + Input("base_metalness", "float", "0") +
                        Input("specular_weight", "float", Number(s.weight)) +
                        Input("specular_color", "color3", Color(s.color)) +
                        Input("specular_roughness", "float", Number(s.roughness)) +
                        Input("specular_ior", "float", Number(s.ior)) +
                        Input("transmission_weight", "float", Number(s.transmission)) +
                        Input("subsurface_weight", "float", Number(s.subsurface)) +
                        Input("coat_weight", "float", Number(s.coat)) + Anisotropy(s));
}

constexpr std::array<double, 7> kAngles = {0.0, 30.0, 45.0, 60.0, 70.0, 80.0, 85.0};

const char* Kind(Specular const& s) { return s.standardSurface ? "standard_surface" : "open_pbr_surface"; }

int Check(Harness& h, bool survey, std::vector<std::string> specs)
{
    const int count = survey ? 40000 : 20000;
    const Rgb white{1.0, 1.0, 1.0}, colored{0.8, 0.4, 0.1}, black{0.0, 0.0, 0.0};
    std::vector<Specular> cases;
    for (double ior : {1.3, 1.5, 2.0})
        for (double roughness : {0.0, 0.3, 0.6}) cases.push_back({false, ior, roughness});
    cases.push_back({false, 1.5, 0.2, 0.5});                  // specular_weight 0.5
    cases.push_back({false, 1.5, 0.0, 1.0, {0.9, 0.6, 0.3}}); // tinted: the attenuation stays untinted
    cases.push_back({false, 1.5, 0.9});
    cases.push_back({true, 1.5, 0.0});
    cases.push_back({true, 1.5, 0.4});
    cases.push_back({true, 1.5, 0.2, 0.5}); // specular 0.5: the lobe's weight
    // Anisotropic: the tangent along, across and at 45 degrees to the incidence plane.
    for (const char* tangent : {"1, 0, 0", "0, 1, 0", "0.70710678, 0.70710678, 0"}) {
        Specular anisotropic{false, 1.5, 0.3};
        anisotropic.anisotropy = 0.9;
        anisotropic.tangent = tangent;
        cases.push_back(anisotropic);
        anisotropic.standardSurface = true;
        cases.push_back(anisotropic);
    }
    if (specs.empty())
        specs = survey ? std::vector<std::string>{"all", "all,-specular-layering"} : std::vector<std::string>{"all"};
    int failures = 0;
    for (auto const& spec : specs) {
        if (survey) std::printf("== repairs: %s\n", spec.c_str());
        for (auto const& s : cases) {
            auto alone = h.Compile(SpecularDocument(s, black), spec);
            auto overWhite = h.Compile(SpecularDocument(s, white), spec);
            auto overColored = h.Compile(SpecularDocument(s, colored), spec);
            std::printf("%s specular ior %.2f roughness %.2f weight %.2f colour %s", Kind(s), s.ior, s.roughness,
                        s.weight, Color(s.color).c_str());
            if (s.anisotropy != 0.0) std::printf(" anisotropy %.2f tangent %s", s.anisotropy, s.tangent.c_str());
            std::printf("\n");
            if (survey) std::printf("  deg  E_spec  | white   expect  | coloured (mean) expect\n");
            for (double degrees : kAngles) {
                // The lobe's albedo, untinted: over a black base the tint
                // scales the lobe, while the base is attenuated by the
                // untinted albedo; a white specular colour measures it.
                Specular untinted = s;
                untinted.color = white;
                auto lobe = s.color == white ? nullptr : h.Compile(SpecularDocument(untinted, black), spec);
                const Rgb tinted = Albedo(*alone, degrees, count);
                const double e = lobe ? Mean(Albedo(*lobe, degrees, count)) : Mean(tinted);
                const Rgb w = Albedo(*overWhite, degrees, count), c = Albedo(*overColored, degrees, count);
                Rgb ew{}, ec{};
                for (int k = 0; k < 3; ++k) {
                    ew[k] = tinted[k] + (1.0 - e) * white[k];
                    ec[k] = tinted[k] + (1.0 - e) * colored[k];
                }
                if (survey) {
                    std::printf("  %3.0f  %.4f  | %.4f  %.4f  | %.4f  %.4f\n", degrees, e, Mean(w), Mean(ew), Mean(c),
                                Mean(ec));
                    continue;
                }
                // Smooth layers within sampling noise; rough ones within the
                // noise and the interpolation of the lobe's measured albedo
                // (specular_albedo_table.h), which the base is attenuated by.
                // Anisotropic ones are looked up at the roughness along k1 plus
                // the measured anisotropic correction
                // (specular_anisotropy_table.h); without the correction the
                // lobe's curve (at the average roughness) and libbsdf's
                // multiscatter term (at the geometric mean) left up to 0.011
                // at anisotropy 0.9, with the average roughness 0.09 to 0.30.
                const double tolerance = s.roughness == 0.0 ? 0.008 : 0.012;
                double off = 0.0;
                for (int k = 0; k < 3; ++k)
                    off = std::max({off, std::abs(w[k] - ew[k]), std::abs(c[k] - ec[k])});
                const double furnace = Mean(w);
                const bool ok = (s.color != white || furnace <= 1.004) && off <= tolerance;
                if (!ok)
                    std::printf("  %3.0f deg: E_spec %.4f, white %.4f %.4f %.4f (expected %.4f %.4f %.4f), coloured "
                                "%.4f %.4f %.4f (expected %.4f %.4f %.4f)  FAIL\n",
                                degrees, e, w[0], w[1], w[2], ew[0], ew[1], ew[2], c[0], c[1], c[2], ec[0], ec[1],
                                ec[2]);
                failures += !ok;
            }
        }
    }
    return failures;
}

// Only the diffuse part of a mixed base changes: half the opaque change for
// transmission or subsurface 0.5, none for a fully transmissive base; and a
// coated dielectric stays within the white furnace.
int CheckMixedBases(Harness& h, bool survey)
{
    // The two programs sample independently; the difference's noise is
    // about 0.0016 at this count (half the samples transmit).
    const int count = 200000;
    const Rgb white{1.0, 1.0, 1.0};
    int failures = 0;
    std::printf("mixed bases (white base, specular ior 1.5, roughness 0.2)\n");
    for (bool standardSurface : {false, true}) {
        auto change = [&](Specular const& s, double degrees) {
            auto with = h.Compile(SpecularDocument(s, white), "all");
            auto without = h.Compile(SpecularDocument(s, white), "all,-specular-layering");
            return Mean(Albedo(*with, degrees, count)) - Mean(Albedo(*without, degrees, count));
        };
        for (double degrees : {0.0, 60.0}) {
            Specular opaque{standardSurface, 1.5, 0.2};
            Specular transmissive = opaque, subsurface = opaque, glass = opaque;
            transmissive.transmission = 0.5;
            subsurface.subsurface = 0.5;
            glass.transmission = 1.0;
            const double d = change(opaque, degrees), dt = change(transmissive, degrees),
                         ds = change(subsurface, degrees), dg = change(glass, degrees);
            const bool ok = d > 0.01 && std::abs(dt - 0.5 * d) <= 0.005 && std::abs(ds - 0.5 * d) <= 0.005 &&
                            std::abs(dg) <= 1e-6;
            std::printf("  %s %2.0f deg: opaque %+.4f, transmission 0.5 %+.4f, subsurface 0.5 %+.4f, glass %+.2g%s\n",
                        standardSurface ? "standard_surface" : "open_pbr_surface", degrees, d, dt, ds, dg,
                        ok || survey ? "" : "  FAIL");
            failures += !(ok || survey);
        }
    }
    // Energy under a coat (its IOR below and above the specular IOR).
    for (double coatIor : {1.3, 1.6}) {
        Specular coated{false, 1.5, 0.3};
        coated.coat = 1.0;
        std::string doc = SpecularDocument(coated, white);
        doc.insert(doc.find("  </open_pbr_surface>"), Input("coat_ior", "float", Number(coatIor)) +
                                                          Input("coat_roughness", "float", "0.1"));
        auto furnace = h.Compile(doc, "all");
        double largest = 0.0;
        for (double degrees : kAngles) largest = std::max(largest, Mean(Albedo(*furnace, degrees, 20000)));
        const bool ok = largest <= 1.004;
        std::printf("  coated white furnace, coat ior %.1f: largest %.4f%s\n", coatIor, largest,
                    ok || survey ? "" : "  FAIL");
        failures += !(ok || survey);
    }
    return failures;
}
} // namespace

int main(int argc, char** argv)
{
    Harness h;
    h.libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    h.mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!h.libraries || !*h.libraries || !h.mdlPath || !*h.mdlPath) return 77;
    const bool survey = argc > 1 && std::strcmp(argv[1], "-s") == 0;
    try {
        require(h.context.is_valid(), "MDL context initialization failed");
        h.dir = std::filesystem::temp_directory_path() / "prism-specular-albedo";
        std::filesystem::create_directories(h.dir);
        const int failures = Check(h, survey, std::vector<std::string>(argv + std::min(argc, 2), argv + argc)) +
                             CheckMixedBases(h, survey);
        std::filesystem::remove_all(h.dir);
        require(failures == 0, std::to_string(failures) + " specular albedos off");
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("specular albedo ok\n");
    return 0;
}
