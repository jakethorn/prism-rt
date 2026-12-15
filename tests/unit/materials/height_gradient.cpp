// bump and heighttonormal (the height-gradients repair): the shading normal
// they give.
//  - An analytic height of the texture coordinates (a polynomial): the
//    normal is the central differences of the height at the repair's step
//    (2.5e-4), computed here from the same formula, with the tilt per unit of
//    slope of MaterialX's MDL library (its Sobel filter at 0.001); also at
//    tiled texture coordinates (u, v about 50).
//  - A scaled image (image * 2 into bump): the normal equals the one
//    heighttonormal gives reading the image directly with scale 2 (the
//    differences are linear in the height), and it is not the unbumped normal.
//  - Fine detail: one-texel stripes of a 1024 image keep their bilinear slope.
//  - Level of detail: with a ray footprint of eight texels, the bump of the
//    image is the one without a footprint (the height samples read the full
//    resolution), while the image's colour read with that footprint is
//    filtered (the footprint does select a coarser level elsewhere).
// The surfaces emit their normal, encoded as n * 0.5 + 0.5.
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Input(std::string const& name, std::string const& type, std::string const& value)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" value=\"" + value + "\" />\n";
}

std::string Connected(std::string const& name, std::string const& type, std::string const& node)
{
    return "    <input name=\"" + name + "\" type=\"" + type + "\" nodename=\"" + node + "\" />\n";
}

std::string Node(std::string const& category, std::string const& name, std::string const& type,
                 std::string const& inputs)
{
    return "  <" + category + " name=\"" + name + "\" type=\"" + type + "\">\n" + inputs + "  </" + category + ">\n";
}

// A material emitting the vector3 normal of node `normal`, encoded.
std::string Document(std::string const& body, std::string const& normal)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n" + body +
           Node("multiply", "Half", "vector3", Connected("in1", "vector3", normal) + Input("in2", "float", "0.5")) +
           Node("add", "Encoded", "vector3", Connected("in1", "vector3", "Half") + Input("in2", "float", "0.5")) +
           Node("convert", "Color", "color3", Connected("in", "vector3", "Encoded")) +
           Node("uniform_edf", "Edf", "EDF", Connected("color", "color3", "Color")) +
           Node("surface", "Surface", "surfaceshader", Connected("edf", "EDF", "Edf")) +
           "  <surfacematerial name=\"PrismMaterial\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// A front-face hit on the plane z = 0 (normal +z, tangent +x) at (u, v).
RayHit Hit(float u, float v, float footprint = 0.0f)
{
    RTCRayHit raw{};
    raw.ray.org_x = 0.0f; raw.ray.org_y = 0.0f; raw.ray.org_z = 1.0f;
    raw.ray.dir_x = 0.0f; raw.ray.dir_y = 0.0f; raw.ray.dir_z = -1.0f;
    raw.ray.tfar = 1.0f;
    raw.hit.Ng_x = 0.0f; raw.hit.Ng_y = 0.0f; raw.hit.Ng_z = 1.0f;
    raw.hit.geomID = 0; raw.hit.primID = 0; raw.hit.instID[0] = RTC_INVALID_GEOMETRY_ID;
    RayHit hit(raw, nullptr, RTC_GEOMETRY_TYPE_USER);
    hit.n_s = hit.n;
    hit.tangent = Float3(1.0f, 0.0f, 0.0f);
    hit.u = u;
    hit.v = v;
    if (footprint > 0.0f)
        hit.texture_footprint = {footprint, 0.0f, 0.0f, footprint, true, false, prism::TextureFiltering::Filtered};
    return hit;
}

class Harness
{
public:
    explicit Harness(const char* libraries, const char* mdlPath)
        : m_libraries(libraries), m_mdlPath(mdlPath),
          m_dir(std::filesystem::temp_directory_path() / "prism-height-gradient")
    {
        require(m_context.is_valid(), "MDL context initialization failed");
        std::filesystem::create_directories(m_dir);
    }
    ~Harness()
    {
        std::error_code ec;
        std::filesystem::remove_all(m_dir, ec);
    }

    std::filesystem::path const& dir() const { return m_dir; }

    // The decoded normal the document's surface emits at (u, v).
    std::array<double, 3> Normal(std::string const& document, float u, float v, std::string const& repairs = "all",
                                 float footprint = 0.0f)
    {
        const auto path = m_dir / ("case_" + std::to_string(m_serial++) + ".mtlx");
        {
            std::ofstream out(path);
            out << document;
        }
        prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                         prism::RendererOptions::FromEnvironment().CacheRoot()};
        settings.materialxRepairs = repairs;
        settings.generationCache = false;
        MDLMaterial material(path.string(), m_context, m_libraries, m_mdlPath, settings);
        require(material.is_valid(), "the material does not compile: " + path.filename().string());
        const RayHit hit = Hit(u, v, footprint);
        Material::PreparedShadingContext context;
        require(material.prepare(hit, context), "prepare failed");
        const Color3 e = material.emittedRadiance(hit);
        return {2.0 * e.x() - 1.0, 2.0 * e.y() - 1.0, 2.0 * e.z() - 1.0};
    }

private:
    const char* m_libraries;
    const char* m_mdlPath;
    std::filesystem::path m_dir;
    mdl::Context m_context;
    int m_serial = 0;
};

double Largest(std::array<double, 3> const& a, std::array<double, 3> const& b)
{
    double d = 0.0;
    for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(a[c] - b[c]));
    return d;
}

std::string Format(std::array<double, 3> const& v)
{
    char text[96];
    std::snprintf(text, sizeof(text), "(%.5f, %.5f, %.5f)", v[0], v[1], v[2]);
    return text;
}

// h(u, v) = 2 x^2 + 1.2 y^2 of x = u mod 1, y = v mod 1, from texcoord, into
// bump (the library's Sobel filter tilts the normal by about 0.064 times the
// slope).
std::string AnalyticBump()
{
    auto component = [](std::string const& name, int index, std::string const& amplitude) {
        return Node("extract", name, "float", Connected("in", "vector2", "Tc") + Input("index", "integer",
                                                                                       std::to_string(index))) +
               Node("modulo", name + "Mod", "float", Connected("in1", "float", name) + Input("in2", "float", "1")) +
               Node("multiply", name + "Sq", "float",
                    Connected("in1", "float", name + "Mod") + Connected("in2", "float", name + "Mod")) +
               Node("multiply", name + "H", "float",
                    Connected("in1", "float", name + "Sq") + Input("in2", "float", amplitude));
    };
    return Node("texcoord", "Tc", "vector2", "") + component("U", 0, "2.0") + component("V", 1, "1.2") +
           Node("add", "H", "float", Connected("in1", "float", "UH") + Connected("in2", "float", "VH")) +
           Node("bump", "N", "vector3", Connected("height", "float", "H") + Input("scale", "float", "1"));
}

// Central differences of h at the repair's step, with the z that keeps the
// library Sobel filter's tilt (0.125 against 8 x 0.001 of slope), into
// normalmap with the frame (+x, +y, +z).
std::array<double, 3> ExpectedAnalytic(double u, double v)
{
    const double d = 2.5e-4, z = 0.125 * 2.0 * d / (8.0 * 0.001);
    auto h = [&](double x, double y) {
        x -= std::floor(x);
        y -= std::floor(y);
        return 2.0 * x * x + 1.2 * y * y;
    };
    const double nx = h(u - d, v) - h(u + d, v);
    const double ny = h(u, v - d) - h(u, v + d);
    const double length = std::sqrt(nx * nx + ny * ny + z * z);
    return {nx / length, ny / length, z / length};
}

// A 32x32 height image (binary PGM, smooth bumps).
void WriteHeightImage(std::filesystem::path const& path)
{
    std::ofstream out(path, std::ios::binary);
    out << "P5\n32 32\n255\n";
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            const double value = 128.0 + 100.0 * std::sin(x * 0.45) * std::cos(y * 0.3);
            out.put(char(static_cast<unsigned char>(std::lround(value))));
        }
}

// A 1024x1024 height image of one-texel stripes along u (0 and 8 of 255).
void WriteStripeImage(std::filesystem::path const& path)
{
    std::ofstream out(path, std::ios::binary);
    out << "P5\n1024 1024\n255\n";
    for (int y = 0; y < 1024; ++y)
        for (int x = 0; x < 1024; ++x) out.put(char(x % 2 ? 8 : 0));
}

std::string Image(std::string const& file)
{
    return Node("image", "Img", "float",
                Input("file", "filename", file) + Input("uaddressmode", "string", "periodic") +
                    Input("vaddressmode", "string", "periodic"));
}

} // namespace

int main()
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    try {
        Harness h(libraries, mdlPath);
        const std::array<double, 3> flat = {0.0, 0.0, 1.0};

        // The analytic height, at points where both slopes are steep and shallow.
        const std::string analytic = Document(AnalyticBump(), "N");
        for (auto [u, v] : {std::pair{0.1f, 0.2f}, std::pair{0.45f, 0.9f}, std::pair{0.8f, 0.55f},
                            std::pair{50.1f, 49.2f}}) {
            const auto normal = h.Normal(analytic, u, v);
            const auto expected = ExpectedAnalytic(u, v);
            require(Largest(normal, expected) < (u > 1.0f ? 2e-2 : 3e-3), "analytic bump at (" + std::to_string(u) + ", " +
                                                           std::to_string(v) + "): " + Format(normal) +
                                                           ", expected " + Format(expected));
        }
        require(Largest(h.Normal(analytic, 0.8f, 0.55f), flat) > 0.1, "the analytic bump is flat");

        // A scaled image: bump over image * 2 against the generator's own
        // heighttonormal of the image with scale 2.
        WriteHeightImage(h.dir() / "height.pgm");
        const std::string scaled =
            Document(Image("height.pgm") +
                         Node("multiply", "H", "float", Connected("in1", "float", "Img") + Input("in2", "float", "2")) +
                         Node("bump", "N", "vector3", Connected("height", "float", "H") + Input("scale", "float", "1")),
                     "N");
        const std::string direct =
            Document(Image("height.pgm") +
                         Node("heighttonormal", "Ht", "vector3",
                              Connected("in", "float", "Img") + Input("scale", "float", "2")) +
                         Node("normalmap", "N", "vector3", Connected("in", "vector3", "Ht")),
                     "N");
        for (auto [u, v] : {std::pair{0.3f, 0.6f}, std::pair{0.71f, 0.13f}}) {
            const auto bumped = h.Normal(scaled, u, v), reference = h.Normal(direct, u, v);
            require(Largest(reference, flat) > 0.05, "the reference image normal is flat: " + Format(reference));
            require(Largest(bumped, reference) < 1e-3,
                    "image bump " + Format(bumped) + ", heighttonormal " + Format(reference));
        }

        // Fine detail: halfway between the centres of texels 511 (8) and 512
        // (0) of the stripes, at u = 0.5, the samples (a quarter of a texel
        // away) see the bilinear slope, -8/255 per texel; the library's
        // 0.001 step (a texel) and Sobel filter would average the stripes out.
        WriteStripeImage(h.dir() / "stripes.pgm");
        const std::string stripes =
            Document(Image("stripes.pgm") + Node("bump", "N", "vector3",
                                                 Connected("height", "float", "Img") + Input("scale", "float", "1")),
                     "N");
        {
            const double z = 0.125 * 2.0 * 2.5e-4 / (8.0 * 0.001), nx = 2.0 * 2.5e-4 * 1024.0 * 8.0 / 255.0;
            const double length = std::sqrt(nx * nx + z * z);
            const std::array<double, 3> expected = {nx / length, 0.0, z / length};
            const auto normal = h.Normal(stripes, 0.5f, 0.3f);
            require(Largest(normal, expected) < 5e-3,
                    "stripe bump " + Format(normal) + ", expected " + Format(expected));
        }

        // Level of detail: an eight-texel footprint (1/4 of the 32-texel
        // image) leaves the bump as without one, but filters the colour.
        const std::string colour = Document(Image("height.pgm") + Node("convert", "N", "vector3",
                                                                       Connected("in", "float", "Img")),
                                            "N");
        for (auto [u, v] : {std::pair{0.3f, 0.6f}, std::pair{0.71f, 0.13f}}) {
            for (auto const* document : {&scaled, &direct}) {
                const auto sharp = h.Normal(*document, u, v), wide = h.Normal(*document, u, v, "all", 0.25f);
                require(Largest(sharp, wide) < 1e-4,
                        "bump with a footprint " + Format(wide) + ", without " + Format(sharp));
            }
            const auto sharp = h.Normal(colour, u, v), wide = h.Normal(colour, u, v, "all", 0.25f);
            require(Largest(sharp, wide) > 0.02,
                    "the image read with a footprint is not filtered: " + Format(wide) + ", " + Format(sharp));
        }
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("bump and heighttonormal follow the height's gradient\n");
    return 0;
}
