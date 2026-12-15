// Renders a small in-memory scene through the public API alone (prism/renderer.h,
// linked with libprism only), for tools/ci/package_no_gpu_test.sh: a program
// built against a package's libraries on a machine without a GPU.
//
//   prism_sdk_render [auto|cpu|vulkan]
//
// Prints the device, its note and the mean of the colour AOV; fails on a
// render error, an image of the wrong size, a non-finite pixel or a black
// image.

#include <prism/renderer.h>

#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace {

// Matrix4d follows USD: row vectors, translation in row 3, local to world.
prism::Matrix4d Translate(double x, double y, double z)
{
    prism::Matrix4d m;
    m[3][0] = x;
    m[3][1] = y;
    m[3][2] = z;
    return m;
}

int Render(std::string const& device)
{
    constexpr unsigned kSize = 16;
    prism::Renderer renderer;
    prism::Scene scene = renderer.createScene();

    // A quad and a sphere under a constant sky and a sphere light. The
    // buffers stay valid until commit().
    const std::vector<float> points{-2, -2, 0, 2, -2, 0, 2, 2, 0, -2, 2, 0};
    const std::vector<int32_t> counts{4}, indices{0, 1, 2, 3};
    prism::MeshDesc quad;
    quad.points = prism::Constant(prism::BufferView::Of(points, 3, prism::DataType::Float32));
    quad.faceVertexCounts = prism::BufferView::Of(counts, 1, prism::DataType::Int32);
    quad.faceVertexIndices = prism::BufferView::Of(indices, 1, prism::DataType::Int32);
    prism::MaterialDesc grey;
    grey.color = prism::Color3(0.5f);
    prism::InstanceDesc floor;
    floor.prototype = scene.addMesh(quad);
    floor.materials = {scene.addMaterial(grey)};
    scene.addInstance(floor);

    const std::vector<float> centre{0, 0, 0.5f}, radius{0.5f};
    prism::SpheresDesc ball;
    ball.centers = prism::Constant(prism::BufferView::Of(centre, 3, prism::DataType::Float32));
    ball.radii = prism::BufferView::Of(radius, 1, prism::DataType::Float32);
    prism::MaterialDesc red;
    red.color = prism::Color3(0.8f, 0.2f, 0.1f);
    prism::InstanceDesc sphere;
    sphere.prototype = scene.addSpheres(ball);
    sphere.materials = {scene.addMaterial(red)};
    scene.addInstance(sphere);

    prism::EnvironmentDesc sky;
    sky.kind = prism::EnvironmentDesc::Kind::Constant;
    sky.color = prism::Color3(0.25f, 0.5f, 0.75f);
    scene.addEnvironment(sky);
    prism::LightDesc lamp;
    lamp.transform = prism::Constant(Translate(1, -1, 3));
    lamp.intensity = 10;
    scene.addLight(lamp);
    prism::CameraDesc lens;  // looks down -Z
    lens.cameraToWorld = prism::Constant(Translate(0, 0, 5));
    lens.focalLength = 30;
    const prism::CameraId camera = scene.addCamera(lens);
    scene.commit();

    prism::SessionOptions options;
    options.camera = camera;
    options.width = kSize;
    options.height = kSize;
    options.settings.samples = 4;
    options.settings.adaptiveThreshold = 0.0f;
    if (device == "cpu") options.device = prism::DevicePreference::Cpu;
    else if (device == "vulkan") options.device = prism::DevicePreference::Vulkan;
    else options.device = prism::DevicePreference::Auto;
    prism::Session session = renderer.createSession(scene, options);
    const prism::DeviceInfo info = session.device();
    std::cout << "device: " << (info.kind == prism::DeviceKind::Cpu ? "cpu" : "gpu") << " (" << info.name << ")\n";
    std::cout << "device note: " << session.deviceNote() << '\n';

    const prism::RenderResult result = session.render();
    prism::Image const& color = result.aov(prism::Aov::Color);
    if (color.width() != kSize || color.height() != kSize || color.channels() < 3) {
        std::cerr << "error: a " << color.width() << "x" << color.height() << " image with " << color.channels()
                  << " channels\n";
        return 1;
    }
    const float* pixels = color.floats();
    double sum = 0.0;
    for (size_t i = 0; i < size_t(kSize) * kSize; ++i) {
        for (unsigned c = 0; c < 3; ++c) {
            const float value = pixels[i * color.channels() + c];
            if (!std::isfinite(value)) {
                std::cerr << "error: a non-finite pixel\n";
                return 1;
            }
            sum += value;
        }
    }
    const double mean = sum / (double(kSize) * kSize * 3.0);
    std::cout << "rendered " << kSize << "x" << kSize << ", mean " << mean << '\n';
    if (!(mean > 0.0)) {
        std::cerr << "error: a black image\n";
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    int code = 1;
    try {
        code = Render(argc > 1 ? argv[1] : "auto");
    } catch (std::exception const& error) {  // prism::Error and the others
        std::cerr << "error: " << error.what() << '\n';
    }
    prism::finishDeviceTeardowns();
    return code;
}
