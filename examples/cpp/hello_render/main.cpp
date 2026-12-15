// Builds a small scene in memory, renders it progressively, edits a material,
// renders again and writes both images as PPM files.
//
//   hello_render [output-prefix] [cpu|vulkan|metal|auto]

#include "write_ppm.h"

#include <prism/renderer.h>

#include <cstdint>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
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

// Waits until the progressive session has converged on `revision`, printing
// the progress.
prism::SessionStatus WaitForRevision(prism::Session const& session, uint64_t revision)
{
    for (;;) {
        const prism::SessionStatus status = session.wait(0.2);
        std::cout << '\r' << int(status.fraction * 100.0) << "% (" << status.samples << " samples)  " << std::flush;
        if (status.revision >= revision && status.state != prism::SessionState::Running) {
            std::cout << '\n';
            return status;
        }
        // The session takes a new revision at its next pass boundary.
        if (status.state != prism::SessionState::Running) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

} // namespace

int main(int argc, char** argv)
{
    const std::string prefix = argc > 1 ? argv[1] : "hello_render";
    const std::string device = argc > 2 ? argv[2] : "cpu";

    try {
        prism::Renderer renderer;  // options from the environment (OCIO, PRISM_*)
        prism::Scene scene = renderer.createScene();

        // A floor quad. Buffers must stay valid until commit().
        const std::vector<float> points{-2, -2, 0, 2, -2, 0, 2, 2, 0, -2, 2, 0};
        const std::vector<int32_t> counts{4}, indices{0, 1, 2, 3};
        prism::MeshDesc quad;
        quad.points = prism::Constant(prism::BufferView::Of(points, 3, prism::DataType::Float32));
        quad.faceVertexCounts = prism::BufferView::Of(counts, 1, prism::DataType::Int32);
        quad.faceVertexIndices = prism::BufferView::Of(indices, 1, prism::DataType::Int32);

        prism::MaterialDesc grey;  // Kind::Diffuse by default
        grey.color = prism::Color3(0.5f);
        prism::InstanceDesc floor;
        floor.prototype = scene.addMesh(quad);
        floor.materials = {scene.addMaterial(grey)};
        scene.addInstance(floor);

        // An analytic sphere resting on it.
        const std::vector<float> centre{0, 0, 0.5f}, radius{0.5f};
        prism::SpheresDesc ball;
        ball.centers = prism::Constant(prism::BufferView::Of(centre, 3, prism::DataType::Float32));
        ball.radii = prism::BufferView::Of(radius, 1, prism::DataType::Float32);

        prism::MaterialDesc ballMaterial;
        ballMaterial.color = prism::Color3(0.8f, 0.2f, 0.1f);
        const prism::MaterialId ballMaterialId = scene.addMaterial(ballMaterial);
        prism::InstanceDesc sphere;
        sphere.prototype = scene.addSpheres(ball);
        sphere.materials = {ballMaterialId};
        scene.addInstance(sphere);

        prism::EnvironmentDesc sky;
        sky.kind = prism::EnvironmentDesc::Kind::Constant;
        sky.color = prism::Color3(0.25f, 0.5f, 0.75f);
        scene.addEnvironment(sky);

        prism::LightDesc lamp;  // a sphere light
        lamp.transform = prism::Constant(Translate(1, -1, 3));
        lamp.intensity = 10;
        scene.addLight(lamp);

        prism::CameraDesc lens;  // looks down -Z, like a USD camera
        lens.cameraToWorld = prism::Constant(Translate(0, 0, 5));
        lens.focalLength = 30;
        const prism::CameraId camera = scene.addCamera(lens);

        // Publish the edits: materials compile, meshes convert, the
        // acceleration structure is built.
        const prism::CommitResult commit = scene.commit();
        std::cout << commit.instances << " instances, " << commit.triangles << " triangles\n";
        for (prism::Diagnostic const& note : scene.diagnostics())
            std::cerr << note.category << ": " << note.message << '\n';

        // A session renders the committed scene on a device.
        prism::SessionOptions options;
        options.camera = camera;
        options.width = 640;
        options.height = 360;
        options.settings.samples = 64;
        options.settings.adaptiveThreshold = 0.0f;  // every pixel gets all its samples
        if (device == "cpu") options.device = prism::DevicePreference::Cpu;
        else if (device == "vulkan") options.device = prism::DevicePreference::Vulkan;
        else if (device == "metal") options.device = prism::DevicePreference::Metal;
        else options.device = prism::DevicePreference::Auto;
        prism::Session session = renderer.createSession(scene, options);
        std::cout << "device: " << session.device().name << '\n';

        // Progressive rendering: start() returns at once; a preview appears
        // first and the image refines until the samples are done.
        session.start();
        WaitForRevision(session, commit.revision);
        WritePpm(prefix + "_1.ppm", session.aov(prism::Aov::Color));

        // Edit the scene and commit: the running session starts a new
        // accumulation on the new revision. Only the material is rebuilt.
        ballMaterial.color = prism::Color3(0.1f, 0.7f, 0.2f);
        scene.updateMaterial(ballMaterialId, ballMaterial);
        const prism::CommitResult edit = scene.commit();
        std::cout << "committed revision " << edit.revision << ", " << edit.materialsCompiled << " materials compiled\n";
        WaitForRevision(session, edit.revision);
        WritePpm(prefix + "_2.ppm", session.aov(prism::Aov::Color));

        session.cancel();
        session.wait();
    } catch (prism::Error const& error) {
        std::cerr << "PrismRT error " << int(error.code()) << ": " << error.what() << '\n';
        prism::finishDeviceTeardowns();
        return 1;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
        prism::finishDeviceTeardowns();
        return 1;
    }
    prism::finishDeviceTeardowns();
    return 0;
}
