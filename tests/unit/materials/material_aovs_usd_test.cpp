// Material outputs as AOVs for loader-made materials: outputs declared on the
// scene (SceneOptions::materialOutputs) apply to every material whose
// document has the source, including USD materials compiled by the material
// service. Through the public API on the CPU,
// with tests/hydra/fixtures/material_aovs.usda:
// - exact values of shader inputs (connected through a nodegraph, constant,
//   unauthored) and of a node input by element path; misses are 0, and a
//   material without the source is 0 with no diagnostic;
// - B and C share one render program (a template) but keep their own values;
// - an output that resolves but cannot be a value is NaN with a Warning
//   (an Error, and a failed commit, under strict mode); a source no material
//   has is a Warning;
// - declaring outputs leaves the colour bit-identical;
// - progressive sessions: material AOVs are evaluated once per accumulation,
//   equal to the batch values, and alone they converge at once.
//   prism_material_aovs_usd_test <fixtures directory>
//   prism_material_aovs_usd_test --check-exr <plain.exr> <aovs.exr>   (the CLI test's images)
//   prism_material_aovs_usd_test --check-layer <file.exr> <layer>     (a layer with hit values)
#include <prism/renderer.h>
#include <prism/scene.h>
#include <prism/session.h>
#include <prism/usd.h>

#include <OpenImageIO/imageio.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

constexpr unsigned kWidth = 20, kHeight = 8;
std::string g_scene;

// Which quad a column shows: 'A' (1-5), 'B' (8-11), 'C' (14-18), else a miss.
char QuadAt(unsigned x)
{
    if (x >= 1 && x <= 5) return 'A';
    if (x >= 8 && x <= 11) return 'B';
    if (x >= 14 && x <= 18) return 'C';
    return 0;
}

prism::RendererOptions Options()
{
    prism::RendererOptions result = prism::RendererOptions::FromEnvironment();
    result.color = {};
    result.color.workingSpace = "lin_rec709";  // authored colours pass unconverted
    return result;
}

std::vector<prism::MaterialOutputDesc> Declared()
{
    return {{"base_color", ""}, {"rough", "specular_roughness"}, {"coat", ""}, {"half", "NG/Mul/in2"}};
}

struct Loaded {
    prism::Scene scene;
    Loaded(prism::Renderer const& renderer, std::vector<prism::MaterialOutputDesc> outputs, bool strict = false)
        : scene(renderer.createScene([&] {
              prism::SceneOptions o;
              o.materialOutputs = std::move(outputs);
              o.strict = strict;
              return o;
          }()))
    {
        auto stage = pxr::UsdStage::Open(g_scene);
        if (!stage) throw std::runtime_error("cannot open " + g_scene);
        prism::usd::Load(scene, stage);
    }
};

prism::SessionOptions SessionFor(prism::Scene const& scene, std::vector<prism::Aov> aovs,
                                 std::vector<std::string> materialAovs, int samples = 1)
{
    prism::SessionOptions options;
    options.device = prism::DevicePreference::Cpu;
    options.allowFallback = false;
    options.width = kWidth;
    options.height = kHeight;
    (void)scene;
    options.cameraDesc = prism::usd::LoadCamera(pxr::UsdStage::Open(g_scene), pxr::SdfPath("/World/Camera"));
    options.aovs = std::move(aovs);
    options.materialAovs = std::move(materialAovs);
    options.settings.samples = samples;
    options.settings.adaptiveThreshold = 0.0f;
    return options;
}

float const* At(prism::Image const& image, unsigned x, unsigned y)
{
    return image.floats() + (size_t(y) * image.width() + x) * image.channels();
}

bool SameBits(prism::Image const& a, prism::Image const& b)
{
    return a.width() == b.width() && a.height() == b.height() && a.channels() == b.channels() &&
           std::memcmp(a.data(), b.data(), a.valueCount() * 4) == 0;
}

// The expected values of the declared outputs at a column (A's base colour
// is textured: only finite and in [0, 1]).
void Expect(char quad, float* base, float& rough, float& coat, float& half)
{
    base[0] = base[1] = base[2] = 0.0f;
    rough = coat = half = 0.0f;
    if (quad == 'A') rough = 0.3f;
    if (quad == 'B') {
        base[0] = 0.1f, base[1] = 0.2f, base[2] = 0.4f;
        rough = 0.2f;  // 0.4 x 0.5 through the nodegraph
        half = 0.5f;
    }
    if (quad == 'C') {
        base[0] = 0.3f, base[1] = 0.2f, base[2] = 0.1f;
        rough = 0.6f;  // 1.2 x 0.5
        half = 0.5f;
    }
}

void CheckValues(std::string const& label, prism::Image const& base, prism::Image const& rough,
                 prism::Image const& coat, prism::Image const& half)
{
    check(base.channels() == 3 && rough.channels() == 1 && coat.channels() == 1 && half.channels() == 1,
          label + ": channel counts");
    if (failures) return;
    for (unsigned y = 0; y < kHeight; ++y)
        for (unsigned x = 0; x < kWidth; ++x) {
            const char quad = QuadAt(x);
            const std::string where = label + " at (" + std::to_string(x) + ", " + std::to_string(y) + ")";
            float eb[3], er, ec, eh;
            Expect(quad, eb, er, ec, eh);
            float const* b = At(base, x, y);
            if (quad == 'A') {
                for (int c = 0; c < 3; ++c)
                    check(std::isfinite(b[c]) && b[c] >= 0.0f && b[c] <= 1.0f, "A's textured base_color" + where);
            } else {
                for (int c = 0; c < 3; ++c)
                    check(b[c] == eb[c], "base_color" + where + ": " + std::to_string(b[c]) + " != " +
                                             std::to_string(eb[c]));
            }
            check(*At(rough, x, y) == er, "rough" + where + ": " + std::to_string(*At(rough, x, y)));
            check(*At(coat, x, y) == ec, "coat" + where);
            check(*At(half, x, y) == eh, "half" + where + ": " + std::to_string(*At(half, x, y)));
        }
}

void Values(prism::Renderer const& renderer)
{
    Loaded loaded(renderer, Declared());
    loaded.scene.commit();
    for (auto const& d : loaded.scene.diagnostics())
        check(d.level == prism::DiagnosticLevel::Info, "unexpected diagnostic: " + d.message);
    prism::Session session = renderer.createSession(
        loaded.scene, SessionFor(loaded.scene, {prism::Aov::Color}, {"base_color", "rough", "coat", "half"}, 4));
    const prism::RenderResult result = session.render();
    CheckValues("batch", result.materialAov("base_color"), result.materialAov("rough"), result.materialAov("coat"),
                result.materialAov("half"));
    check(result.materialAovTypes.at("base_color") == "color3" && result.materialAovTypes.at("rough") == "float",
          "material AOV types");

    // The colour is the same without declared outputs.
    Loaded plain(renderer, {});
    plain.scene.commit();
    prism::Session plainSession =
        renderer.createSession(plain.scene, SessionFor(plain.scene, {prism::Aov::Color}, {}, 4));
    const prism::RenderResult plainResult = plainSession.render();
    check(SameBits(plainResult.aov(prism::Aov::Color), result.aov(prism::Aov::Color)),
          "declaring outputs changed the colour");
    // A scene without declared outputs has no material AOVs to ask for.
    bool threw = false;
    try {
        prism::Session none = renderer.createSession(plain.scene, SessionFor(plain.scene, {}, {"rough"}));
        none.render();
    } catch (prism::Error const& error) {
        threw = error.code() == prism::ErrorCode::InvalidArgument;
    }
    check(threw, "a material AOV nothing declares must throw InvalidArgument");

    // Progressive: evaluated once per accumulation, equal to the batch values.
    prism::Session progressive = renderer.createSession(
        loaded.scene, SessionFor(loaded.scene, {prism::Aov::Color}, {"base_color", "rough", "coat", "half"}, 64));
    std::mutex seenMutex;
    std::set<void const*> seen;
    std::atomic<int> calls{0};
    progressive.start([&](prism::ProgressInfo const&) {
        ++calls;
        const prism::Image image = progressive.materialAov("rough");
        std::lock_guard lock(seenMutex);
        if (!image.empty()) seen.insert(image.data());
        return true;
    });
    const prism::SessionStatus status = progressive.wait(120.0);
    check(status.state == prism::SessionState::Converged, "the progressive render did not converge");
    check(status.samples >= 64, "the progressive render ran " + std::to_string(status.samples) + " passes");
    const prism::Image rough = progressive.materialAov("rough");
    {
        std::lock_guard lock(seenMutex);
        seen.insert(rough.data());
        check(seen.size() == 1, "the progressive material AOV was published " + std::to_string(seen.size()) +
                                    " times in one accumulation (calls: " + std::to_string(calls.load()) + ")");
    }
    CheckValues("progressive", progressive.materialAov("base_color"), rough, progressive.materialAov("coat"),
                progressive.materialAov("half"));
    check(SameBits(progressive.materialAov("base_color"), result.materialAov("base_color")),
          "progressive base_color differs from the batch one");
    bool notFound = false;
    try {
        progressive.materialAov("nothing");
    } catch (prism::Error const& error) {
        notFound = error.code() == prism::ErrorCode::NotFound;
    }
    check(notFound, "materialAov of a name the session does not render must throw NotFound");
    // A restart evaluates again (a new accumulation), with the same values.
    progressive.restart();
    progressive.wait(120.0);
    check(progressive.materialAov("rough").data() != rough.data(), "a restart did not evaluate the AOVs again");
    check(SameBits(progressive.materialAov("rough"), rough), "a restart changed the values");

    // Material AOVs alone: nothing to trace, the accumulation is complete at once.
    prism::Session alone = renderer.createSession(loaded.scene, SessionFor(loaded.scene, {}, {"rough", "half"}));
    alone.start();
    const prism::SessionStatus aloneStatus = alone.wait(60.0);
    check(aloneStatus.state == prism::SessionState::Converged, "a material-AOV-only progressive render converges");
    check(SameBits(alone.materialAov("rough"), result.materialAov("rough")), "material-only progressive values");
    bool aovMissing = false;
    try {
        alone.aov(prism::Aov::Color);
    } catch (prism::Error const&) {
        aovMissing = true;
    }
    check(aovMissing, "a material-AOV-only session renders no colour");
}

// A source that resolves but is not a value (B's and C's node itself, not an
// input of it: A does not have it), and one no material has.
void Failures(prism::Renderer const& renderer)
{
    {
        Loaded loaded(renderer, {{"rough", "specular_roughness"}, {"file", "NG/Mul"}, {"nowhere", "NG/none"}});
        loaded.scene.commit();
        bool fileWarning = false, nowhereWarning = false;
        for (auto const& d : loaded.scene.diagnostics()) {
            if (d.level == prism::DiagnosticLevel::Warning && (d.message.find("/World/Looks/B") != std::string::npos || d.message.find("/World/Looks/C") != std::string::npos) &&
                d.message.find("'file'") != std::string::npos)
                fileWarning = true;
            else if (d.level == prism::DiagnosticLevel::Warning && d.message.find("'nowhere'") != std::string::npos)
                nowhereWarning = true;
            else
                check(d.level == prism::DiagnosticLevel::Info, "unexpected diagnostic: " + d.message);
        }
        check(fileWarning, "no Warning names material /World/Looks/B and output 'file'");
        check(nowhereWarning, "no Warning for the output whose source no material has");
        prism::Session session =
            renderer.createSession(loaded.scene, SessionFor(loaded.scene, {}, {"rough", "file", "nowhere"}));
        const prism::RenderResult result = session.render();
        for (unsigned y = 0; y < kHeight; ++y)
            for (unsigned x = 0; x < kWidth; ++x) {
                const float file = *At(result.materialAov("file"), x, y);
                const std::string where = " at (" + std::to_string(x) + ", " + std::to_string(y) + ")";
                if (QuadAt(x) == 'B' || QuadAt(x) == 'C') check(std::isnan(file), "the failed output is NaN on B and C" + where);
                else check(file == 0.0f, "the failed output is 0 elsewhere (A has no NG)" + where);
                check(*At(result.materialAov("nowhere"), x, y) == 0.0f, "an output no material has is 0" + where);
            }
        const float r = *At(result.materialAov("rough"), 9, 3);
        check(r == 0.2f, "other outputs still evaluate on B: " + std::to_string(r));
    }
    {
        Loaded strict(renderer, {{"file", "NG/Mul"}}, true);
        bool threw = false;
        try {
            strict.scene.commit();
        } catch (prism::Error const& error) {
            threw = std::string(error.what()).find("'file'") != std::string::npos;
            if (!threw) std::cerr << "strict message: " << error.what() << '\n';
        }
        check(threw, "strict mode must fail the commit naming the output");
        bool error = false;
        for (auto const& d : strict.scene.diagnostics())
            error |= d.level == prism::DiagnosticLevel::Error && d.message.find("'file'") != std::string::npos;
        check(error, "strict mode makes the failed output an Error diagnostic");
    }
}

// ── The CLI test's checks (tests/unit/cli/cli_material_aovs.cmake).

struct ExrImage {
    OIIO::ImageSpec spec;
    std::vector<float> pixels;
};

bool Read(std::string const& path, ExrImage& image)
{
    auto in = OIIO::ImageInput::open(path);
    if (!in) {
        std::cerr << "cannot open " << path << '\n';
        return false;
    }
    image.spec = in->spec();
    image.pixels.resize(size_t(image.spec.width) * image.spec.height * image.spec.nchannels);
    return in->read_image(0, 0, 0, image.spec.nchannels, OIIO::TypeDesc::FLOAT, image.pixels.data());
}

float Channel(ExrImage const& image, std::string const& name, unsigned x, unsigned y)
{
    const int c = image.spec.channelindex(name);
    if (c < 0) return std::nanf("");
    return image.pixels[(size_t(y) * image.spec.width + x) * image.spec.nchannels + size_t(c)];
}

int CheckExr(std::string const& plainPath, std::string const& aovsPath)
{
    ExrImage plain, aovs;
    if (!Read(plainPath, plain) || !Read(aovsPath, aovs)) return 1;
    for (char const* name : {"rough.Y", "base_color.R", "base_color.G", "base_color.B", "half.Y"})
        check(aovs.spec.channelindex(name) >= 0, std::string("the EXR has no channel ") + name);
    check(plain.spec.width == int(kWidth) && aovs.spec.width == int(kWidth), "image width");
    if (failures) return 1;
    for (unsigned y = 0; y < kHeight; ++y)
        for (unsigned x = 0; x < kWidth; ++x) {
            const std::string where = " at (" + std::to_string(x) + ", " + std::to_string(y) + ")";
            for (char const* c : {"R", "G", "B"})
                check(Channel(plain, c, x, y) == Channel(aovs, c, x, y),
                      std::string("the colour differs with material AOVs (") + c + ")" + where);
            float eb[3], er, ec, eh;
            Expect(QuadAt(x), eb, er, ec, eh);
            check(Channel(aovs, "rough.Y", x, y) == er, "rough.Y" + where);
            check(Channel(aovs, "half.Y", x, y) == eh, "half.Y" + where);
            if (QuadAt(x) != 'A') {
                check(Channel(aovs, "base_color.R", x, y) == eb[0] && Channel(aovs, "base_color.G", x, y) == eb[1] &&
                          Channel(aovs, "base_color.B", x, y) == eb[2],
                      "base_color" + where);
            }
        }
    return failures ? 1 : 0;
}

// A layer the CLI wrote for a glTF or OBJ scene: present, finite, nonzero
// somewhere (where the geometry is).
int CheckLayer(std::string const& path, std::string const& layer)
{
    ExrImage image;
    if (!Read(path, image)) return 1;
    std::vector<int> channels;
    for (int c = 0; c < image.spec.nchannels; ++c)
        if (image.spec.channelnames[size_t(c)].rfind(layer + ".", 0) == 0) channels.push_back(c);
    check(!channels.empty(), "no channel of layer " + layer + " in " + path);
    bool nonzero = false;
    for (size_t p = 0; p < size_t(image.spec.width) * image.spec.height; ++p)
        for (int c : channels) {
            const float v = image.pixels[p * image.spec.nchannels + size_t(c)];
            check(std::isfinite(v), "a value of " + layer + " is not finite");
            nonzero |= v != 0.0f;
            if (failures) return 1;
        }
    check(nonzero, "layer " + layer + " is 0 everywhere");
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 4 && std::string(argv[1]) == "--check-exr") return CheckExr(argv[2], argv[3]);
    if (argc == 4 && std::string(argv[1]) == "--check-layer") return CheckLayer(argv[2], argv[3]);
    if (argc < 2) {
        std::cerr << "usage: prism_material_aovs_usd_test <fixtures directory>\n";
        return 2;
    }
    g_scene = (std::filesystem::path(argv[1]) / "material_aovs.usda").string();
    const prism::RendererOptions options = Options();
    if (options.materials.materialxLibraries.empty()) {
        std::cout << "SKIP: no MaterialX libraries (PRISM_MATERIALX_LIBRARY_PATH)\n";
        return 77;
    }
    try {
        const prism::Renderer renderer(options);
        Values(renderer);
        Failures(renderer);
    } catch (std::exception const& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "material AOVs of USD materials: all checks passed\n";
    return 0;
}
