// A render the GPU cannot run because the image does not fit its buffer limits
// (RequireImageBuffers throws from the device) must not end the process: the
// Hydra render thread reports the failure (the renderError statistic), finishes
// without drawing an image, and the next run, at a size that fits, renders.
//
// PRISM_GPU_MAX_BUFFER_BYTES lowers the limit so that a small image hits it. Needs
// a Vulkan device (skipped without one); run under the GPU lock, one process at a time.
#include "integration_fixture.h"
#include "device/device.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

namespace {
using namespace pxr;
using namespace prism::hydra;
using namespace prism::hydra::test;

bool VulkanAvailable()
{
    for (auto const &info : prism::device::AvailableDevices(prism::RendererOptions::FromEnvironment().devices))
        if (info.kind == prism::device::DeviceKind::Vulkan) return true;
    return false;
}

void SetHook(const char *value)
{
#ifdef _WIN32
    _putenv_s("PRISM_GPU_MAX_BUFFER_BYTES", value ? value : "");
#else
    if (value) setenv("PRISM_GPU_MAX_BUFFER_BYTES", value, 1);
    else unsetenv("PRISM_GPU_MAX_BUFFER_BYTES");
#endif
}

std::string StringStat(VtDictionary const &stats, const char *name)
{
    auto it = stats.find(name);
    return it != stats.end() && it->second.IsHolding<std::string>()
        ? it->second.UncheckedGet<std::string>() : std::string("<missing>");
}

// A cold GPU kernel compile can take far longer than the fixture's default wait.
template <class Predicate>
void WaitLong(Predicate ready, const char *reason)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(300);
    while (!ready()) {
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error(reason);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

// Renders at `size`: the render thread runs until the delegate says it converged.
void RenderAt(Fixture &fixture, unsigned size)
{
    const TfTokenVector tags{HdRenderTagTokens->geometry};
    WaitLong([&] {
        fixture.bridge->Prepare(fixture.camera, fixture.bindings, tags, size, size);
        auto stats = fixture.bridge->GetStats();
        auto pending = stats.find("preparationPending");
        return pending != stats.end() && pending->second.IsHolding<bool>() &&
            !pending->second.UncheckedGet<bool>() &&
            Stat(stats, "displayedGeneration") >= Stat(stats, "preparationGeneration");
    }, "preparation timed out");
    fixture.thread.StartRender();
    WaitLong([&] { return fixture.color.IsConverged() && fixture.bridge->IsConverged(); },
             "the render never finished (a hang)");
    fixture.thread.StopRender();
}

size_t CoveredPixels(Fixture &fixture)
{
    const auto pixels = Read<float>(fixture.color);
    size_t covered = 0;
    for (size_t i = 3; i < pixels.size(); i += 4) covered += pixels[i] > 0.0f;
    return covered;
}

} // namespace

int RunGpuBufferLimitTests()
{
    try {
        if (!VulkanAvailable()) {
            std::cout << "GPU buffer limit checks skipped: no vulkan device\n";
            return 77;
        }
        Fixture fixture;
        auto settings = fixture.bridge->GetSettings();
        settings.device = prism::device::DevicePreference::Vulkan;
        settings.samples = 4;
        fixture.bridge->SetSettings(settings);
        fixture.scene->AddPrims({{SdfPath("/Plane"), HdPrimTypeTokens->mesh, Plane()},
                                 {SdfPath("/Dome"), HdPrimTypeTokens->domeLight, Dome()}});

        // 1. 32 x 32 over a 1000-byte limit: an error, no crash, no hang, no image.
        SetHook("1000");
        RenderAt(fixture, Fixture::Size);
        auto stats = fixture.bridge->GetStats();
        const std::string failure = StringStat(stats, "renderError");
        Require(failure.find("does not fit the GPU") != std::string::npos,
                ("the failure is not reported by the renderError statistic: '" + failure + "'").c_str());
        Require(StringStat(stats, "prismDevice").rfind("vulkan", 0) == 0 ||
                    StringStat(stats, "prismDevice").find("Vulkan") != std::string::npos,
                "the render did not run on the Vulkan device");
        Require(CoveredPixels(fixture) == 0, "a failed render left an image in the colour buffer");

        // 2. The session is usable: 4 x 4 fits the same limit and renders.
        fixture.color.Allocate(GfVec3i(4, 4, 1), HdFormatFloat32Vec4, false);
        fixture.prim.Allocate(GfVec3i(4, 4, 1), HdFormatInt32, false);
        RenderAt(fixture, 4);
        stats = fixture.bridge->GetStats();
        Require(StringStat(stats, "renderError").empty(),
                ("a render at a size that fits still reports an error: " + StringStat(stats, "renderError")).c_str());
        Require(CoveredPixels(fixture) > 0, "the render at a size that fits drew nothing");

        // 3. Back at 32 x 32 with the limit lifted: the same session renders it.
        SetHook(nullptr);
        fixture.color.Allocate(GfVec3i(Fixture::Size, Fixture::Size, 1), HdFormatFloat32Vec4, false);
        fixture.prim.Allocate(GfVec3i(Fixture::Size, Fixture::Size, 1), HdFormatInt32, false);
        RenderAt(fixture, Fixture::Size);
        stats = fixture.bridge->GetStats();
        Require(StringStat(stats, "renderError").empty(), "the render without the limit still reports an error");
        Require(CoveredPixels(fixture) > 0, "the render without the limit drew nothing");
        std::cout << "GPU buffer limit tests passed\n";
        return 0;
    } catch (std::exception const &error) {
        std::cerr << "GPU buffer limit tests failed: " << error.what() << '\n';
        return 1;
    }
}
