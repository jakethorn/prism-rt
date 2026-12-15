// Measures the directional albedo of the specular lobe the specular-layering
// repair attenuates its diffuse base by (docs/materialx_compatibility_details.md,
// "Specular layering"), through the full MaterialX -> MDL -> native pipeline:
// an open_pbr_surface over a black base, whose BSDF is the reflection lobe
// alone, the rough-dielectric-reflection repair's curve over libbsdf's GGX
// lobe (multiscatter included). It writes the table the repair looks up
// (src/material/materialx/repairs/specular_albedo_table.h).
//
// The lobe is libbsdf's custom_curve_layer over microfacet_ggx_smith_bsdf
// with normal reflectivity N = F0 g(alpha), grazing reflectivity 1 and
// exponent 5 - alpha. The curve N + (1 - N) (1 - k.h)^X is affine in N, so
// the albedo is affine in F0 at a given alpha and cosine: two tables, at
// F0 = 0.04 (IOR 1.5) and F0 = 0.25 (IOR 3), give every F0 by linear
// interpolation (and extrapolation); -c checks that against other IORs.
//
// --coat: the coat's table instead (src/material/materialx/repairs/coat_albedo_table.h),
// for the coat-layering repair. Its lobe is the same custom_curve_layer over
// the GGX lobe (prism_dielectric_reflection, layer_split_helpers.h), but the
// repair scales the curve's exponent by p(ior) / 5 (prism_coat_exponent), so
// the lobe is not a function of alpha and F0 alone and the two F0 tables do
// not apply. The repair knows the curve itself: its normal reflectivity N,
// grazing reflectivity G and (scaled) exponent X. As the curve
//     c(x) = N + (G - N) (1 - x)^X = N + (G - N) w_X(x)
// is affine in N and G, and libbsdf weights the lobe by c linearly, the
// lobe's albedo is
//     E(mu, alpha) = N E_1(mu, alpha) + (G - N) E_w(mu, alpha, X),
// E_1 the albedo under the constant curve 1 (N = G = 1) and E_w under w_X
// (N = 0, G = 1). The header holds E_1 on the cosine and roughness axes and
// E_w on those and on X, ln(X / kXMin) / ln(kXMax / kXMin) uniform; X beyond
// [kXMin, kXMax] (3 to 32) takes the nearest end (the repair's X is (5 - alpha) p / 5,
// 3.6 to 5.1 for IOR 1.3 to 3 and 24 at IOR 1.01). Each measurement compiles
// a prism_dielectric_reflection node with that curve; -c checks the
// decomposition and the lookup against coated open_pbr_surface and
// standard_surface over a black base.
//
// --anisotropic: the anisotropic specular lobe's correction table instead
// (src/material/materialx/repairs/specular_anisotropy_table.h): the measured
// albedo minus the isotropic table's lookup at the roughness along k1, over
// the cosine, t = cos^2 of k1's azimuth from the major axis, the major
// roughness A and the ratio rho = minor / major (see AnisotropicLobeDocument);
// -c also checks off-grid lobes.
//
// Usage: prism_specular_albedo_table [--coat | --anisotropic] [-c] [-n samples] [-m cosines] [-a roughnesses] [-x exponents]
//                                   [-pm power] [-pa power] [-o table.h]
//   -o: write the header (default: print the tables and the interpolation
//       error against a finer grid; never fails).
//   -c: check the affinity in F0 at IOR 1.2, 2.0 and 4.0 (--coat: the coat
//       lookup against coated surfaces).
//   -m, -a, -x: the number of cosines, roughnesses and coat exponents
//       (default 32, 17 and 11);
//   -pm, -pa: the axes' powers (default 2 and 3; --coat: 2 and 4).
// Entries are measured in parallel, each with its own random numbers, so the
// output does not depend on the thread count.
// Needs prism_env.sh (PRISM_MATERIALX_LIBRARY_PATH, PRISM_MATERIALX_MDL).
#include "material/materialx/repairs/layer_split_helpers.h"
#include "material/materialx/repairs/specular_albedo_table.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <tbb/parallel_for.h>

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
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Number(double value)
{
    char text[40];
    std::snprintf(text, sizeof(text), "%.9g", value);
    return text;
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

// The specular lobe alone: a black, opaque base.
std::string LobeDocument(double alpha, double ior)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n" +
           Input("base_weight", "float", "1") + Input("base_color", "color3", "0, 0, 0") +
           Input("base_metalness", "float", "0") + Input("specular_weight", "float", "1") +
           Input("specular_color", "color3", "1, 1, 1") +
           Input("specular_roughness", "float", Number(std::sqrt(alpha))) +
           Input("specular_ior", "float", Number(ior)) +
           "  </open_pbr_surface>\n  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// The coat's lobe alone, with the curve (N, G, X): prism_dielectric_reflection
// with its definition from the repairs' helpers.
std::string CoatLobeDocument(double alpha, double normal, double grazing, double exponent)
{
    const std::string helpers = materialx_repairs::kLayerSplitDefinitions;
    const size_t from = helpers.find("<nodedef name=\"ND_prism_dielectric_reflection\" ");
    const size_t implementation = helpers.find("<implementation name=\"IM_prism_dielectric_reflection_genmdl\"");
    const size_t to = helpers.find("/>", implementation);
    require(from != std::string::npos && implementation != std::string::npos && to != std::string::npos,
            "prism_dielectric_reflection's definition not found");
    const std::string a = Number(alpha);
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n  " + helpers.substr(from, to + 2 - from) +
           "\n  <prism_dielectric_reflection name=\"Lobe\" type=\"BSDF\" nodedef=\"ND_prism_dielectric_reflection\">\n" +
           Input("weight", "float", "1") + Input("roughness", "vector2", a + ", " + a) +
           Input("normal_reflectivity", "float", Number(normal)) +
           Input("grazing_reflectivity", "float", Number(grazing)) + Input("exponent", "float", Number(exponent)) +
           "  </prism_dielectric_reflection>\n"
           "  <surface name=\"Surface\" type=\"surfaceshader\">\n"
           "    <input name=\"bsdf\" type=\"BSDF\" nodename=\"Lobe\" />\n  </surface>\n"
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// A coated surface over a black base, nothing else reflecting: the coat's lobe
// as the coat-layering repair leaves it.
std::string CoatedDocument(bool standardSurface, double alpha, double ior)
{
    const std::string roughness = Number(std::sqrt(alpha));
    const std::string node = standardSurface ? "standard_surface" : "open_pbr_surface";
    const std::string inputs = standardSurface
        ? Input("base", "float", "1") + Input("base_color", "color3", "0, 0, 0") + Input("specular", "float", "0") +
              Input("coat", "float", "1") + Input("coat_color", "color3", "1, 1, 1") +
              Input("coat_roughness", "float", roughness) + Input("coat_IOR", "float", Number(ior))
        : Input("base_weight", "float", "1") + Input("base_color", "color3", "0, 0, 0") +
              Input("specular_weight", "float", "0") + Input("coat_weight", "float", "1") +
              Input("coat_color", "color3", "1, 1, 1") + Input("coat_roughness", "float", roughness) +
              Input("coat_ior", "float", Number(ior));
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n  <" + node +
           " name=\"Surface\" type=\"surfaceshader\">\n" + inputs + "  </" + node +
           ">\n  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// A hit on the plane z = 0 (normal +z, tangent +x) from above, the outgoing
// direction at cosine `mu` to the normal and azimuth `phi` from the tangent.
RayHit Hit(double mu, double phi = 0.0)
{
    const double s = std::sqrt(std::max(0.0, 1.0 - mu * mu));
    const Float3 d = phi == 0.0 ? Float3(float(s), 0.0f, float(-mu)).normalize()
                                : Float3(float(s * std::cos(phi)), float(s * std::sin(phi)), float(-mu)).normalize();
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

// The mean sampled weight (channel mean) of the reflected samples.
double Albedo(MDLMaterial& material, double mu, int count, double phi = 0.0)
{
    const RayHit hit = Hit(mu, phi);
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    Material::PreparedShadingContext context;
    require(material.prepare(hit, context), "prepare failed");
    context.hasXi = true;
    unsigned seed = 7;
    double sum = 0.0;
    for (int i = 0; i < count; ++i) {
        for (float& x : context.xi) x = uniform(generator);
        const BRDFSample b = material.samplePrepared(hit, seed, context);
        if (!b.scattered || b.null_event || dot(b.wi, hit.n_g) <= 0.0f) continue;
        sum += (double(b.color.x()) + b.color.y() + b.color.z()) / 3.0;
    }
    return sum / count;
}

prism::MaterialSettings Settings()
{
    prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                     prism::RendererOptions::FromEnvironment().CacheRoot()};
    settings.untaggedColors = prism::color::UntaggedColorPolicy::MaterialsInWorkingSpace;
    settings.materialxRepairs = "all";
    settings.generationCache = false;
    return settings;
}

struct Harness {
    mdl::Context context;
    const char* libraries = nullptr;
    const char* mdlPath = nullptr;
    std::filesystem::path dir;
    int serial = 0;

    std::unique_ptr<MDLMaterial> Compile(std::string const& document)
    {
        const auto path = dir / ("lobe_" + std::to_string(serial++) + ".mtlx");
        {
            std::ofstream out(path);
            out << document;
        }
        auto material = std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, Settings());
        require(material->is_valid(), "compile failed: " + path.string());
        return material;
    }

    // The albedo at each cosine (in parallel: each its own random numbers).
    static std::vector<double> Row(MDLMaterial& material, std::vector<double> const& mus, int count)
    {
        std::vector<double> row(mus.size());
        tbb::parallel_for(size_t(0), mus.size(), [&](size_t i) { row[i] = Albedo(material, mus[i], count); });
        return row;
    }

    // E[a][m]: albedo at alpha_a and cosine mu_m.
    std::vector<std::vector<double>> Table(std::vector<double> const& alphas, std::vector<double> const& mus,
                                           double ior, int count)
    {
        std::vector<std::vector<double>> e;
        for (double alpha : alphas) {
            auto material = Compile(LobeDocument(alpha, ior));
            e.push_back(Row(*material, mus, count));
            std::fprintf(stderr, "  ior %.2f alpha %.4f done\n", ior, alpha);
        }
        return e;
    }

    // The coat lobe's E[a][m] with the curve (N, G, X).
    std::vector<std::vector<double>> CoatTable(std::vector<double> const& alphas, std::vector<double> const& mus,
                                               double normal, double grazing, double exponent, int count)
    {
        std::vector<std::vector<double>> e;
        for (double alpha : alphas) {
            auto material = Compile(CoatLobeDocument(alpha, normal, grazing, exponent));
            e.push_back(Row(*material, mus, count));
        }
        std::fprintf(stderr, "  curve N %g G %g X %.4f done\n", normal, grazing, exponent);
        return e;
    }
};

double F0(double ior)
{
    const double r = (ior - 1.0) / (ior + 1.0);
    return r * r;
}

// The table's axes: mu^(1/2) and alpha^(1/3) uniform (the albedo changes
// fastest at grazing angles and low roughness; alpha^(1/2) is
// open_pbr_surface's specular_roughness).
int kMu = 32, kAlpha = 17;
double kMuPower = 2.0, kAlphaPower = 3.0;
double MuAt(int i) { return std::max(1.0e-3, std::pow(double(i) / double(kMu - 1), kMuPower)); }
double AlphaAt(int j) { return std::pow(double(j) / double(kAlpha - 1), kAlphaPower); }

// The coat's exponent axis: ln(X / kXMin) / ln(kXMax / kXMin) uniform.
int kX = 11;
constexpr double kXMin = 3.0, kXMax = 32.0;
double XAt(int k) { return kXMin * std::pow(kXMax / kXMin, double(k) / double(kX - 1)); }

// Bilinear lookup as the MDL helper does it (the header's comment).
double Lookup(std::vector<std::vector<double>> const& e, double mu, double alpha)
{
    const double u = std::pow(std::clamp(mu, 0.0, 1.0), 1.0 / kMuPower) * (kMu - 1),
                 v = std::pow(std::clamp(alpha, 0.0, 1.0), 1.0 / kAlphaPower) * (kAlpha - 1);
    const int i = std::min(int(u), kMu - 2), j = std::min(int(v), kAlpha - 2);
    const double fu = u - i, fv = v - j;
    return (1 - fv) * ((1 - fu) * e[j][i] + fu * e[j][i + 1]) + fv * ((1 - fu) * e[j + 1][i] + fu * e[j + 1][i + 1]);
}

// The coat lookup as its MDL helper does it (repairs/specular_albedo.cpp): E_1
// bilinear, E_w trilinear (linear in the exponent axis), N E_1 + (G - N) E_w;
// in the smooth cell the smooth row is the curve itself (1 and (1 - mu)^X).
struct CoatTables {
    std::vector<std::vector<double>> one;
    std::vector<std::vector<std::vector<double>>> curve; // [x][alpha][mu]
};
double CoatLookup(CoatTables const& t, double mu, double alpha, double normal, double grazing, double exponent)
{
    const double w = std::clamp(std::log(std::max(exponent, kXMin) / kXMin) / std::log(kXMax / kXMin), 0.0, 1.0) *
                     (kX - 1);
    const int k = std::min(int(w), kX - 2);
    const double fw = w - k;
    double one = Lookup(t.one, mu, alpha);
    double ew = (1 - fw) * Lookup(t.curve[k], mu, alpha) + fw * Lookup(t.curve[k + 1], mu, alpha);
    const double v = std::pow(std::clamp(alpha, 0.0, 1.0), 1.0 / kAlphaPower) * (kAlpha - 1);
    if (int(v) == 0) {
        const double u = std::pow(std::clamp(mu, 0.0, 1.0), 1.0 / kMuPower) * (kMu - 1);
        const int i = std::min(int(u), kMu - 2);
        const double fu = u - i, fv = v;
        auto row1 = [&](std::vector<std::vector<double>> const& e) { return (1 - fu) * e[1][i] + fu * e[1][i + 1]; };
        one = (1 - fv) * 1.0 + fv * row1(t.one);
        const double curve1 = (1 - fw) * row1(t.curve[k]) + fw * row1(t.curve[k + 1]);
        ew = (1 - fv) * std::pow(1.0 - std::clamp(mu, 0.0, 1.0), exponent) + fv * curve1;
    }
    return std::clamp(normal * one + (grazing - normal) * ew, 0.0, 1.0);
}

// The coat-layering repair's curve for a coat of this IOR and alpha (the
// rough-dielectric-reflection curve, rough_reflection.cpp, its exponent scaled
// by prism_coat_exponent's p(ior) / 5, layer_split_helpers.h).
void CoatCurve(double ior, double alpha, double& normal, double& grazing, double& exponent)
{
    const double a = std::clamp(alpha, 0.0, 1.0);
    const double f0 = F0(ior);
    normal = f0 * (1.0 + a * a * (0.72 * a - 1.34));
    grazing = f0 > 0.0 ? 1.0 : 0.0;
    const double x = std::clamp(std::max(ior, 1.0 / std::max(ior, 1.0e-4)) - 1.0, 1.0e-4, 2.0);
    exponent = (5.0 - a) * 0.1 *
               (std::sqrt(1.0 + 8.0 * (1.0 + 3.00579343 * x - 0.23145823 * x * x) / (x * (0.31344861 - 0.10438771 * x))) -
                3.0);
}

void WriteTable(std::ofstream& out, const char* comment, const char* name,
                std::vector<std::vector<double>> const& e)
{
    out << "// " << comment << "\ninline constexpr float " << name << "[" << kAlpha * kMu << "] = {\n";
    for (int j = 0; j < kAlpha; ++j)
        for (int i = 0; i < kMu; ++i) {
            char text[24];
            std::snprintf(text, sizeof(text), " %.5ff,", e[j][i]);
            out << (i % 8 ? "" : "   ") << text << (i % 8 == 7 || i == kMu - 1 ? "\n" : "");
        }
    out << "};\n";
}

void WriteHeader(std::string const& path, std::vector<std::vector<double>> const& lo,
                 std::vector<std::vector<double>> const& hi, int count)
{
    std::ofstream out(path);
    out << "// Generated by prism_specular_albedo_table -o (tests/unit/materials/specular_albedo_table.cpp,\n"
           "// "
        << count
        << " samples per entry): the directional albedo of the specular-layering\n"
           "// repair's lobe (the rough-dielectric-reflection curve over libbsdf's GGX lobe),\n"
           "// measured through MDL at F0 0.04 and 0.25, on kMu cosines by kAlpha roughnesses.\n"
           "// Regenerate after a MaterialX, MDL SDK or rough-dielectric-reflection change\n"
           "// (docs/materialx_compatibility_details.md, \"Specular layering\").\n"
           "#pragma once\n\nnamespace materialx_repairs {\n\n"
        << "inline constexpr int kSpecularAlbedoMu = " << kMu << ";\n"
        << "inline constexpr int kSpecularAlbedoAlpha = " << kAlpha << ";\n"
        << "// The lookup: u = mu^(1 / kSpecularAlbedoMuPower) (kMu - 1), v = alpha^(1 / kSpecularAlbedoAlphaPower)\n"
           "// (kAlpha - 1), bilinear; linear in F0 between the two tables.\n"
        << "inline constexpr double kSpecularAlbedoMuPower = " << Number(kMuPower) << ";\n"
        << "inline constexpr double kSpecularAlbedoAlphaPower = " << Number(kAlphaPower) << ";\n"
        << "inline constexpr double kSpecularAlbedoF0Low = " << Number(F0(1.5)) << ";\n"
        << "inline constexpr double kSpecularAlbedoF0High = " << Number(F0(3.0)) << ";\n";
    WriteTable(out, "[alpha][mu]", "kSpecularAlbedoLow", lo);
    WriteTable(out, "[alpha][mu]", "kSpecularAlbedoHigh", hi);
    out << "\n} // namespace materialx_repairs\n";
}

void WriteCoatHeader(std::string const& path, CoatTables const& t, int count)
{
    std::ofstream out(path);
    out << "// Generated by prism_specular_albedo_table --coat -o (tests/unit/materials/specular_albedo_table.cpp,\n"
           "// "
        << count
        << " samples per entry): the directional albedo of the coat-layering repair's\n"
           "// lobe (a custom curve layer over libbsdf's GGX lobe), measured through MDL, on\n"
           "// kMu cosines by kAlpha roughnesses: kCoatAlbedoOne under the constant curve 1,\n"
           "// kCoatAlbedoCurve under the curve (1 - k.h)^X at kX exponents. A curve\n"
           "// N + (G - N) (1 - k.h)^X gives N one + (G - N) curve(X).\n"
           "// Regenerate after a MaterialX or MDL SDK change (docs/materialx_compatibility_details.md,\n"
           "// \"Coat layering\").\n"
           "#pragma once\n\nnamespace materialx_repairs {\n\n"
        << "inline constexpr int kCoatAlbedoMu = " << kMu << ";\n"
        << "inline constexpr int kCoatAlbedoAlpha = " << kAlpha << ";\n"
        << "inline constexpr int kCoatAlbedoX = " << kX << ";\n"
        << "// The lookup: u = mu^(1 / kCoatAlbedoMuPower) (kMu - 1), v = alpha^(1 / kCoatAlbedoAlphaPower)\n"
           "// (kAlpha - 1), w = ln(X / kCoatAlbedoXMin) / ln(kCoatAlbedoXMax / kCoatAlbedoXMin) (kX - 1), each\n"
           "// clamped to its axis; bilinear in (u, v), linear in w.\n"
        << "inline constexpr double kCoatAlbedoMuPower = " << Number(kMuPower) << ";\n"
        << "inline constexpr double kCoatAlbedoAlphaPower = " << Number(kAlphaPower) << ";\n"
        << "inline constexpr double kCoatAlbedoXMin = " << Number(kXMin) << ";\n"
        << "inline constexpr double kCoatAlbedoXMax = " << Number(kXMax) << ";\n";
    WriteTable(out, "[alpha][mu]", "kCoatAlbedoOne", t.one);
    out << "// [x][alpha][mu]\ninline constexpr float kCoatAlbedoCurve[" << kX * kAlpha * kMu << "] = {\n";
    for (int k = 0; k < kX; ++k) {
        out << "    // X " << Number(XAt(k)) << "\n";
        for (int j = 0; j < kAlpha; ++j)
            for (int i = 0; i < kMu; ++i) {
                char text[24];
                std::snprintf(text, sizeof(text), " %.5ff,", t.curve[k][j][i]);
                out << (i % 8 ? "" : "   ") << text << (i % 8 == 7 || i == kMu - 1 ? "\n" : "");
            }
    }
    out << "};\n\n} // namespace materialx_repairs\n";
}

// Interpolation error at cell midpoints of `measured` (on midMu x midAlpha)
// against `lookup`.
template <class Lookup>
void PrintError(const char* what, std::vector<double> const& midMu, std::vector<double> const& midAlpha,
                std::vector<std::vector<double>> const& measured, Lookup&& lookup)
{
    double worst = 0.0, mean = 0.0, weighted = 0.0, weights = 0.0, wmu = 0.0, walpha = 0.0;
    int n = 0;
    for (size_t j = 0; j < midAlpha.size(); ++j)
        for (size_t i = 0; i < midMu.size(); ++i) {
            const double d = lookup(midMu[i], midAlpha[j]) - measured[j][i];
            if (std::abs(d) > worst) worst = std::abs(d), wmu = midMu[i], walpha = midAlpha[j];
            mean += std::abs(d);
            weighted += midMu[i] * std::abs(d);
            weights += midMu[i];
            ++n;
        }
    std::printf("%s: mean |error| %.5f, cosine-weighted %.5f, largest %.5f (mu %.4f, alpha %.5f)\n", what, mean / n,
                weighted / weights, worst, wmu, walpha);
}

// --- Anisotropic specular lobes (--anisotropic) ---
// The specular-layering repair looks an anisotropic lobe up in the isotropic
// table at alpha_p, the roughness along k1's azimuth (prism_specular_albedo_alpha).
// The lobe's curve takes the average roughness and libbsdf's multiscatter term
// the geometric mean, so the lobe reflects up to about 0.006 more or less than
// that entry. This table holds the measured difference
//     D(mu, t, A, rho) = E_aniso - E_iso(mu, alpha_p),
// A = max(alpha_x, alpha_y), rho = min / max, t = cos^2 of k1's azimuth from
// the major axis, at F0 0.04 and 0.25 (affine in F0, as the lobe is). The
// lobes are open_pbr_surface specular lobes over a black base with
// specular_roughness_anisotropy 1 - rho (alpha_y = rho alpha_x) and the
// tangent along x; E_iso is specular_albedo_table.h's lookup.
int kAnisoMu = 16, kAnisoT = 7, kAnisoA = 9, kAnisoRho = 7;
double AnisoMuAt(int i) { return std::max(1.0e-3, std::pow(double(i) / double(kAnisoMu - 1), 2.0)); }
double AnisoTAt(int k) { return std::pow(double(k) / double(kAnisoT - 1), 2.0); }
double AnisoAAt(int j) { return std::pow(double(j) / double(kAnisoA - 1), 3.0); }
double AnisoRhoAt(int l) { return std::pow(double(l) / double(kAnisoRho - 1), 2.0); }

// An open_pbr_surface specular lobe alone with alpha_x = A, alpha_y = rho A.
std::string AnisotropicLobeDocument(double a, double rho, double ior)
{
    const double r2 = a / std::sqrt(2.0 / (1.0 + rho * rho));
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n" +
           Input("base_weight", "float", "1") + Input("base_color", "color3", "0, 0, 0") +
           Input("base_metalness", "float", "0") + Input("specular_weight", "float", "1") +
           Input("specular_color", "color3", "1, 1, 1") +
           Input("specular_roughness", "float", Number(std::sqrt(r2))) +
           Input("specular_roughness_anisotropy", "float", Number(1.0 - rho)) +
           Input("geometry_tangent", "vector3", "1, 0, 0") + Input("specular_ior", "float", Number(ior)) +
           "  </open_pbr_surface>\n  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// The isotropic table's lookup (repairs/specular_albedo.cpp), at F0 0.04 or 0.25.
double IsotropicLookup(bool high, double mu, double alpha)
{
    using namespace materialx_repairs;
    const float* e = high ? kSpecularAlbedoHigh : kSpecularAlbedoLow;
    const int n = kSpecularAlbedoMu, m = kSpecularAlbedoAlpha;
    const double u = std::pow(std::clamp(mu, 0.0, 1.0), 1.0 / kSpecularAlbedoMuPower) * (n - 1),
                 v = std::pow(std::clamp(alpha, 0.0, 1.0), 1.0 / kSpecularAlbedoAlphaPower) * (m - 1);
    const int i = std::clamp(int(u), 0, n - 2), j = std::clamp(int(v), 0, m - 2);
    const double fu = std::clamp(u - i, 0.0, 1.0), fv = std::clamp(v - j, 0.0, 1.0);
    const int k = j * n + i;
    return (1 - fv) * ((1 - fu) * e[k] + fu * e[k + 1]) + fv * ((1 - fu) * e[k + n] + fu * e[k + n + 1]);
}

double ProjectedAlpha(double a, double rho, double t)
{
    return std::sqrt(a * a * t + rho * rho * a * a * (1.0 - t));
}

// D[j][l][k][i] flattened as ((j kRho + l) kT + k) kMu + i.
struct AnisoTable {
    std::vector<double> low, high;
};

double AnisoLookup(std::vector<double> const& d, double mu, double t, double a, double rho)
{
    const double u = std::sqrt(std::clamp(mu, 0.0, 1.0)) * (kAnisoMu - 1),
                 w = std::sqrt(std::clamp(t, 0.0, 1.0)) * (kAnisoT - 1),
                 v = std::cbrt(std::clamp(a, 0.0, 1.0)) * (kAnisoA - 1),
                 r = std::sqrt(std::clamp(rho, 0.0, 1.0)) * (kAnisoRho - 1);
    const int i = std::min(int(u), kAnisoMu - 2), k = std::min(int(w), kAnisoT - 2), j = std::min(int(v), kAnisoA - 2),
              l = std::min(int(r), kAnisoRho - 2);
    const double fu = u - i, fw = w - k, fv = v - j, fr = r - l;
    double sum = 0.0;
    for (int dj = 0; dj < 2; ++dj)
        for (int dl = 0; dl < 2; ++dl)
            for (int dk = 0; dk < 2; ++dk)
                for (int di = 0; di < 2; ++di) {
                    const double weight = (dj ? fv : 1 - fv) * (dl ? fr : 1 - fr) * (dk ? fw : 1 - fw) * (di ? fu : 1 - fu);
                    sum += weight * d[(((j + dj) * kAnisoRho + l + dl) * kAnisoT + k + dk) * kAnisoMu + i + di];
                }
    return sum;
}

// D at every (A, rho, t, mu) for one IOR (1.5: F0 0.04, 3: F0 0.25).
std::vector<double> AnisoTableAt(Harness& h, double ior, int count)
{
    const bool high = ior > 2.0;
    std::vector<double> d(size_t(kAnisoA) * kAnisoRho * kAnisoT * kAnisoMu);
    for (int j = 0; j < kAnisoA; ++j)
        for (int l = 0; l < kAnisoRho; ++l) {
            auto material = h.Compile(AnisotropicLobeDocument(AnisoAAt(j), AnisoRhoAt(l), ior));
            tbb::parallel_for(0, kAnisoT * kAnisoMu, [&](int c) {
                const int k = c / kAnisoMu, i = c % kAnisoMu;
                const double mu = AnisoMuAt(i), t = AnisoTAt(k);
                const double e = Albedo(*material, mu, count, std::acos(std::sqrt(t)));
                d[((size_t(j) * kAnisoRho + l) * kAnisoT + k) * kAnisoMu + i] =
                    e - IsotropicLookup(high, mu, ProjectedAlpha(AnisoAAt(j), AnisoRhoAt(l), t));
            });
            std::fprintf(stderr, "  anisotropic ior %.1f A %.4f rho %.2f done\n", ior, AnisoAAt(j), AnisoRhoAt(l));
        }
    return d;
}

void WriteAnisoHeader(std::string const& path, AnisoTable const& t, int count)
{
    std::ofstream out(path);
    out << "// Generated by prism_specular_albedo_table --anisotropic -o (tests/unit/materials/specular_albedo_table.cpp,\n"
           "// "
        << count
        << " samples per entry): the measured albedo of the specular-layering repair's\n"
           "// anisotropic lobe minus specular_albedo_table.h's lookup at the roughness along\n"
           "// k1, at F0 0.04 and 0.25, over kMu cosines, kT values of t (cos^2 of k1's azimuth\n"
           "// from the major axis), kA major roughnesses A and kRho ratios rho = minor / major.\n"
           "// Regenerate after specular_albedo_table.h, a MaterialX, MDL SDK or\n"
           "// rough-dielectric-reflection change (docs/materialx_compatibility_details.md, \"Specular layering\").\n"
           "#pragma once\n\nnamespace materialx_repairs {\n\n"
        << "inline constexpr int kSpecularAnisotropyMu = " << kAnisoMu << ";\n"
        << "inline constexpr int kSpecularAnisotropyT = " << kAnisoT << ";\n"
        << "inline constexpr int kSpecularAnisotropyA = " << kAnisoA << ";\n"
        << "inline constexpr int kSpecularAnisotropyRho = " << kAnisoRho << ";\n"
        << "// The lookup: u = mu^(1/2) (kMu - 1), w = t^(1/2) (kT - 1), v = A^(1/3) (kA - 1),\n"
           "// r = rho^(1/2) (kRho - 1);\n"
           "// quadrilinear; linear in F0 between the two tables. [A][rho][t][mu]\n";
    auto table = [&](const char* name, std::vector<double> const& d) {
        out << "inline constexpr float " << name << "[" << d.size() << "] = {\n";
        for (size_t c = 0; c < d.size(); ++c) {
            char text[24];
            std::snprintf(text, sizeof(text), " %.5ff,", d[c] == 0.0 ? 0.0 : d[c]);
            out << (c % 8 ? "" : "   ") << text << (c % 8 == 7 || c + 1 == d.size() ? "\n" : "");
        }
        out << "};\n";
    };
    table("kSpecularAnisotropyLow", t.low);
    table("kSpecularAnisotropyHigh", t.high);
    out << "\n} // namespace materialx_repairs\n";
}

int Anisotropic(Harness& h, std::string const& output, bool check, int count)
{
    AnisoTable t;
    t.low = AnisoTableAt(h, 1.5, count);
    t.high = AnisoTableAt(h, 3.0, count);
    if (!output.empty()) {
        WriteAnisoHeader(output, t, count);
        std::printf("wrote %s\n", output.c_str());
    }
    double largest = 0.0;
    for (double v : t.low) largest = std::max(largest, std::abs(v));
    std::printf("largest |D| at F0 0.04: %.4f\n", largest);
    // Against measurements off the grid: the lookup E_iso(alpha_p) + D, and
    // E_iso(alpha_p) alone, against lobes at cell midpoints and at the
    // furnace cases (open_pbr_surface roughness 0.3 / 0.5, anisotropy 0.5 /
    // 0.9; standard_surface's mapping of the same), along, across and at 45
    // degrees to the major axis.
    struct Case { double a, rho; };
    std::vector<Case> cases;
    auto openpbr = [](double r, double an) {
        const double ax = r * r * std::sqrt(2.0 / (1.0 + (1.0 - an) * (1.0 - an)));
        return Case{ax, 1.0 - an};
    };
    auto standard = [](double r, double an) {
        const double rs = std::max(r * r, 1.0e-7), aspect = std::sqrt(1.0 - std::min(an, 0.98));
        const double ax = std::min(rs / aspect, 1.0), ay = rs * aspect;
        return Case{ax, ay / ax};
    };
    for (double r : {0.3, 0.5})
        for (double an : {0.5, 0.9}) cases.push_back(openpbr(r, an)), cases.push_back(standard(r, an));
    if (check)
        for (int j = 1; j + 1 < kAnisoA; j += 2) {
            const double a = std::pow((j + 0.5) / (kAnisoA - 1), 3.0);
            cases.push_back({a, 0.375});
            cases.push_back({a, 0.125});
        }
    const std::vector<double> degrees{0.0, 30.0, 60.0, 70.0, 80.0, 85.0};
    const std::vector<double> ts = check ? std::vector<double>{0.0, 0.125, 0.5, 0.875, 1.0}
                                         : std::vector<double>{0.0, 0.5, 1.0};
    double worstWith = 0.0, worstWithout = 0.0, gainWith = 0.0;
    std::string worst;
    for (auto const& c : cases) {
        auto material = h.Compile(AnisotropicLobeDocument(c.a, c.rho, 1.5));
        std::vector<double> e(degrees.size() * ts.size());
        tbb::parallel_for(size_t(0), e.size(), [&](size_t q) {
            const double mu = std::cos(degrees[q % degrees.size()] * 3.14159265358979323846 / 180.0);
            e[q] = Albedo(*material, mu, count, std::acos(std::sqrt(ts[q / degrees.size()])));
        });
        std::printf("A %.4f rho %.3f:", c.a, c.rho);
        for (size_t q = 0; q < e.size(); ++q) {
            const double mu = std::cos(degrees[q % degrees.size()] * 3.14159265358979323846 / 180.0);
            const double tt = ts[q / degrees.size()];
            const double iso = IsotropicLookup(false, mu, ProjectedAlpha(c.a, c.rho, tt));
            const double with = iso + AnisoLookup(t.low, mu, tt, c.a, c.rho);
            if (std::abs(with - e[q]) > worstWith)
                worst = "A " + Number(c.a) + " rho " + Number(c.rho) + " t " + Number(tt) + " deg " +
                        Number(degrees[q % degrees.size()]);
            worstWith = std::max(worstWith, std::abs(with - e[q]));
            worstWithout = std::max(worstWithout, std::abs(iso - e[q]));
            gainWith = std::max(gainWith, e[q] - with);
            if (q % degrees.size() == 4) std::printf(" t %.3f 80deg %+.4f (%+.4f)", tt, with - e[q], iso - e[q]);
        }
        std::printf("\n");
    }
    std::printf("lookup - measured (F0 0.04): largest |error| %.4f with the correction, %.4f without; largest "
                "deficit (base gain) %.4f; largest at %s\n",
                worstWith, worstWithout, gainWith, worst.c_str());
    return 0;
}

int Coat(Harness& h, std::string const& output, bool check, int count)
{
    std::vector<double> mus, alphas;
    for (int i = 0; i < kMu; ++i) mus.push_back(MuAt(i));
    for (int j = 0; j < kAlpha; ++j) alphas.push_back(AlphaAt(j));
    CoatTables t;
    // N = G = 1: the curve is the constant 1 (its exponent does not matter).
    t.one = h.CoatTable(alphas, mus, 1.0, 1.0, 5.0, count);
    for (int k = 0; k < kX; ++k) t.curve.push_back(h.CoatTable(alphas, mus, 0.0, 1.0, XAt(k), count));
    if (!output.empty()) {
        WriteCoatHeader(output, t, count);
        std::printf("wrote %s\n", output.c_str());
    } else {
        for (int j = 0; j < kAlpha; j += 4) {
            std::printf("alpha %.4f one:", alphas[j]);
            for (int i = 0; i < kMu; i += 3) std::printf(" %.4f", t.one[j][i]);
            std::printf("\n");
            for (int k = 0; k < kX; k += 2) {
                std::printf("  X %6.2f:", XAt(k));
                for (int i = 0; i < kMu; i += 3) std::printf(" %.4f", t.curve[k][j][i]);
                std::printf("\n");
            }
        }
    }
    // Interpolation error: cell midpoints in (mu, alpha) at a tabulated
    // exponent, and midpoints of the exponent axis at the grid's cosines.
    std::vector<double> midMu, midAlpha;
    for (int i = 0; i + 1 < kMu; i += 2)
        midMu.push_back(std::pow((std::pow(MuAt(i), 1.0 / kMuPower) + std::pow(MuAt(i + 1), 1.0 / kMuPower)) / 2.0,
                                 kMuPower));
    for (int j = 0; j + 1 < kAlpha; j += 2)
        midAlpha.push_back(std::pow(
            (std::pow(AlphaAt(j), 1.0 / kAlphaPower) + std::pow(AlphaAt(j + 1), 1.0 / kAlphaPower)) / 2.0,
            kAlphaPower));
    {
        const auto mid = h.CoatTable(midAlpha, midMu, 0.0, 1.0, XAt(kX / 2), count);
        PrintError("interpolation at (mu, alpha) cell midpoints, X tabulated", midMu, midAlpha, mid,
                   [&](double mu, double alpha) { return CoatLookup(t, mu, alpha, 0.0, 1.0, XAt(kX / 2)); });
    }
    for (int k = 0; k + 1 < kX; k += 3) {
        const double x = std::sqrt(XAt(k) * XAt(k + 1));
        std::vector<double> gridAlpha;
        for (int j = 0; j < kAlpha; j += 2) gridAlpha.push_back(alphas[j]);
        const auto mid = h.CoatTable(gridAlpha, mus, 0.0, 1.0, x, count);
        char what[96];
        std::snprintf(what, sizeof(what), "interpolation at X %.3f (exponent cell midpoint)", x);
        PrintError(what, mus, gridAlpha, mid, [&](double mu, double alpha) { return CoatLookup(t, mu, alpha, 0.0, 1.0, x); });
    }
    if (check) {
        // The lookup with the repair's curve against coated surfaces over a
        // black base (their coat lobe alone).
        for (bool standardSurface : {false, true})
            for (double ior : {1.1, 1.3, 1.5, 1.6, 2.0, 3.0}) {
                double worst = 0.0, weighted = 0.0, weights = 0.0, wmu = 0.0, walpha = 0.0;
                for (double alpha : {0.0, 0.01, 0.09, 0.25, 0.49, 1.0}) {
                    auto material = h.Compile(CoatedDocument(standardSurface, alpha, ior));
                    const auto row = Harness::Row(*material, mus, count);
                    double n, g, x;
                    CoatCurve(ior, alpha, n, g, x);
                    for (int i = 0; i < kMu; ++i) {
                        const double d = CoatLookup(t, mus[i], alpha, n, g, x) - row[i];
                        if (std::abs(d) > worst) worst = std::abs(d), wmu = mus[i], walpha = alpha;
                        weighted += mus[i] * std::abs(d);
                        weights += mus[i];
                    }
                }
                std::printf("%s coat ior %.2f: lookup - measured: cosine-weighted %.5f, largest %.5f (mu %.4f, "
                            "alpha %.2f)\n",
                            standardSurface ? "standard_surface" : "open_pbr_surface", ior, weighted / weights, worst,
                            wmu, walpha);
            }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    Harness h;
    h.libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    h.mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!h.libraries || !*h.libraries || !h.mdlPath || !*h.mdlPath) {
        std::fprintf(stderr, "source prism_env.sh first\n");
        return 2;
    }
    std::string output;
    bool check = false, coat = false, anisotropic = false, alphaPower = false;
    int count = 200000;
    for (int a = 1; a < argc; ++a) {
        if (!std::strcmp(argv[a], "-o") && a + 1 < argc) output = argv[++a];
        else if (!std::strcmp(argv[a], "-n") && a + 1 < argc) count = std::atoi(argv[++a]);
        else if (!std::strcmp(argv[a], "-c")) check = true;
        else if (!std::strcmp(argv[a], "--coat")) coat = true;
        else if (!std::strcmp(argv[a], "--anisotropic")) anisotropic = true;
        else if (!std::strcmp(argv[a], "-m") && a + 1 < argc) kMu = std::atoi(argv[++a]);
        else if (!std::strcmp(argv[a], "-a") && a + 1 < argc) kAlpha = std::atoi(argv[++a]);
        else if (!std::strcmp(argv[a], "-x") && a + 1 < argc) kX = std::atoi(argv[++a]);
        else if (!std::strcmp(argv[a], "-pm") && a + 1 < argc) kMuPower = std::atof(argv[++a]);
        else if (!std::strcmp(argv[a], "-pa") && a + 1 < argc) kAlphaPower = std::atof(argv[++a]), alphaPower = true;
    }
    // The coat's albedo at small roughness and grazing angles changes faster
    // than the specular table's axis follows (its rough coats are smoother).
    if (coat && !alphaPower) kAlphaPower = 4.0;
    try {
        require(h.context.is_valid(), "MDL context initialization failed");
        h.dir = std::filesystem::temp_directory_path() / "prism-specular-albedo-table";
        std::filesystem::create_directories(h.dir);
        if (anisotropic) {
            Anisotropic(h, output, check, count);
            std::filesystem::remove_all(h.dir);
            return 0;
        }
        if (coat) {
            Coat(h, output, check, count);
            std::filesystem::remove_all(h.dir);
            return 0;
        }
        std::vector<double> mus, alphas;
        for (int i = 0; i < kMu; ++i) mus.push_back(MuAt(i));
        for (int j = 0; j < kAlpha; ++j) alphas.push_back(AlphaAt(j));
        const auto lo = h.Table(alphas, mus, 1.5, count);
        const auto hi = h.Table(alphas, mus, 3.0, count);
        if (!output.empty()) {
            WriteHeader(output, lo, hi, count);
            std::printf("wrote %s\n", output.c_str());
        } else {
            for (int j = 0; j < kAlpha; j += 2) {
                std::printf("alpha %.4f F0 0.04:", alphas[j]);
                for (int i = 0; i < kMu; i += 3) std::printf(" %.4f", lo[j][i]);
                std::printf("\n");
            }
        }
        // Interpolation error: midpoints of the grid against the lookup.
        {
            std::vector<double> midMu, midAlpha;
            for (int i = 0; i + 1 < kMu; i += 2) {
                midMu.push_back(std::pow((std::pow(MuAt(i), 1.0 / kMuPower) + std::pow(MuAt(i + 1), 1.0 / kMuPower)) / 2.0, kMuPower));
            }
            for (int j = 0; j + 1 < kAlpha; j += 2) {
                midAlpha.push_back(std::pow((std::pow(AlphaAt(j), 1.0 / kAlphaPower) + std::pow(AlphaAt(j + 1), 1.0 / kAlphaPower)) / 2.0, kAlphaPower));
            }
            const auto mid = h.Table(midAlpha, midMu, 1.5, count);
            double worst = 0.0, mean = 0.0, weighted = 0.0, weights = 0.0, wmu = 0.0, walpha = 0.0;
            int n = 0;
            for (size_t j = 0; j < midAlpha.size(); ++j)
                for (size_t i = 0; i < midMu.size(); ++i) {
                    const double d = Lookup(lo, midMu[i], midAlpha[j]) - mid[j][i];
                    if (std::abs(d) > worst) worst = std::abs(d), wmu = midMu[i], walpha = midAlpha[j];
                    mean += std::abs(d);
                    weighted += midMu[i] * std::abs(d);
                    weights += midMu[i];
                    ++n;
                }
            std::printf("interpolation at cell midpoints (F0 0.04): mean |error| %.5f, cosine-weighted %.5f, largest "
                        "%.5f (mu %.4f, alpha %.5f)\n",
                        mean / n, weighted / weights, worst, wmu, walpha);
        }
        if (check) {
            // Affinity in F0: the lookup at other IORs against measurements.
            std::vector<double> some{AlphaAt(0), AlphaAt(kAlpha / 4), AlphaAt(kAlpha / 2), AlphaAt(kAlpha - 1)};
            for (double ior : {1.2, 2.0, 4.0}) {
                const auto e = h.Table(some, mus, ior, count);
                const double t = (F0(ior) - F0(1.5)) / (F0(3.0) - F0(1.5));
                double worst = 0.0;
                for (size_t j = 0; j < some.size(); ++j)
                    for (int i = 0; i < kMu; ++i) {
                        const int jj = int(std::lround(std::pow(some[j], 1.0 / kAlphaPower) * (kAlpha - 1)));
                        const double predicted = lo[jj][i] + t * (hi[jj][i] - lo[jj][i]);
                        worst = std::max(worst, std::abs(predicted - e[j][i]));
                    }
                std::printf("ior %.2f (F0 %.4f): largest |affine prediction - measured| %.5f\n", ior, F0(ior), worst);
            }
        }
        std::filesystem::remove_all(h.dir);
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    return 0;
}
