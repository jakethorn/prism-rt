// The cache policy's render settings (docs/hydra_settings.md): the full settings list reports the defaults the other front ends have
// (0 for sizes, -1 for ages and grace), a host's value is honoured and
// reaches the runtime, and values authored in a scene's RenderSettings prim
// are ignored.
//
//   cache_settings_test FIXTURES
#include "cache/policy.h"
#include "renderer/render_setting_table.h"
#include "renderer/runtime.h"

#include <pxr/imaging/hd/renderBuffer.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/usd/usd/prim.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usdImaging/usdImagingGL/engine.h>
#include <pxr/usdImaging/usdImagingGL/renderParams.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

int failures = 0;

void Check(bool condition, std::string const &message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void Render(UsdImagingGLEngine &engine, UsdStageRefPtr const &stage)
{
    UsdImagingGLRenderParams params;
    params.enableSceneMaterials = true;
    params.enableSceneLights = true;
    params.showRender = true;
    params.showProxy = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);
    do {
        engine.Render(stage->GetPseudoRoot(), params);
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Render timed out");
        if (!engine.IsConverged()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (!engine.IsConverged());
}

double Number(VtValue const &value)
{
    if (value.IsHolding<float>()) return value.UncheckedGet<float>();
    if (value.IsHolding<double>()) return value.UncheckedGet<double>();
    if (value.IsHolding<int>()) return value.UncheckedGet<int>();
    return std::nan("");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::cerr << "usage: cache_settings_test FIXTURES\n";
        return 2;
    }
    const std::filesystem::path fixtures = argv[1];
    try {
        auto stage = UsdStage::Open((fixtures / "cache_settings_authored.usda").string());
        if (!stage) throw std::runtime_error("Cannot open cache_settings_authored.usda");
        UsdImagingGLEngine::Parameters parameters;
        parameters.gpuEnabled = false;
        parameters.rendererPluginId = TfToken("HdPrismRendererPlugin");
        UsdImagingGLEngine engine(parameters);
        if (engine.GetCurrentRendererId() != parameters.rendererPluginId)
            throw std::runtime_error("PrismRT plugin not loaded");

        // The full settings list a host reads through the engine (the
        // policy's settings are not everyday ones, so the basic descriptor
        // list leaves them out): every setting of the policy, with the shared
        // defaults.
        const VtValue list = engine.GetRendererSetting(TfToken(prism::settings::key::settingDescriptors));
        const std::string json = list.IsHolding<std::string>() ? list.UncheckedGet<std::string>() : std::string();
        Check(!json.empty(), "the engine does not return prism:device:settingDescriptors");
        for (auto const *setting : prism::cache::kPolicySettings) {
            const size_t record = json.find("{\"key\": \"" + std::string(setting->hydra) + "\"");
            const size_t value = record == std::string::npos ? record : json.find("\"default\": ", record);
            Check(value != std::string::npos, std::string(setting->hydra) + ": in the full settings list");
            if (value != std::string::npos) {
                const bool counted = setting == &prism::cache::kSceneMaxAgeSetting ||
                                     setting == &prism::cache::kInstallationMaxAgeSetting ||
                                     setting == &prism::cache::kRecentUseSetting;
                Check(std::strtod(json.c_str() + value + 11, nullptr) == (counted ? -1.0 : 0.0),
                      std::string(setting->hydra) + ": the default is the shared one (0, or -1 for ages and grace)");
            }
            Check(prism::settings::Find(setting->hydra) != nullptr, std::string(setting->hydra) + ": in the table");
        }

        engine.SetCameraPath(SdfPath("/World/Camera"));
        engine.SetRenderViewport(GfVec4d(0, 0, 32, 32));
        engine.SetRendererAovs({HdAovTokens->color});
        engine.SetEnablePresentation(false);

        // The scene authors 3 for every cache setting and 4 samples.
        Render(engine, stage);
        const VtValue samples = engine.GetRendererSetting(TfToken("prism:sampling:samples"));
        Check(samples.IsHolding<int>() && samples.UncheckedGet<int>() == 4, "the scene's sample count applies");
        for (auto const *setting : prism::cache::kPolicySettings)
            Check(Number(engine.GetRendererSetting(TfToken(setting->hydra))) != 3.0,
                  std::string(setting->hydra) + ": the scene's value is ignored");
        const auto before = prism::Runtime::Instance().settings().limits;
        Check(before.diskCacheGiB != 3.0 && before.shaderCacheGiB != 3.0 && before.cacheMaxAgeDays != 3 &&
                  before.cacheMinFreeGiB != 3.0 && before.sessionCacheGiB != 3.0,
              "the scene's values did not reach the runtime");

        // A host's values are honoured.
        engine.SetRendererSetting(TfToken("prism:device:cacheBudgetGB"), VtValue(7.0f));
        engine.SetRendererSetting(TfToken("prism:device:cacheMaxAgeDays"), VtValue(12));
        engine.SetRendererSetting(TfToken("prism:device:cacheRecentUseHours"), VtValue(0));
        Render(engine, stage);
        Check(Number(engine.GetRendererSetting(TfToken("prism:device:cacheBudgetGB"))) == 7.0, "host budget read back");
        Check(Number(engine.GetRendererSetting(TfToken("prism:device:cacheMaxAgeDays"))) == 12.0,
              "host maximum age read back");
        const auto after = prism::Runtime::Instance().settings().limits;
        Check(after.diskCacheGiB == 7.0 && after.cacheMaxAgeDays == 12 && after.cacheRecentUseHours == 0,
              "the host's values reach the runtime");
        // The scene's values stay ignored after the host's.
        Check(Number(engine.GetRendererSetting(TfToken("prism:device:shaderCacheBudgetGB"))) != 3.0,
              "the scene's value stays ignored");
        // An invalid value keeps the previous one.
        engine.SetRendererSetting(TfToken("prism:device:cacheBudgetGB"), VtValue(-2.0f));
        Check(Number(engine.GetRendererSetting(TfToken("prism:device:cacheBudgetGB"))) == 7.0,
              "an invalid value is refused");
        // Markers on unbuffered stderr: if the process ends abnormally, they
        // show whether the engine's teardown or the process exit ended it.
        std::cerr << "checks done" << std::endl;
    } catch (std::exception const &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cerr << "teardown done" << std::endl;
    if (failures == 0) std::puts("cache settings: ok");
    // Redirected stdout is fully buffered and otherwise flushed only on the
    // exit path, after the other DLLs unload.
    std::fflush(stdout);
    return failures == 0 ? 0 : 1;
}
