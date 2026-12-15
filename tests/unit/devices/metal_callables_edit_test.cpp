// Metal's material layout across structural edits (layout_rules.h
// CallablesByPrograms, metal_device.mm), read from the device's load profile
// marks:
// - in one session, a scene of one program renders with the compute kernel;
// - a material of a second program added (the scene's first structural edit)
//   switches to callables, which compiles both programs' callables;
// - a material of a third program compiles only its callable, and links the
//   other two from the device;
// - removing that material again compiles nothing (the pipeline is kept);
// - a second session (a new device) of the three programs added in another
//   order compiles no callable: each is cached by its program's code, not by
//   its index in the set.
// Each image agrees with the CPU device's in mean luminance.
//   prism_metal_callables_edit_test
//   (PRISM_LOAD_PROFILE=1, an empty PRISM_CACHE_DIR, PRISM_METAL_CALLABLES unset or auto)
#include <prism/renderer.h>
#include <prism/scene.h>
#include <prism/session.h>

#include <cmath>
#include <cstdio>
#include <format>
#include <iostream>
#include <memory>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}

// What the process writes to stderr (the load profile marks, the device's
// log) while it lives.
class StderrCapture {
public:
    StderrCapture()
    {
        std::fflush(stderr);
        m_file = std::tmpfile();
        if (!m_file) throw std::runtime_error("no temporary file");
        m_saved = dup(2);
        dup2(fileno(m_file), 2);
    }
    std::string finish()
    {
        std::cerr.flush();
        std::fflush(stderr);
        dup2(m_saved, 2);
        close(m_saved);
        std::string text;
        std::rewind(m_file);
        char buffer[4096];
        for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), m_file)) > 0;) text.append(buffer, n);
        std::fclose(m_file);
        return text;
    }

private:
    std::FILE* m_file = nullptr;
    int m_saved = -1;
};

// Three surfaces of distinct structure: three MDL programs.
prism::MaterialDesc Material(int kind)
{
    static const char* const kSurfaces[] = {
        "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n"
        "    <input name=\"base_color\" type=\"color3\" value=\"0.8, 0.3, 0.2\" />\n"
        "    <input name=\"specular_roughness\" type=\"float\" value=\"0.4\" />\n"
        "  </open_pbr_surface>\n",
        "  <standard_surface name=\"Surface\" type=\"surfaceshader\">\n"
        "    <input name=\"base_color\" type=\"color3\" value=\"0.2, 0.7, 0.3\" />\n"
        "    <input name=\"metalness\" type=\"float\" value=\"1\" />\n"
        "    <input name=\"specular_roughness\" type=\"float\" value=\"0.3\" />\n"
        "  </standard_surface>\n",
        "  <gltf_pbr name=\"Surface\" type=\"surfaceshader\">\n"
        "    <input name=\"base_color\" type=\"color3\" value=\"0.2, 0.3, 0.8\" />\n"
        "    <input name=\"roughness\" type=\"float\" value=\"0.6\" />\n"
        "    <input name=\"metallic\" type=\"float\" value=\"0\" />\n"
        "  </gltf_pbr>\n",
    };
    prism::MaterialDesc desc;
    desc.kind = prism::MaterialDesc::Kind::MaterialXString;
    desc.name = std::format("program{}", kind);
    desc.document = std::string("<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n") + kSurfaces[kind] +
        "  <surfacematerial name=\"Material\" type=\"material\">\n"
        "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
        "  </surfacematerial>\n</materialx>\n";
    return desc;
}

prism::Matrix4d Translate(double x, double y, double z)
{
    prism::Matrix4d m;
    m[3][0] = x;
    m[3][1] = y;
    m[3][2] = z;
    return m;
}

prism::SpheresDesc UnitSphere()
{
    static const std::vector<float> centers{0, 0, 0}, radii{1};
    prism::SpheresDesc desc;
    desc.centers = prism::Constant(prism::BufferView::Of(centers, 3, prism::DataType::Float32));
    desc.radii = prism::BufferView::Of(radii, 1, prism::DataType::Float32);
    return desc;
}

struct Built {
    prism::Scene scene;
    prism::SpheresId sphere;
    prism::CameraId camera;
    prism::InstanceId balls[3];
    prism::MaterialId materials[3];
};

void AddBall(Built& b, int kind)
{
    b.materials[kind] = b.scene.addMaterial(Material(kind));
    prism::InstanceDesc ball;
    ball.prototype = b.sphere;
    ball.transform = prism::Constant(Translate(-2.2 + 2.2 * kind, 0, 0));
    ball.materials = {b.materials[kind]};
    ball.primId = kind + 1;
    b.balls[kind] = b.scene.addInstance(ball);
}

void Setup(Built& b)
{
    b.sphere = b.scene.addSpheres(UnitSphere());
    prism::EnvironmentDesc environment;
    environment.kind = prism::EnvironmentDesc::Kind::Constant;
    environment.color = prism::Color3(0.6f, 0.65f, 0.7f);
    b.scene.addEnvironment(environment);
    prism::LightDesc light;
    light.transform = prism::Constant(Translate(0, 3, 4));
    light.intensity = 20.0f;
    b.scene.addLight(light);
    prism::CameraDesc camera;
    camera.cameraToWorld = prism::Constant(Translate(0, 0, 9));
    camera.focalLength = 30;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    b.camera = b.scene.addCamera(camera);
}

prism::SessionOptions Options(prism::CameraId camera, prism::DevicePreference device)
{
    prism::SessionOptions options;
    options.device = device;
    options.width = 64;
    options.height = 48;
    options.camera = camera;
    options.settings.samples = 16;
    options.settings.adaptiveThreshold = 0.0f;
    options.settings.seed = 1;
    return options;
}

double MeanLuminance(prism::RenderResult const& result)
{
    prism::Image const& image = result.aov(prism::Aov::Color);
    if (image.empty()) return 0.0;
    const size_t channels = image.channels();
    double sum = 0.0;
    for (size_t i = 0; i + 2 < image.valueCount(); i += channels)
        sum += 0.2126 * image.floats()[i] + 0.7152 * image.floats()[i + 1] + 0.0722 * image.floats()[i + 2];
    return sum / double(image.width() * image.height());
}

// The marks of one render: the compute kernel's and the callables'.
struct Marks {
    int kernels = 0;                  // metal.kernel variant=main
    int callables = 0;                // metal.callables variant=main
    int programs = -1, compiled = -1, reused = -1;
    std::string pipeline;             // linked or kept
};

Marks Parse(std::string const& log)
{
    Marks marks;
    static const std::regex kernel(R"(mark metal\.kernel variant=main)");
    static const std::regex callables(
        R"(mark metal\.callables variant=main programs=(\d+) compiled=(\d+) reused=(\d+)(?: raygen=\w+)? pipeline=(\w+))");
    for (auto it = std::sregex_iterator(log.begin(), log.end(), kernel); it != std::sregex_iterator(); ++it)
        ++marks.kernels;
    for (auto it = std::sregex_iterator(log.begin(), log.end(), callables); it != std::sregex_iterator(); ++it) {
        ++marks.callables;
        marks.programs = std::stoi((*it)[1]);
        marks.compiled = std::stoi((*it)[2]);
        marks.reused = std::stoi((*it)[3]);
        marks.pipeline = (*it)[4];
    }
    return marks;
}

// Renders the scene's committed revision in `session` and on the CPU;
// returns the Metal session's marks.
Marks Render(prism::Renderer const& renderer, Built& b, prism::Session& session, std::string const& step)
{
    StderrCapture capture;
    const prism::RenderResult result = session.render();
    const std::string log = capture.finish();
    std::cout << "--- " << step << '\n' << log;
    prism::Session cpu = renderer.createSession(b.scene, Options(b.camera, prism::DevicePreference::Cpu));
    const double metal = MeanLuminance(result), reference = MeanLuminance(cpu.render());
    std::cout << std::format("mean luminance: metal {:.5f}, cpu {:.5f}\n", metal, reference);
    check(metal > 1e-3, step + ": black image");
    check(std::abs(metal - reference) <= 0.02 * reference,
          std::format("{}: mean luminance {} against the CPU device's {}", step, metal, reference));
    return Parse(log);
}

} // namespace

int main()
{
    try {
        prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
        prism::Renderer renderer(options);

        Built b{renderer.createScene()};
        Setup(b);
        AddBall(b, 0);
        b.scene.commit();
        prism::Session session = renderer.createSession(b.scene, Options(b.camera, prism::DevicePreference::Metal));
        if (session.device().kind != prism::DeviceKind::Metal) {
            std::cout << "skipped: no Metal device (" << session.deviceNote() << ")\n";
            return 77;
        }

        Marks m = Render(renderer, b, session, "one program");
        check(m.kernels == 1 && m.callables == 0, "one program: the compute kernel, not callables");

        AddBall(b, 1);
        b.scene.commit();
        m = Render(renderer, b, session, "a second program (the first structural edit)");
        check(m.kernels == 0 && m.callables == 1, "first structural edit: callables, not the compute kernel");
        check(m.programs == 2 && m.compiled == 2 && m.reused == 0,
              std::format("first structural edit: both callables compiled (programs {}, compiled {}, reused {})",
                          m.programs, m.compiled, m.reused));

        AddBall(b, 2);
        b.scene.commit();
        m = Render(renderer, b, session, "a third program");
        check(m.callables == 1 && m.programs == 3 && m.compiled == 1 && m.reused == 2,
              std::format("third program: only its callable compiled (programs {}, compiled {}, reused {})",
                          m.programs, m.compiled, m.reused));

        b.scene.remove(b.balls[2]);
        b.scene.remove(b.materials[2]);
        b.scene.commit();
        m = Render(renderer, b, session, "the third program removed");
        check(m.callables == 1 && m.programs == 2 && m.compiled == 0 && m.pipeline == "kept",
              std::format("third program removed: the earlier pipeline kept (programs {}, compiled {}, pipeline {})",
                          m.programs, m.compiled, m.pipeline));

        // A new device: the programs in another order, the callables from the shader cache.
        Built other{renderer.createScene()};
        Setup(other);
        for (int kind : {2, 0, 1}) AddBall(other, kind);
        other.scene.commit();
        prism::Session second = renderer.createSession(other.scene, Options(other.camera, prism::DevicePreference::Metal));
        m = Render(renderer, other, second, "a new session, the programs in another order");
        check(m.callables == 1 && m.programs == 3 && m.compiled == 0,
              std::format("new session: no callable compiled (programs {}, compiled {})", m.programs, m.compiled));
    } catch (std::exception const& error) {
        std::cerr << "FAILED: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Metal callable edit checks passed\n";
    return 0;
}
