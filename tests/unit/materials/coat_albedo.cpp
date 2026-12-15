// Coat layering: directional albedo of coated open_pbr_surface and
// standard_surface through the full MaterialX -> MDL -> native pipeline,
// against the OpenPBR specification's layering (the coat-layering repair,
// docs/materialx_compatibility.md).
//
// Reference model (OpenPBR 1.1, "Coat"): the coat is layered over its
// substrate by albedo scaling in the outgoing direction only,
//
//     f = f_coat + T^2 (1 - E_coat(wo)) D f_sub,
//
// so a substrate of albedo b returns
//
//     A(wo) = E_coat(wo) + T^2 (1 - E_coat(wo)) D b,
//
// where E_coat is the coat lobe's own directional albedo, T^2 = coat_color
// (applied once: it already holds both passes) and D the coat darkening
// factor (1 - K) / (1 - b K), with MaterialX's graph's internal reflection
// coefficient K = 1 - (1 - F0) / ior^2 (standard_surface has no darkening:
// D = 1); the bases here are diffuse, whose K the coat-darkening repair
// leaves at that value (CheckDarkening covers metal bases). E_coat is measured from the same coat over a black base. For a
// smooth coat it must also follow the coat IOR's Fresnel reflectance: its
// cosine-weighted average is the hemispherical Fresnel albedo E_F(ior), and
// head-on it is F0. A white substrate under a white coat returns at most all
// the light (the white furnace).
//
// -s [spec...]: survey, print the tables with and without the repair (or
//     with the repair specs given; never fails),
//     with the single-scattering GGX albedo of the coat (true Fresnel) beside
//     them for rough coats.
// -d: the coat darkening checks alone.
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

std::string Color(std::array<double, 3> const& c)
{
    return Number(c[0]) + ", " + Number(c[1]) + ", " + Number(c[2]);
}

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

using Rgb = std::array<double, 3>;

// The mean sampled weight per channel (reflection only: the surfaces are opaque).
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

// Unpolarized Fresnel reflectance from outside; eta = n_t / n_i.
double Fresnel(double cosI, double eta)
{
    const double sin2T = (1.0 - cosI * cosI) / (eta * eta);
    if (sin2T >= 1.0) return 1.0;
    const double cosT = std::sqrt(1.0 - sin2T);
    const double rs = (cosI - eta * cosT) / (cosI + eta * cosT);
    const double rp = (eta * cosI - cosT) / (eta * cosI + cosT);
    return 0.5 * (rs * rs + rp * rp);
}

// Gauss-Legendre nodes and weights on [0, 1].
void Legendre(int n, std::vector<double>& x, std::vector<double>& w)
{
    x.assign(n, 0.0);
    w.assign(n, 0.0);
    for (int i = 0; i < n; ++i) {
        double z = std::cos(kPi * (i + 0.75) / (n + 0.5)), dp = 0.0;
        for (int iteration = 0; iteration < 100; ++iteration) {
            double p0 = 1.0, p1 = 0.0;
            for (int k = 1; k <= n; ++k) {
                const double p2 = p1;
                p1 = p0;
                p0 = ((2.0 * k - 1.0) * z * p1 - (k - 1.0) * p2) / k;
            }
            dp = n * (z * p0 - p1) / (z * z - 1.0);
            const double step = p0 / dp;
            z -= step;
            if (std::abs(step) < 1e-15) break;
        }
        x[i] = 0.5 * (z + 1.0);
        w[i] = 1.0 / ((1.0 - z * z) * dp * dp);
    }
}

// The hemispherical (cosine-weighted) Fresnel albedo E_F(eta).
double FresnelAlbedo(double eta)
{
    std::vector<double> x, w;
    Legendre(256, x, w);
    double sum = 0.0;
    for (size_t i = 0; i < x.size(); ++i) sum += w[i] * 2.0 * x[i] * Fresnel(x[i], eta);
    return sum;
}

// The single-scattering albedo of a GGX dielectric reflection of roughness
// alpha with true Fresnel (height-correlated Smith masking), at cos(theta_o)
// = mu: the coat lobe the specification describes, without the light the
// microsurface scatters more than once.
double GgxAlbedo(double mu, double alpha, double eta)
{
    if (alpha <= 0.0) return Fresnel(mu, eta);
    const double a2 = alpha * alpha;
    auto lambda = [&](double c) {
        const double t2 = (1.0 - c * c) / std::max(c * c, 1e-12);
        return 0.5 * (std::sqrt(1.0 + a2 * t2) - 1.0);
    };
    const double so = std::sqrt(std::max(0.0, 1.0 - mu * mu));
    std::vector<double> x, w;
    Legendre(96, x, w);
    double sum = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double mi = x[i], si = std::sqrt(std::max(0.0, 1.0 - mi * mi));
        for (size_t j = 0; j < x.size(); ++j) {
            const double phi = 2.0 * kPi * x[j];
            // wo = (so, 0, mu), wi = (si cos phi, si sin phi, mi)
            double hx = so + si * std::cos(phi), hy = si * std::sin(phi), hz = mu + mi;
            const double len = std::sqrt(hx * hx + hy * hy + hz * hz);
            hx /= len; hy /= len; hz /= len;
            const double cosH = hz, cosOH = so * hx + mu * hz;
            const double d = a2 / (kPi * std::pow(cosH * cosH * (a2 - 1.0) + 1.0, 2.0));
            const double g = 1.0 / (1.0 + lambda(mu) + lambda(mi));
            const double f = d * g * Fresnel(cosOH, eta) / (4.0 * mu * mi);
            sum += w[i] * w[j] * 2.0 * kPi * f * mi;
        }
    }
    return sum;
}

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
        const auto path = dir / ("coat_" + std::to_string(serial++) + ".mtlx");
        {
            std::ofstream out(path);
            out << document;
        }
        auto material = std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, Settings(repairs));
        require(material->is_valid(), "compile failed: " + path.string());
        return material;
    }
};

// A coated surface: the coat's IOR, roughness and colour over a diffuse base
// of colour `base` (black for the coat alone), no specular layer.
struct Coat {
    bool standardSurface = false;
    double ior = 1.5, roughness = 0.0;
    Rgb color{1.0, 1.0, 1.0};
    double darkening = 1.0;
};

std::string CoatedDocument(Coat const& coat, Rgb const& base)
{
    if (coat.standardSurface)
        return Document("standard_surface",
                        Input("base", "float", "1") + Input("base_color", "color3", Color(base)) +
                            Input("diffuse_roughness", "float", "0") + Input("specular", "float", "0") +
                            Input("coat", "float", "1") + Input("coat_color", "color3", Color(coat.color)) +
                            Input("coat_roughness", "float", Number(coat.roughness)) +
                            Input("coat_IOR", "float", Number(coat.ior)));
    return Document("open_pbr_surface",
                    Input("base_weight", "float", "1") + Input("base_color", "color3", Color(base)) +
                        Input("base_diffuse_roughness", "float", "0") + Input("base_metalness", "float", "0") +
                        Input("specular_weight", "float", "0") + Input("coat_weight", "float", "1") +
                        Input("coat_color", "color3", Color(coat.color)) +
                        Input("coat_roughness", "float", Number(coat.roughness)) +
                        Input("coat_ior", "float", Number(coat.ior)) +
                        Input("coat_darkening", "float", Number(coat.darkening)));
}

// The specification's albedo of a substrate `b` under a coat of albedo `e`.
Rgb Expected(Coat const& coat, double e, Rgb const& b)
{
    Rgb a{};
    const double f0 = std::pow((coat.ior - 1.0) / (coat.ior + 1.0), 2.0);
    const double k = 1.0 - (1.0 - f0) / (coat.ior * coat.ior);
    for (int c = 0; c < 3; ++c) {
        const double dark = coat.standardSurface ? 1.0 : 1.0 + coat.darkening * ((1.0 - k) / (1.0 - b[c] * k) - 1.0);
        a[c] = e + coat.color[c] * (1.0 - e) * dark * b[c];
    }
    return a;
}

constexpr std::array<double, 7> kAngles = {0.0, 30.0, 45.0, 60.0, 70.0, 80.0, 85.0};

const char* Kind(Coat const& coat) { return coat.standardSurface ? "standard_surface" : "open_pbr_surface"; }

int Check(Harness& h, bool survey, std::vector<std::string> specs)
{
    const int count = survey ? 40000 : 20000;
    const Rgb white{1.0, 1.0, 1.0}, colored{0.8, 0.4, 0.1}, black{0.0, 0.0, 0.0};
    std::vector<Coat> coats;
    for (double ior : {1.2, 1.5, 2.0})
        for (double roughness : {0.0, 0.3, 0.6}) coats.push_back({false, ior, roughness});
    coats.push_back({false, 1.5, 0.0, {0.9, 0.6, 0.3}});
    coats.push_back({false, 1.05, 0.0});
    coats.push_back({true, 1.5, 0.0});
    coats.push_back({true, 1.5, 0.4});
    coats.push_back({true, 1.5, 0.1}); // standard_surface's default coat roughness
    coats.push_back({false, 1.6, 0.1}); // open_pbr_surface's default coat IOR
    coats.push_back({true, 1.2, 0.0});
    if (specs.empty())
        specs = survey ? std::vector<std::string>{"all", "all,-coat-layering"} : std::vector<std::string>{"all"};
    int failures = 0;
    std::vector<double> gx, gw;
    Legendre(12, gx, gw);
    for (auto const& spec : specs) {
        if (survey) std::printf("== repairs: %s\n", spec.c_str());
        for (auto const& coat : coats) {
            const double alpha = coat.roughness * coat.roughness;
            const double f0 = std::pow((coat.ior - 1.0) / (coat.ior + 1.0), 2.0);
            auto alone = h.Compile(CoatedDocument(coat, black), spec);
            auto overWhite = h.Compile(CoatedDocument(coat, white), spec);
            auto overColored = h.Compile(CoatedDocument(coat, colored), spec);
            std::printf("%s coat ior %.2f roughness %.2f colour %s\n", Kind(coat), coat.ior, coat.roughness,
                        Color(coat.color).c_str());
            if (survey)
                std::printf("  deg  E_coat  E_ggx1  | white   expect  | coloured (mean) expect  "
                            "spec(E_ggx1)\n");
            for (double degrees : kAngles) {
                const double mu = std::cos(degrees * kPi / 180.0);
                const double e = Mean(Albedo(*alone, degrees, count));
                const Rgb w = Albedo(*overWhite, degrees, count), c = Albedo(*overColored, degrees, count);
                const Rgb ew = Expected(coat, e, white), ec = Expected(coat, e, colored);
                const double ggx = GgxAlbedo(mu, alpha, coat.ior);
                if (survey) {
                    std::printf("  %3.0f  %.4f  %.4f  | %.4f  %.4f  | %.4f  %.4f  %.4f\n", degrees, e, ggx, Mean(w),
                                Mean(ew), Mean(c), Mean(ec), Mean(Expected(coat, ggx, colored)));
                    continue;
                }
                // The white furnace (an untinted coat over a white base).
                const bool untinted = coat.color == white;
                const double furnace = Mean(w);
                // The layering: smooth coats within sampling noise and the
                // 0.007 by which libbsdf's smooth lobe of a large exponent (IOR
                // 1.05) reflects less than its curve; rough coats within the
                // noise and the interpolation of the lobe's measured albedo
                // (coat_albedo_table.h), which the base is attenuated by (the
                // analytic estimate it replaces erred by up to 0.035).
                const double tolerance = coat.roughness == 0.0 ? 0.008 : 0.012;
                double off = 0.0;
                for (int k = 0; k < 3; ++k)
                    off = std::max({off, std::abs(w[k] - ew[k]), std::abs(c[k] - ec[k])});
                const bool ok = (!untinted || furnace <= 1.004) && off <= tolerance;
                if (!ok)
                    std::printf("  %3.0f deg: E_coat %.4f, white %.4f %.4f %.4f (expected %.4f %.4f %.4f), coloured "
                                "%.4f %.4f %.4f (expected %.4f %.4f %.4f)  FAIL\n",
                                degrees, e, w[0], w[1], w[2], ew[0], ew[1], ew[2], c[0], c[1], c[2], ec[0], ec[1],
                                ec[2]);
                failures += !ok;
            }
            if (survey || coat.roughness != 0.0) continue;
            // A smooth coat's own albedo: F0 head-on, and on average the
            // hemispherical Fresnel albedo of its IOR.
            double average = 0.0;
            for (size_t i = 0; i < gx.size(); ++i) {
                const double degrees = std::acos(gx[i]) * 180.0 / kPi;
                average += gw[i] * 2.0 * gx[i] * Mean(Albedo(*alone, degrees, 2000));
            }
            const double headOn = Mean(Albedo(*alone, 0.0, 40000));
            const double ef = FresnelAlbedo(coat.ior);
            const bool ok = std::abs(headOn - f0) <= 1.5e-3 && std::abs(average - ef) <= 0.06 * ef + 2e-4;
            std::printf("  head-on %.5f (F0 %.5f), average %.5f (E_F %.5f)%s\n", headOn, f0, average, ef,
                        ok ? "" : "  FAIL");
            failures += !ok;
        }
    }
    return failures;
}
// A metal (base_metalness 1, specular_weight 1) of colour `base` and
// specular roughness `roughness` under a coat of weight `weight`.
std::string CoatedMetalDocument(Rgb const& base, double roughness, double weight, double coatIor,
                                double coatRoughness, double metalness = 1.0)
{
    return Document("open_pbr_surface",
                    Input("base_weight", "float", "1") + Input("base_color", "color3", Color(base)) +
                        Input("base_metalness", "float", Number(metalness)) + Input("specular_weight", "float", "1") +
                        Input("specular_roughness", "float", Number(roughness)) +
                        Input("coat_weight", "float", Number(weight)) + Input("coat_roughness", "float",
                                                                              Number(coatRoughness)) +
                        Input("coat_ior", "float", Number(coatIor)) + Input("coat_darkening", "float", "1"));
}

// Coat darkening (the coat-darkening repair): the specification's internal
// reflection coefficient K = lerp(K_s, K_r, r_b). Head-on under a smooth coat
// K_s = F0 and the coat reflects E = F0, so a base of measured head-on albedo
// b (the same base uncoated) and albedo estimate E_b = base_color returns
//     F0 + (1 - F0) b (1 - K) / (1 - E_b K),
// r_b = specular_roughness for a metal; K_r = 1 - (1 - F0) / ior^2.
int CheckDarkening(Harness& h, bool survey)
{
    const int count = 80000;
    const double ior = 1.5, f0 = std::pow((ior - 1.0) / (ior + 1.0), 2.0), kr = 1.0 - (1.0 - f0) / (ior * ior);
    const Rgb gold{1.0, 0.766, 0.336}, white{1.0, 1.0, 1.0};
    int failures = 0;
    std::printf("coat darkening: metal under a smooth coat of ior %.2f, head-on\n", ior);
    for (double roughness : {0.0, 0.5, 1.0}) {
        auto bare = h.Compile(CoatedMetalDocument(gold, roughness, 0.0, ior, 0.0), "all");
        auto with = h.Compile(CoatedMetalDocument(gold, roughness, 1.0, ior, 0.0), "all");
        auto without = h.Compile(CoatedMetalDocument(gold, roughness, 1.0, ior, 0.0), "all,-coat-darkening");
        const Rgb b = Albedo(*bare, 0.0, count), a = Albedo(*with, 0.0, count), a0 = Albedo(*without, 0.0, count);
        const double k = f0 + (kr - f0) * roughness;
        Rgb expected{}, library{};
        double off = 0.0, offLibrary = 0.0, changed = 0.0;
        for (int c = 0; c < 3; ++c) {
            expected[c] = f0 + (1.0 - f0) * b[c] * (1.0 - k) / (1.0 - gold[c] * k);
            library[c] = f0 + (1.0 - f0) * b[c] * (1.0 - kr) / (1.0 - gold[c] * kr);
            off = std::max(off, std::abs(a[c] - expected[c]));
            offLibrary = std::max(offLibrary, std::abs(a0[c] - library[c]));
            changed = std::max(changed, std::abs(a[c] - a0[c]));
        }
        std::printf("  roughness %.1f: base %.4f %.4f %.4f | after %.4f %.4f %.4f (spec %.4f %.4f %.4f) | before "
                    "%.4f %.4f %.4f (library K %.4f %.4f %.4f)\n",
                    roughness, b[0], b[1], b[2], a[0], a[1], a[2], expected[0], expected[1], expected[2], a0[0],
                    a0[1], a0[2], library[0], library[1], library[2]);
        if (survey) continue;
        // A rough base (r_b = 1) keeps the library's K: the same program.
        const bool ok = off <= 0.006 && offLibrary <= 0.006 && (roughness < 1.0 || changed <= 1e-6);
        if (!ok) std::printf("  FAIL (off %.4f, library off %.4f, changed %.2g)\n", off, offLibrary, changed);
        failures += !ok;
    }
    // A coated dielectric whose specular layer matches the coat IOR (F_s = 0,
    // r_b = 1): the value of K is the library's.
    {
        const Rgb colored{0.8, 0.4, 0.1};
        auto with = h.Compile(CoatedMetalDocument(colored, 0.0, 1.0, ior, 0.0, 0.0), "all");
        auto without = h.Compile(CoatedMetalDocument(colored, 0.0, 1.0, ior, 0.0, 0.0), "all,-coat-darkening");
        double changed = 0.0;
        for (double degrees : {0.0, 45.0, 80.0}) {
            const Rgb a = Albedo(*with, degrees, 20000), a0 = Albedo(*without, degrees, 20000);
            for (int c = 0; c < 3; ++c) changed = std::max(changed, std::abs(a[c] - a0[c]));
        }
        const bool ok = changed <= 2e-3;
        std::printf("  dielectric base (r_b = 1): largest change %.5f%s\n", changed, ok || survey ? "" : "  FAIL");
        failures += !(ok || survey);
    }
    // Energy: a white smooth metal under smooth and rough coats.
    for (double coatRoughness : {0.0, 0.3}) {
        auto furnace = h.Compile(CoatedMetalDocument(white, 0.0, 1.0, ior, coatRoughness), "all");
        double largest = 0.0;
        for (double degrees : kAngles) largest = std::max(largest, Mean(Albedo(*furnace, degrees, 20000)));
        const bool ok = largest <= 1.004;
        std::printf("  white metal furnace, coat roughness %.1f: largest %.4f%s\n", coatRoughness, largest,
                    ok || survey ? "" : "  FAIL");
        failures += !(ok || survey);
    }
    return failures;
}
} // namespace

// -e: the coat lobe's albedo alone (over a black base) on a grid of IOR,
// roughness and angle, one line per IOR and roughness.
void LobeGrid(Harness& h, std::string const& repairs)
{
    const std::vector<double> angles{0, 20, 40, 50, 60, 65, 70, 75, 80, 83, 86, 88};
    std::printf("angles");
    for (double a : angles) std::printf(" %g", a);
    std::printf("\n");
    for (double ior : {1.05, 1.2, 1.5, 2.0, 2.5})
        for (double roughness : {0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0}) {
            auto alone = h.Compile(CoatedDocument({false, ior, roughness}, {0.0, 0.0, 0.0}), repairs);
            std::printf("%g %g", ior, roughness);
            for (double a : angles) std::printf(" %.5f", Mean(Albedo(*alone, a, 20000)));
            std::printf("\n");
        }
}

int main(int argc, char** argv)
{
    Harness h;
    h.libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    h.mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!h.libraries || !*h.libraries || !h.mdlPath || !*h.mdlPath) return 77;
    const bool survey = argc > 1 && std::strcmp(argv[1], "-s") == 0;
    try {
        require(h.context.is_valid(), "MDL context initialization failed");
        h.dir = std::filesystem::temp_directory_path() / "prism-coat-albedo";
        std::filesystem::create_directories(h.dir);
        if (argc > 1 && std::strcmp(argv[1], "-e") == 0) {
            LobeGrid(h, argc > 2 ? argv[2] : "all");
            return 0;
        }
        if (argc > 1 && std::strcmp(argv[1], "-d") == 0) return CheckDarkening(h, false) ? 1 : 0;
        const int failures = Check(h, survey, std::vector<std::string>(argv + std::min(argc, 2), argv + argc)) +
                             CheckDarkening(h, survey);
        std::filesystem::remove_all(h.dir);
        require(failures == 0, std::to_string(failures) + " coat albedos off");
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("coat albedo ok\n");
    return 0;
}
