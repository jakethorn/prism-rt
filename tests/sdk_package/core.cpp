// Prism::prism alone: a sphere rendered on the CPU.
#include <prism/renderer.h>
#include <prism/version.h>

#include <cstdint>
#include <iostream>
#include <vector>

int main()
{
    int status = 0;
    try {
        std::cout << "PrismRT " << prism::Version() << '\n';
        prism::Renderer renderer;
        prism::Scene scene = renderer.createScene();
        const std::vector<float> centre{0, 0, 0}, radius{1};
        prism::SpheresDesc ball;
        ball.centers = prism::Constant(prism::BufferView::Of(centre, 3, prism::DataType::Float32));
        ball.radii = prism::BufferView::Of(radius, 1, prism::DataType::Float32);
        prism::InstanceDesc sphere;
        sphere.prototype = scene.addSpheres(ball);
        sphere.materials = {scene.addMaterial(prism::MaterialDesc{})};
        scene.addInstance(sphere);
        prism::EnvironmentDesc sky;
        sky.kind = prism::EnvironmentDesc::Kind::Constant;
        scene.addEnvironment(sky);
        prism::CameraDesc lens;
        prism::Matrix4d cameraToWorld;
        cameraToWorld[3][2] = 5;
        lens.cameraToWorld = prism::Constant(cameraToWorld);
        const prism::CameraId camera = scene.addCamera(lens);
        scene.commit();

        prism::SessionOptions options;
        options.device = prism::DevicePreference::Cpu;
        options.camera = camera;
        options.width = 16;
        options.height = 16;
        options.settings.samples = 4;
        options.settings.adaptiveThreshold = 0.0f;
        prism::Session session = renderer.createSession(scene, options);
        const prism::RenderResult result = session.render();
        const prism::Image& color = result.aov(prism::Aov::Color);
        // The sphere covers the centre: a lit, non-black pixel.
        const float* pixel = color.floats() + (8 * color.width() + 8) * color.channels();
        std::cout << "centre " << pixel[0] << ' ' << pixel[1] << ' ' << pixel[2] << '\n';
        status = pixel[0] > 0.0f ? 0 : 1;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    prism::finishDeviceTeardowns();
    if (status == 0) std::cout << "sdk package core: ok\n";
    return status;
}
