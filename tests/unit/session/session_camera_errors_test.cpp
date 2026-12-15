// Public-API behaviour the front ends share, through include/prism only:
//   - an infinite, inverted or empty far clip renders as the unbounded far
//     clip does, bit for bit (the clipping range repair every front end applies);
//   - SceneOptions::strict is off by default, and then a material that fails to
//     load commits with an Error diagnostic and renders (the magenta error
//     material); with strict on, commit() throws.
#include <prism/renderer.h>
#include <prism/session.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <string>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

prism::Matrix4d translate(double x, double y, double z)
{
    prism::Matrix4d m;
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    return m;
}

void addQuad(prism::Scene& scene, prism::MaterialId material)
{
    static const std::vector<float> points{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0};
    static const std::vector<int32_t> counts{4}, indices{0, 1, 2, 3};
    prism::MeshDesc mesh;
    mesh.points = prism::Constant(prism::BufferView::Of(points, 3, prism::DataType::Float32));
    mesh.faceVertexCounts = prism::BufferView::Of(counts, 1, prism::DataType::Int32);
    mesh.faceVertexIndices = prism::BufferView::Of(indices, 1, prism::DataType::Int32);
    prism::InstanceDesc instance;
    instance.prototype = scene.addMesh(mesh);
    instance.materials = {material};
    scene.addInstance(instance);
    prism::EnvironmentDesc environment;
    environment.kind = prism::EnvironmentDesc::Kind::Constant;
    environment.color = prism::Color3(0.25f, 0.5f, 0.75f);
    scene.addEnvironment(environment);
}

prism::CameraDesc cameraWith(float nearClip, float farClip)
{
    prism::CameraDesc camera;
    camera.cameraToWorld = prism::Constant(translate(0, 0, 4));
    camera.focalLength = 20;
    camera.nearClip = nearClip;
    camera.farClip = farClip;
    return camera;
}

prism::Image render(prism::Renderer const& renderer, prism::Scene& scene, prism::CameraDesc const& camera)
{
    prism::SessionOptions options;
    options.device = prism::DevicePreference::Cpu;
    options.width = 32;
    options.height = 24;
    options.cameraDesc = camera;
    options.aovs = {prism::Aov::Color};
    options.settings.samples = 4;
    options.settings.adaptiveThreshold = 0.0f;
    options.settings.seed = 0;
    return renderer.createSession(scene, options).render().aov(prism::Aov::Color);
}

bool sameBits(prism::Image const& a, prism::Image const& b)
{
    return a.width() == b.width() && a.height() == b.height() && a.channels() == b.channels() &&
           std::memcmp(a.floats(), b.floats(), size_t(a.width()) * a.height() * a.channels() * sizeof(float)) == 0;
}

bool finiteAndLit(prism::Image const& image)
{
    double sum = 0;
    for (size_t i = 0; i < size_t(image.width()) * image.height() * image.channels(); ++i) {
        if (!std::isfinite(image.floats()[i])) return false;
        sum += image.floats()[i];
    }
    return sum > 0;
}

void clippingRange(prism::Renderer const& renderer)
{
    prism::Scene scene = renderer.createScene();
    prism::MaterialDesc red;
    red.color = prism::Color3(0.8f, 0.1f, 0.1f);
    addQuad(scene, scene.addMaterial(red));
    scene.commit();
    const prism::Image reference = render(renderer, scene, cameraWith(0.1f, 1e30f));
    check(finiteAndLit(reference), "the reference render has light");
    const float inf = std::numeric_limits<float>::infinity();
    check(sameBits(reference, render(renderer, scene, cameraWith(0.1f, inf))), "an infinite far clip repairs");
    check(sameBits(reference, render(renderer, scene, cameraWith(0.1f, 0.05f))), "an inverted far clip repairs");
    check(sameBits(reference, render(renderer, scene, cameraWith(0.1f, 0.1f))), "an empty clipping range repairs");
    check(sameBits(reference, render(renderer, scene, cameraWith(0.1f, 100.0f))), "a valid far clip is unchanged");
    // A session whose camera is set later repairs the same way.
    prism::SessionOptions options;
    options.device = prism::DevicePreference::Cpu;
    options.width = 32;
    options.height = 24;
    options.cameraDesc = cameraWith(0.1f, 100.0f);
    options.aovs = {prism::Aov::Color};
    options.settings.samples = 4;
    options.settings.adaptiveThreshold = 0.0f;
    options.settings.seed = 0;
    prism::Session session = renderer.createSession(scene, options);
    session.setCamera(cameraWith(0.1f, inf));
    check(sameBits(reference, session.render().aov(prism::Aov::Color)), "setCamera with an infinite far clip repairs");
}

// A material document that does not load.
prism::MaterialDesc brokenMaterial()
{
    prism::MaterialDesc broken;
    broken.kind = prism::MaterialDesc::Kind::MaterialXString;
    broken.document = "<?xml version=\"1.0\"?><materialx version=\"1.39\"><surfacematerial name=\"M\" type=\"material\">"
                      "<input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"s\"/></surfacematerial>"
                      "<no_such_shader_node name=\"s\" type=\"surfaceshader\"/></materialx>";
    broken.name = "broken";
    return broken;
}

void strictDefault(prism::Renderer const& renderer)
{
    check(!prism::SceneOptions{}.strict && !prism::SceneOptions::BuiltIn().strict &&
              !prism::SceneOptions::FromEnvironment().strict,
          "strict is off by default");
    {
        prism::Scene scene = renderer.createScene();
        addQuad(scene, scene.addMaterial(brokenMaterial()));
        bool threw = false;
        try {
            scene.commit();
        } catch (std::exception const& error) {
            threw = true;
            std::cerr << "unexpected: " << error.what() << '\n';
        }
        check(!threw, "a failed material does not fail the commit by default");
        bool error = false;
        for (auto const& d : scene.diagnostics()) error |= d.level == prism::DiagnosticLevel::Error;
        check(error, "a failed material gives an Error diagnostic");
        check(finiteAndLit(render(renderer, scene, cameraWith(0.1f, 100.0f))), "the scene renders with the error material");
    }
    {
        prism::SceneOptions options;
        options.strict = true;
        prism::Scene scene = renderer.createScene(options);
        addQuad(scene, scene.addMaterial(brokenMaterial()));
        bool threw = false;
        try {
            scene.commit();
        } catch (prism::Error const& error) {
            threw = error.code() == prism::ErrorCode::InvalidArgument;
        }
        check(threw, "strict: a failed material fails the commit with InvalidArgument");
    }
}

} // namespace

int main()
{
    try {
        prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
        options.color = {};
        options.color.workingSpace = "lin_rec709";
        const prism::Renderer renderer(options);
        clippingRange(renderer);
        strictDefault(renderer);
    } catch (std::exception const& error) {
        std::cerr << "FAILED: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    if (failures) return 1;
    std::cout << "prism_session_camera_errors_test passed\n";
    return 0;
}
