// A converged render never shows an earlier render's pixels. A render that
// fails (PRISM_TEST_RENDER_FAILURE), has no scene or has an output of zero size
// converges with every bound AOV at its empty value; the denoised AOV of a
// new accumulation never holds the previous one's denoise. CPU device.
#include "integration_fixture.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using namespace pxr;
using namespace prism::hydra;
using namespace prism::hydra::test;

void SetFailure(const char *value)
{
#ifdef _WIN32
    _putenv_s("PRISM_TEST_RENDER_FAILURE", value ? value : "");
#else
    if (value) setenv("PRISM_TEST_RENDER_FAILURE", value, 1);
    else unsetenv("PRISM_TEST_RENDER_FAILURE");
#endif
}

std::string StringStat(VtDictionary const &stats, const char *name)
{
    auto it = stats.find(name);
    return it != stats.end() && it->second.IsHolding<std::string>()
        ? it->second.UncheckedGet<std::string>() : std::string("<missing>");
}

struct Outputs {
    Fixture &fixture;
    PrismRenderBuffer denoised{SdfPath("/denoised"), &fixture.thread};
    PrismRenderBuffer depth{SdfPath("/depth"), &fixture.thread};
    explicit Outputs(Fixture &f) : fixture(f)
    {
        denoised.Allocate(GfVec3i(Fixture::Size, Fixture::Size, 1), HdFormatFloat32Vec4, false);
        depth.Allocate(GfVec3i(Fixture::Size, Fixture::Size, 1), HdFormatFloat32, false);
        HdRenderPassAovBinding denoisedBinding, depthBinding;
        denoisedBinding.aovName = TfToken("denoised"); denoisedBinding.renderBuffer = &denoised;
        denoisedBinding.clearValue = VtValue(GfVec4f(0, 0, 0, 1));
        depthBinding.aovName = HdAovTokens->depth; depthBinding.renderBuffer = &depth;
        depthBinding.clearValue = VtValue(1.0f);
        fixture.bindings.push_back(denoisedBinding);
        fixture.bindings.push_back(depthBinding);
    }
};

bool Prepare(Fixture &fixture, unsigned size)
{
    const TfTokenVector tags{HdRenderTagTokens->geometry};
    bool started = false;
    Wait([&] {
        started |= fixture.bridge->Prepare(fixture.camera, fixture.bindings, tags, size, size);
        auto stats = fixture.bridge->GetStats();
        auto pending = stats.find("preparationPending");
        return pending != stats.end() && pending->second.IsHolding<bool>() &&
            !pending->second.UncheckedGet<bool>() &&
            Stat(stats, "displayedGeneration") >= Stat(stats, "preparationGeneration");
    }, "preparation timed out");
    return started;
}

// Renders at `size` until the delegate and the colour report convergence.
void RenderAt(Fixture &fixture, unsigned size)
{
    Prepare(fixture, size);
    fixture.thread.StartRender();
    Wait([&] { return fixture.color.IsConverged() && fixture.bridge->IsConverged(); },
         "the render never converged");
    fixture.thread.StopRender();
}

void MoveCamera(Fixture &fixture, double z)
{
    fixture.camera.worldToView.SetTranslate(GfVec3d(0, 0, z));
}

bool AllFloats(PrismRenderBuffer const &buffer, float value)
{
    const auto pixels = Read<float>(buffer);
    return !pixels.empty() && std::all_of(pixels.begin(), pixels.end(), [&](float v) { return v == value; });
}

// Every bound AOV holds its empty value.
void RequireEmpty(Fixture &fixture, Outputs &outputs, const char *when)
{
    const std::string prefix = std::string(when) + ": ";
    Require(fixture.bridge->IsConverged(), (prefix + "not converged").c_str());
    Require(AllFloats(fixture.color, 0.0f), (prefix + "the colour still holds an image").c_str());
    Require(AllFloats(outputs.denoised, 0.0f), (prefix + "the denoised AOV still holds an image").c_str());
    Require(AllFloats(outputs.depth, 1.0f), (prefix + "the depth is not at the far value").c_str());
    const auto ids = Read<int>(fixture.prim);
    Require(!ids.empty() && std::all_of(ids.begin(), ids.end(), [](int id) { return id == -1; }),
            (prefix + "the prim ids still hold an image").c_str());
}

// The plane covers the middle of the image in every AOV.
void RequireRendered(Fixture &fixture, Outputs &outputs, const char *when)
{
    const std::string prefix = std::string(when) + ": ";
    const auto color = Read<float>(fixture.color);
    const auto denoised = Read<float>(outputs.denoised);
    const auto depth = Read<float>(outputs.depth);
    const auto ids = Read<int>(fixture.prim);
    const size_t centre = (Fixture::Size / 2) * Fixture::Size + Fixture::Size / 2;
    Require(color.size() > centre * 4 + 3 && color[centre * 4 + 3] > 0.5f && color[centre * 4] > 0.0f,
            (prefix + "the colour has no image").c_str());
    Require(denoised.size() > centre * 4 + 3 && denoised[centre * 4] > 0.0f,
            (prefix + "the denoised AOV has no image").c_str());
    Require(depth.size() > centre && depth[centre] < 1.0f, (prefix + "the depth has no image").c_str());
    Require(ids.size() > centre && ids[centre] >= 0, (prefix + "the prim ids have no image").c_str());
    Require(StringStat(fixture.bridge->GetStats(), "renderError").empty(),
            (prefix + "a successful render reports an error").c_str());
}

} // namespace

int RunStaleBufferTests()
{
    try {
        Fixture fixture;
        Outputs outputs(fixture);
        auto settings = fixture.bridge->GetSettings();
        settings.device = prism::device::DevicePreference::Cpu;
        settings.samples = 4;
        fixture.bridge->SetSettings(settings);
        fixture.scene->AddPrims({{SdfPath("/Plane"), HdPrimTypeTokens->mesh, Plane()},
                                 {SdfPath("/Dome"), HdPrimTypeTokens->domeLight, Dome()}});
        SetFailure(nullptr);
        RenderAt(fixture, Fixture::Size);
        RequireRendered(fixture, outputs, "first render");

        // 1. A run that fails before it publishes anything.
        SetFailure("0");
        MoveCamera(fixture, -3.1);
        RenderAt(fixture, Fixture::Size);
        Require(!StringStat(fixture.bridge->GetStats(), "renderError").empty(),
                "the forced failure is not reported by renderError");
        RequireEmpty(fixture, outputs, "failure before the first pass");
        // The host's next frames do not run the failing render again.
        Require(!Prepare(fixture, Fixture::Size), "an unchanged view after a failure started another render");

        // 2. A run that fails after it published the preview and a pass.
        SetFailure(nullptr);
        MoveCamera(fixture, -3.0);
        RenderAt(fixture, Fixture::Size);
        RequireRendered(fixture, outputs, "render after a failure");
        SetFailure("2");
        MoveCamera(fixture, -3.1);
        RenderAt(fixture, Fixture::Size);
        Require(!StringStat(fixture.bridge->GetStats(), "renderError").empty(),
                "the forced failure mid-render is not reported by renderError");
        RequireEmpty(fixture, outputs, "failure after two publications");

        // 3. The next run renders every AOV again and clears the error.
        SetFailure(nullptr);
        const int64_t denoises = Stat(fixture.bridge->GetStats(), "denoises");
        MoveCamera(fixture, -3.0);
        RenderAt(fixture, Fixture::Size);
        RequireRendered(fixture, outputs, "render after a failure mid-render");
        Require(Stat(fixture.bridge->GetStats(), "denoises") > denoises,
                "the converged render did not publish a denoise");

        // 4. An output of zero size.
        RenderAt(fixture, 0);
        RequireEmpty(fixture, outputs, "zero-size output");
        RenderAt(fixture, Fixture::Size);
        RequireRendered(fixture, outputs, "render after a zero-size output");

        // 5. An empty scene: the geometric AOVs hold the same empty values,
        // and the colours only the delegate's default dome, with no trace of
        // the plane.
        fixture.scene->RemovePrims({SdfPath("/Plane"), SdfPath("/Dome")});
        fixture.bridge->MarkSceneDirty();
        RenderAt(fixture, Fixture::Size);
        {
            const auto depth = Read<float>(outputs.depth);
            const auto stats = fixture.bridge->GetStats();
            const size_t centre = (Fixture::Size / 2) * Fixture::Size + Fixture::Size / 2;
            Require(AllFloats(outputs.depth, 1.0f),
                    ("the empty scene's depth is not at the far value: corner " + std::to_string(depth[0]) +
                     " centre " + std::to_string(depth[centre]) + " prims " +
                     std::to_string(Stat(stats, "primCount")) + " id " +
                     std::to_string(Read<int>(fixture.prim)[centre]) + " snapshotError '" +
                     StringStat(stats, "snapshotError") + "' generations " +
                     std::to_string(Stat(stats, "displayedGeneration")) + "/" +
                     std::to_string(Stat(stats, "preparationGeneration")) + " samples " +
                     std::to_string(Stat(stats, "completedSamples")) + " builds " +
                     std::to_string(Stat(stats, "snapshotBuilds"))).c_str());
        }
        const auto ids = Read<int>(fixture.prim);
        Require(std::all_of(ids.begin(), ids.end(), [](int id) { return id == -1; }),
                "the empty scene has prim ids");
        for (PrismRenderBuffer const *buffer : {&fixture.color, &outputs.denoised}) {
            const auto pixels = Read<float>(*buffer);
            bool uniform = pixels.size() >= 4;
            for (size_t i = 4; uniform && i < pixels.size(); ++i)
                uniform = std::abs(pixels[i] - pixels[i % 4]) < 1e-3f;
            Require(uniform, "the empty scene's colour or denoised AOV still shows the plane");
        }
        fixture.scene->AddPrims({{SdfPath("/Plane"), HdPrimTypeTokens->mesh, Plane()},
                                 {SdfPath("/Dome"), HdPrimTypeTokens->domeLight, Dome()}});
        fixture.bridge->MarkSceneDirty();
        RenderAt(fixture, Fixture::Size);
        RequireRendered(fixture, outputs, "render after the empty scene");

        // 6. A new accumulation without a preview (an offline render) never
        // shows the previous denoise before its own first one.
        settings.samples = 1000;
        settings.denoiseInterval = 1000;
        settings.textureStreamingPrepass = true;
        fixture.bridge->SetSettings(settings);
        MoveCamera(fixture, -3.1);
        Prepare(fixture, Fixture::Size);
        fixture.thread.StartRender();
        Wait([&] { return Stat(fixture.bridge->GetStats(), "completedSamples") >= 2; },
             "the long render did not start");
        fixture.thread.StopRender();
        Require(!fixture.bridge->IsConverged(), "the long render converged");
        Require(AllFloats(outputs.denoised, 0.0f),
                "the denoised AOV of a new accumulation holds the previous render's denoise");

        SetFailure(nullptr);
        std::cout << "Stale buffer tests passed\n";
        return 0;
    } catch (std::exception const &error) {
        SetFailure(nullptr);
        std::cerr << "Stale buffer tests failed: " << error.what() << '\n';
        return 1;
    }
}
