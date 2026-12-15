// The lookup of the specular lobe's measured albedo (specular_albedo.h).
#include "specular_albedo.h"
#include "specular_albedo_table.h"
#include "coat_albedo_table.h"
#include "specular_anisotropy_table.h"

#include <cmath>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace materialx_repairs {
namespace {

std::string Number(double value)
{
    char text[40];
    std::snprintf(text, sizeof(text), "%.9g", value);
    std::string s = text;
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}

// A test hook's scale of a table (specular_albedo.h); 1 without it.
float TableScale(const char* hook)
{
    const char* value = std::getenv(hook);
    return value && *value ? std::strtof(value, nullptr) : 1.0f;
}

std::string Array(const char* name, const float* values, int count, float scale)
{
    std::string text = "const float[" + std::to_string(count) + "] " + name + " = float[](";
    for (int k = 0; k < count; ++k) {
        if (k) text += k % 16 ? ", " : ",\n    ";
        char value[24];
        std::snprintf(value, sizeof(value), "%.5f", scale == 1.0f ? values[k] : values[k] * scale);
        text += value;
    }
    return text + ");\n";
}

// The roughness alpha the table is looked up with: an isotropic lobe's
// (roughness.x == roughness.y) is its average roughness, as before; an
// anisotropic lobe's is the roughness of its GGX distribution along k1's
// azimuth phi in the lobe's frame,
//     alpha^2 = alpha_x^2 cos^2 phi + alpha_y^2 sin^2 phi,
// the alpha of Smith's masking of k1 (Heitz 2014, "Understanding the
// Masking-Shadowing Function in Microfacet-Based BRDFs"). The frame is
// libbsdf's (get_bumped_basis): y = tangent x normal, x = normal x y, x along
// roughness_u. Head-on (no azimuth) or without a frame: the average.
std::string ProjectedAlpha()
{
    return "float prism_specular_albedo_alpha(float2 roughness, float3 normal, float3 tangent, float3 k1)\n"
           "{\n"
           "    if (roughness.x == roughness.y) return math::average(roughness);\n"
           "    float3 y = math::cross(tangent, normal);\n"
           "    float3 x = math::cross(normal, y);\n"
           "    float kx = math::dot(k1, x);\n"
           "    float ky = math::dot(k1, y);\n"
           "    float s = kx * kx + ky * ky;\n"
           "    if (!(s > 1.0e-12)) return math::average(roughness);\n"
           "    return math::sqrt((roughness.x * roughness.x * kx * kx + roughness.y * roughness.y * ky * ky) / s);\n"
           "}\n";
}

// E(mu, alpha, F0): bilinear in mu^(1/p) and alpha^(1/q) on each table,
// linear in F0 between the two (the lobe's curve is affine in F0). F0 0 has
// no lobe (the curve's grazing reflectivity is 0 there).
std::string Definition()
{
    constexpr int n = kSpecularAlbedoMu, m = kSpecularAlbedoAlpha;
    const float specular = TableScale("PRISM_TEST_SPECULAR_ALBEDO_SCALE");
    return "\n// The specular-layering repair's measured lobe albedo (PrismRT).\n" +
           Array("prism_specular_albedo_low", kSpecularAlbedoLow, n * m, specular) +
           Array("prism_specular_albedo_high", kSpecularAlbedoHigh, n * m, specular) +
           "float prism_specular_albedo_lookup(float mu, float alpha, float ior)\n"
           "{\n"
           "    float r = (ior - 1.0) / (ior + 1.0);\n"
           "    float f0 = r * r;\n"
           "    if (!(f0 > 0.0)) return 0.0;\n"
           "    float u = math::pow(math::saturate(mu), " + Number(1.0 / kSpecularAlbedoMuPower) + ") * " +
           Number(n - 1) + ";\n"
           "    float v = math::pow(math::saturate(alpha), " + Number(1.0 / kSpecularAlbedoAlphaPower) + ") * " +
           Number(m - 1) + ";\n"
           "    int i = math::clamp(int(u), 0, " + std::to_string(n - 2) + ");\n"
           "    int j = math::clamp(int(v), 0, " + std::to_string(m - 2) + ");\n"
           "    float fu = math::saturate(u - float(i));\n"
           "    float fv = math::saturate(v - float(j));\n"
           "    int k = j * " + std::to_string(n) + " + i;\n"
           "    float low = math::lerp(math::lerp(prism_specular_albedo_low[k], prism_specular_albedo_low[k + 1], fu),\n"
           "        math::lerp(prism_specular_albedo_low[k + " + std::to_string(n) + "], prism_specular_albedo_low[k + " +
           std::to_string(n + 1) + "], fu), fv);\n"
           "    float high = math::lerp(math::lerp(prism_specular_albedo_high[k], prism_specular_albedo_high[k + 1], fu),\n"
           "        math::lerp(prism_specular_albedo_high[k + " + std::to_string(n) + "], prism_specular_albedo_high[k + " +
           std::to_string(n + 1) + "], fu), fv);\n"
           "    float t = (f0 - " + Number(kSpecularAlbedoF0Low) + ") / " +
           Number(kSpecularAlbedoF0High - kSpecularAlbedoF0Low) + ";\n"
           "    return math::saturate(low + t * (high - low));\n"
           "}\n";
}

// E(mu, alpha) of the coat lobe with the curve (N, G, X) (coat_albedo_table.h):
// N one + (G - N) curve(X), one bilinear in mu^(1/p) and alpha^(1/q), curve
// trilinear (linear in ln X between the tabulated exponents; X clamped to
// their range). The smooth row (alpha 0) is the curve itself, 1 and
// (1 - mu)^X at the actual cosine and exponent, so a smooth coat's E is its
// curve exactly, as libbsdf weights a smooth lobe.
std::string CoatDefinition()
{
    constexpr int n = kCoatAlbedoMu, m = kCoatAlbedoAlpha, x = kCoatAlbedoX;
    const float coat = TableScale("PRISM_TEST_COAT_ALBEDO_SCALE");
    const auto bilinear = [&](const std::string& table, const std::string& at) {
        return "math::lerp(math::lerp(" + table + "[" + at + "], " + table + "[" + at + " + 1], fu), math::lerp(" +
               table + "[" + at + " + " + std::to_string(n) + "], " + table + "[" + at + " + " +
               std::to_string(n + 1) + "], fu), fv)";
    };
    const auto linear = [&](const std::string& table, const std::string& at) {
        return "math::lerp(" + table + "[" + at + "], " + table + "[" + at + " + 1], fu)";
    };
    return "\n// The coat-layering repair's measured lobe albedo (PrismRT).\n" +
           Array("prism_coat_albedo_one", kCoatAlbedoOne, n * m, coat) +
           Array("prism_coat_albedo_curve", kCoatAlbedoCurve, x * n * m, coat) +
           "float prism_coat_albedo_lookup(float mu, float alpha, float normal, float grazing, float exponent)\n"
           "{\n"
           "    float u = math::pow(math::saturate(mu), " + Number(1.0 / kCoatAlbedoMuPower) + ") * " +
           Number(n - 1) + ";\n"
           "    float v = math::pow(math::saturate(alpha), " + Number(1.0 / kCoatAlbedoAlphaPower) + ") * " +
           Number(m - 1) + ";\n"
           "    float w = math::saturate(math::log(math::max(exponent, " + Number(kCoatAlbedoXMin) + ") / " +
           Number(kCoatAlbedoXMin) + ") / " + Number(std::log(kCoatAlbedoXMax / kCoatAlbedoXMin)) + ") * " +
           Number(x - 1) + ";\n"
           "    int i = math::clamp(int(u), 0, " + std::to_string(n - 2) + ");\n"
           "    int j = math::clamp(int(v), 0, " + std::to_string(m - 2) + ");\n"
           "    int l = math::clamp(int(w), 0, " + std::to_string(x - 2) + ");\n"
           "    float fu = math::saturate(u - float(i));\n"
           "    float fv = math::saturate(v - float(j));\n"
           "    float fw = math::saturate(w - float(l));\n"
           "    int k = j * " + std::to_string(n) + " + i;\n"
           "    int c = l * " + std::to_string(n * m) + " + k;\n"
           "    int d = c + " + std::to_string(n * m) + ";\n"
           "    float one = " + bilinear("prism_coat_albedo_one", "k") + ";\n"
           "    float curve = math::lerp(" + bilinear("prism_coat_albedo_curve", "c") + ", " +
           bilinear("prism_coat_albedo_curve", "d") + ", fw);\n"
           "    if (j == 0) {\n"
           "        // The smooth row is the curve itself: libbsdf weights a smooth lobe by\n"
           "        // its curve at n.k1 (1 and (1 - mu)^X), so it is exact at any cosine and X.\n"
           "        float one1 = " + linear("prism_coat_albedo_one", "k + " + std::to_string(n)) + ";\n"
           "        float curve1 = math::lerp(" + linear("prism_coat_albedo_curve", "c + " + std::to_string(n)) +
           ", " + linear("prism_coat_albedo_curve", "d + " + std::to_string(n)) + ", fw);\n"
           "        one = math::lerp(1.0, one1, fv);\n"
           "        curve = math::lerp(math::pow(1.0 - math::saturate(mu), exponent), curve1, fv);\n"
           "    }\n"
           "    return math::saturate(normal * one + (grazing - normal) * curve);\n"
           "}\n";
}

// E of an anisotropic lobe (specular_anisotropy_table.h): the isotropic
// lookup at the roughness along k1 plus the measured difference D(mu, t, A,
// rho), quadrilinear in (sqrt(mu), sqrt(t), A^(1/3), sqrt(rho)), linear in F0
// between the two tables; t = cos^2 of k1's azimuth from the major axis, A
// the major roughness, rho = minor / major. Equal roughnesses take the
// isotropic lookup at their average.
std::string AnisotropicDefinition()
{
    constexpr int n = kSpecularAnisotropyMu, nt = kSpecularAnisotropyT, na = kSpecularAnisotropyA,
                  nr = kSpecularAnisotropyRho;
    const float scale = TableScale("PRISM_TEST_SPECULAR_ANISOTROPY_SCALE");
    const std::string N = std::to_string(n);
    // One corner pair along mu at index `at`, both tables.
    std::string corners;
    for (int c = 0; c < 8; ++c) {
        const int dj = c >> 2 & 1, dl = c >> 1 & 1, dk = c & 1;
        const std::string at = "b + " + std::to_string(dj * n * nt * nr + dl * n * nt + dk * n);
        const std::string w = std::string(dj ? "fv" : "(1.0 - fv)") + " * " + (dl ? "fr" : "(1.0 - fr)") + " * " +
                              (dk ? "fw" : "(1.0 - fw)");
        corners += "    d_low += " + w + " * math::lerp(prism_specular_anisotropy_low[" + at +
                   "], prism_specular_anisotropy_low[" + at + " + 1], fu);\n";
        corners += "    d_high += " + w + " * math::lerp(prism_specular_anisotropy_high[" + at +
                   "], prism_specular_anisotropy_high[" + at + " + 1], fu);\n";
    }
    return "\n// The specular-layering repair's measured anisotropic correction (PrismRT).\n" +
           Array("prism_specular_anisotropy_low", kSpecularAnisotropyLow, n * nt * na * nr, scale) +
           Array("prism_specular_anisotropy_high", kSpecularAnisotropyHigh, n * nt * na * nr, scale) +
           "float prism_specular_albedo_aniso(float mu, float2 roughness, float3 normal, float3 tangent, "
           "float3 k1, float ior)\n"
           "{\n"
           "    if (roughness.x == roughness.y) return prism_specular_albedo_lookup(mu, math::average(roughness), ior);\n"
           "    float e = prism_specular_albedo_lookup(mu, prism_specular_albedo_alpha(roughness, normal, tangent, k1), ior);\n"
           "    float r0 = (ior - 1.0) / (ior + 1.0);\n"
           "    float f0 = r0 * r0;\n"
           "    if (!(f0 > 0.0)) return e;\n"
           "    float3 y = math::cross(tangent, normal);\n"
           "    float3 x = math::cross(normal, y);\n"
           "    float kx = math::dot(k1, x);\n"
           "    float ky = math::dot(k1, y);\n"
           "    float s = kx * kx + ky * ky;\n"
           "    float t = s > 1.0e-12 ? kx * kx / s : 0.5;\n"
           "    float ax = math::abs(roughness.x);\n"
           "    float ay = math::abs(roughness.y);\n"
           "    float a = math::max(ax, ay);\n"
           "    if (ay > ax) t = 1.0 - t;\n"
           "    float rho = a > 0.0 ? math::min(ax, ay) / a : 1.0;\n"
           "    float u = math::sqrt(math::saturate(mu)) * " + Number(n - 1) + ";\n"
           "    float w = math::sqrt(math::saturate(t)) * " + Number(nt - 1) + ";\n"
           "    float v = math::pow(math::saturate(a), " + Number(1.0 / 3.0) + ") * " + Number(na - 1) + ";\n"
           "    float r = math::sqrt(math::saturate(rho)) * " + Number(nr - 1) + ";\n"
           "    int i = math::clamp(int(u), 0, " + std::to_string(n - 2) + ");\n"
           "    int k = math::clamp(int(w), 0, " + std::to_string(nt - 2) + ");\n"
           "    int j = math::clamp(int(v), 0, " + std::to_string(na - 2) + ");\n"
           "    int l = math::clamp(int(r), 0, " + std::to_string(nr - 2) + ");\n"
           "    float fu = math::saturate(u - float(i));\n"
           "    float fw = math::saturate(w - float(k));\n"
           "    float fv = math::saturate(v - float(j));\n"
           "    float fr = math::saturate(r - float(l));\n"
           "    int b = ((j * " + std::to_string(nr) + " + l) * " + std::to_string(nt) + " + k) * " + N + " + i;\n"
           "    float d_low = 0.0;\n"
           "    float d_high = 0.0;\n" + corners +
           "    float f = (f0 - " + Number(kSpecularAlbedoF0Low) + ") / " +
           Number(kSpecularAlbedoF0High - kSpecularAlbedoF0Low) + ";\n"
           "    return math::saturate(e + d_low + f * (d_high - d_low));\n"
           "}\n";
}

// Adds `definition` after the last import or using declaration of the
// header, unless the module defines `name` already or never calls it.
bool Define(std::string& source, const std::string& name, const std::string& definition)
{
    if (source.find(name + "(") == std::string::npos || source.find("float " + name + "(") != std::string::npos)
        return false;
    // After the last import or using declaration of the header.
    size_t end = std::string::npos;
    for (size_t at = 0; at < source.size();) {
        const size_t next = source.find('\n', at);
        const size_t stop = next == std::string::npos ? source.size() : next;
        const std::string_view line(source.data() + at, stop - at);
        if (line.starts_with("import ") || line.starts_with("using ")) end = stop;
        else if (!line.empty() && !line.starts_with("mdl ") && !line.starts_with("//") && end != std::string::npos)
            break;
        at = stop + 1;
    }
    if (end == std::string::npos) return false;
    source.insert(end + 1 > source.size() ? source.size() : end + 1, definition);
    return true;
}

const std::string& LookupDefinition()
{
    static const std::string definition = Definition();
    return definition;
}

const std::string& AlphaDefinition()
{
    // Test hook: PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT marks the text as
    // another version of the function (specular_albedo.h).
    static const std::string definition = [] {
        const char* variant = std::getenv("PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT");
        return variant && *variant ? "// variant " + std::string(variant) + "\n" + ProjectedAlpha() : ProjectedAlpha();
    }();
    return definition;
}

const std::string& AnisotropicLookupDefinition()
{
    static const std::string definition = AnisotropicDefinition();
    return definition;
}

const std::string& CoatLookupDefinition()
{
    static const std::string definition = CoatDefinition();
    return definition;
}

} // namespace

const std::string& SpecularAlbedoDigest()
{
    // FNV-1a (64 bits) of every definition's text.
    static const std::string digest = [] {
        std::uint64_t hash = 14695981039346656037ull;
        for (const std::string* text :
             {&LookupDefinition(), &AlphaDefinition(), &CoatLookupDefinition(), &AnisotropicLookupDefinition()})
            for (unsigned char c : *text) {
                hash ^= c;
                hash *= 1099511628211ull;
            }
        char text[24];
        std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
        return std::string(text);
    }();
    return digest;
}

bool DefineSpecularAlbedo(std::string& source)
{
    const bool coatAdded = Define(source, "prism_coat_albedo_lookup", CoatLookupDefinition());
    // Before the two it calls, which are then inserted above it.
    const bool anisotropicAdded = Define(source, "prism_specular_albedo_aniso", AnisotropicLookupDefinition());
    const bool alphaAdded = Define(source, "prism_specular_albedo_alpha", AlphaDefinition());
    const bool lookupAdded = Define(source, "prism_specular_albedo_lookup", LookupDefinition());
    return coatAdded || anisotropicAdded || alphaAdded || lookupAdded;
}

} // namespace materialx_repairs
