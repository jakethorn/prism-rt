// A preview's stop (device.h, RenderDevice::RenderPreview): a preview that a
// stop interrupts is incomplete and reported so; one whose every pixel was
// written when the stop came is complete and kept. Hosts update the camera
// about as often as a preview takes, so dropping complete previews left few
// to show while the camera moved. On the CPU device.
//   prism_progressive_preview_stop_test
#include <prism/renderer.h>
#include <prism/scene.h>

#include "device/device.h"
#include "renderer/renderer_context.h"
#include "scene/scene_internal.h"
#include "scene/scene_manager.h"

#include <atomic>
#include <exception>
#include <iostream>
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

} // namespace

int main()
{
    using namespace prism::device;
    try {
        // A constant environment and nothing else: every camera ray escapes.
        prism::Renderer renderer;
        prism::Scene scene = renderer.createScene();
        prism::EnvironmentDesc environment;
        environment.kind = prism::EnvironmentDesc::Kind::Constant;
        environment.color = prism::Color3(0.25f, 0.5f, 0.75f);
        scene.addEnvironment(environment);
        scene.commit();
        SceneManager& manager = prism::detail::SceneAccess::committed(scene);
        auto device = CreateDevice(DevicePreference::Cpu, renderer.context()->deviceOptions());
        check(device && device->Info().kind == DeviceKind::Cpu, "the CPU device is created");
        if (!device) return 1;
        device->SceneChanged(manager);

        constexpr unsigned kPreview = 16;
        std::atomic<unsigned> written{0};
        PreviewRequest request;
        request.width = 64;
        request.height = 64;
        request.previewWidth = kPreview;
        request.previewHeight = kPreview;
        request.writePixel = [&](unsigned, unsigned, Color3 const&, float, RayHit const*) { ++written; };

        check(device->RenderPreview(manager, request) && written == kPreview * kPreview,
              "an uninterrupted preview is complete");

        // The stop comes once the last pixel is written (a host's camera
        // update while the preview is published): the preview is complete.
        written = 0;
        request.stopRequested = [&] { return written.load() == kPreview * kPreview; };
        check(device->RenderPreview(manager, request), "a stop after the last pixel keeps the preview");

        // A stop before any pixel: the preview is incomplete.
        written = 0;
        request.stopRequested = [] { return true; };
        check(!device->RenderPreview(manager, request) && written < kPreview * kPreview,
              "a stop before the preview ends reports it incomplete");
    } catch (std::exception const& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        ++failures;
    }
    if (failures == 0) std::cout << "preview stop: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
