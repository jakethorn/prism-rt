// Kernel features (src/device/gpu/kernel_features.h) follow incremental
// Hydra edits on a GPU device (argv[1]: vulkan, the default, or metal): a scene without analytic lights or
// spheres renders with a kernel that has neither; an edit that adds a sphere
// light, then one that turns a mesh into a sphere, must rebuild the kernel
// with that feature, and an edit that removes the light compiles it out
// again. After every edit the delegate's incrementally updated image equals,
// bit for bit, a fresh engine's image of the same stage (a kernel left
// without the feature would miss the light or the sphere), and the device
// reports the features it compiled out (PRISM_GPU_VERBOSE).
//   prism_hydra_kernel_features_vulkan, prism_hydra_kernel_features_metal
#include <pxr/base/gf/matrix4d.h>
#include <pxr/imaging/hd/renderBuffer.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/usd/sdf/types.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/camera.h>
#include <pxr/usd/usdGeom/mesh.h>
#include <pxr/usd/usdGeom/metrics.h>
#include <pxr/usd/usdGeom/sphere.h>
#include <pxr/usd/usdGeom/xformable.h>
#include <pxr/usd/usdLux/domeLight.h>
#include <pxr/usd/usdLux/lightAPI.h>
#include <pxr/usd/usdLux/sphereLight.h>
#include <pxr/usd/usdShade/material.h>
#include <pxr/usd/usdShade/materialBindingAPI.h>
#include <pxr/usd/usdShade/shader.h>
#include <pxr/usdImaging/usdImagingGL/engine.h>
#include <pxr/usdImaging/usdImagingGL/renderParams.h>

#include "cerr_capture.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

constexpr int kWidth = 64, kHeight = 48, kSamples = 8, kSeed = 7;

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

const SdfPath kShapePath("/World/Shape");
const SdfPath kLightPath("/World/Light");
const SdfPath kMaterialPath("/World/Looks/Clay");

void DefineShape(UsdStageRefPtr const& stage, bool sphere)
{
    if (stage->GetPrimAtPath(kShapePath)) stage->RemovePrim(kShapePath);
    UsdPrim prim;
    GfMatrix4d place;
    if (sphere) {
        UsdGeomSphere shape = UsdGeomSphere::Define(stage, kShapePath);
        shape.CreateRadiusAttr(VtValue(0.6));
        prim = shape.GetPrim();
        place.SetTranslate(GfVec3d(0, 0.6, 0));
    } else {
        UsdGeomMesh mesh = UsdGeomMesh::Define(stage, kShapePath);
        const VtVec3fArray points{{-0.5f, 0, -0.5f}, {0.5f, 0, -0.5f}, {0.5f, 0, 0.5f}, {-0.5f, 0, 0.5f},
                                  {-0.5f, 1, -0.5f}, {0.5f, 1, -0.5f}, {0.5f, 1, 0.5f}, {-0.5f, 1, 0.5f}};
        const VtIntArray indices{0, 1, 2, 3, 4, 7, 6, 5, 3, 2, 6, 7, 0, 4, 5, 1, 1, 5, 6, 2, 0, 3, 7, 4};
        mesh.CreatePointsAttr(VtValue(points));
        mesh.CreateFaceVertexCountsAttr(VtValue(VtIntArray(6, 4)));
        mesh.CreateFaceVertexIndicesAttr(VtValue(indices));
        mesh.CreateSubdivisionSchemeAttr(VtValue(UsdGeomTokens->none));
        prim = mesh.GetPrim();
        place.SetIdentity();
    }
    UsdGeomXformable(prim).AddTransformOp().Set(place);
    UsdShadeMaterialBindingAPI::Apply(prim).Bind(UsdShadeMaterial(stage->GetPrimAtPath(kMaterialPath)));
}

void SetLight(UsdStageRefPtr const& stage, bool on)
{
    if (!on) {
        stage->RemovePrim(kLightPath);
        return;
    }
    UsdLuxSphereLight light = UsdLuxSphereLight::Define(stage, kLightPath);
    light.CreateRadiusAttr(VtValue(0.4f));
    UsdLuxLightAPI(light.GetPrim()).CreateIntensityAttr(VtValue(60.0f));
    GfMatrix4d place;
    place.SetTranslate(GfVec3d(1.5, 3.0, 1.0));
    UsdGeomXformable(light.GetPrim()).AddTransformOp().Set(place);
}

UsdStageRefPtr BuildStage()
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdGeomSetStageUpAxis(stage, UsdGeomTokens->y);
    stage->DefinePrim(SdfPath("/World"), TfToken("Xform"));
    UsdGeomCamera camera = UsdGeomCamera::Define(stage, SdfPath("/World/Camera"));
    GfMatrix4d view;
    view.SetLookAt(GfVec3d(0, 2.5, 5.0), GfVec3d(0, 0.5, 0), GfVec3d(0, 1, 0));
    camera.AddTransformOp().Set(view.GetInverse());
    camera.GetFocalLengthAttr().Set(24.0f);
    camera.GetClippingRangeAttr().Set(GfVec2f(0.1f, 100.0f));
    UsdShadeMaterial material = UsdShadeMaterial::Define(stage, kMaterialPath);
    UsdShadeShader shader = UsdShadeShader::Define(stage, kMaterialPath.AppendChild(TfToken("Surface")));
    shader.CreateIdAttr(VtValue(TfToken("UsdPreviewSurface")));
    shader.CreateInput(TfToken("diffuseColor"), SdfValueTypeNames->Color3f).Set(GfVec3f(0.7f, 0.45f, 0.3f));
    shader.CreateInput(TfToken("roughness"), SdfValueTypeNames->Float).Set(0.5f);
    material.CreateSurfaceOutput().ConnectToSource(shader.CreateOutput(TfToken("surface"), SdfValueTypeNames->Token));
    UsdGeomMesh ground = UsdGeomMesh::Define(stage, SdfPath("/World/Ground"));
    ground.CreatePointsAttr(VtValue(VtVec3fArray{{-4, 0, -4}, {4, 0, -4}, {4, 0, 4}, {-4, 0, 4}}));
    ground.CreateFaceVertexCountsAttr(VtValue(VtIntArray{4}));
    ground.CreateFaceVertexIndicesAttr(VtValue(VtIntArray{0, 3, 2, 1}));
    ground.CreateSubdivisionSchemeAttr(VtValue(UsdGeomTokens->none));
    UsdShadeMaterialBindingAPI::Apply(ground.GetPrim()).Bind(material);
    UsdLuxDomeLight dome = UsdLuxDomeLight::Define(stage, SdfPath("/World/Dome"));
    UsdLuxLightAPI(dome.GetPrim()).CreateIntensityAttr(VtValue(0.3f));
    DefineShape(stage, false);
    return stage;
}

std::string gDevice = "vulkan";

std::unique_ptr<UsdImagingGLEngine> MakeEngine()
{
    UsdImagingGLEngine::Parameters parameters;
    parameters.gpuEnabled = false;
    parameters.rendererPluginId = TfToken("HdPrismRendererPlugin");
    auto engine = std::make_unique<UsdImagingGLEngine>(parameters);
    if (engine->GetCurrentRendererId() != parameters.rendererPluginId)
        throw std::runtime_error("PrismRT plugin not loaded; check PXR_PLUGINPATH_NAME and DLL paths");
    engine->SetCameraPath(SdfPath("/World/Camera"));
    engine->SetRenderViewport(GfVec4d(0, 0, kWidth, kHeight));
    auto set = [&](const char* name, VtValue value) { engine->SetRendererSetting(TfToken(name), value); };
    set("prism:device:type", VtValue(TfToken(gDevice)));
    set("prism:sampling:samples", VtValue(kSamples));
    set("prism:paths:maxDepth", VtValue(6));
    set("prism:sampling:seed", VtValue(kSeed));
    set("prism:sampling:adaptiveThreshold", VtValue(0.0f));
    set("prism:sampling:sampleClamp", VtValue(0.0f));
    set("prism:sampling:indirectClamp", VtValue(0.0f));
    // The CPU preview renders while the GPU prepares, so an image compared with a fresh engine's would
    // be a CPU or a GPU image depending on timing.
    set("prism:device:gpuPreparationPreview", VtValue(false));
    engine->SetEnablePresentation(false);
    engine->SetRendererAovs({HdAovTokens->color});
    return engine;
}

// A preview-rendered image is a CPU image: it cannot be compared with a fresh engine's beyond noise.
void RequireNoPreview(UsdImagingGLEngine& engine)
{
    const VtDictionary stats = engine.GetRenderStats();
    for (const char* name : {"gpuPreviewHandovers", "gpuPreviewPasses"}) {
        const auto found = stats.find(name);
        if (found != stats.end() && found->second.IsHolding<int64_t>() && found->second.UncheckedGet<int64_t>() > 0)
            throw std::runtime_error("the CPU preparation preview rendered; the image is not comparable with a fresh engine's");
    }
}

// The colour (RGBA) once converged; `log` receives what the device wrote to
// std::cerr meanwhile.
std::vector<float> Render(UsdImagingGLEngine& engine, UsdStageRefPtr const& stage, std::string* log = nullptr)
{
    std::optional<prism_test::ScopedCerrCapture> captured;
    if (log) captured.emplace();
    UsdImagingGLRenderParams params;
    params.enableSceneMaterials = true;
    params.enableSceneLights = true;
    const auto start = std::chrono::steady_clock::now();
    do {
        engine.Render(stage->GetPseudoRoot(), params);
        if (std::chrono::steady_clock::now() - start > std::chrono::minutes(5))
            throw std::runtime_error("the delegate did not converge within 5 minutes");
        if (!engine.IsConverged()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (!engine.IsConverged());
    HdRenderBuffer* buffer = engine.GetAovRenderBuffer(HdAovTokens->color);
    if (!buffer || buffer->GetFormat() != HdFormatFloat32Vec4 || buffer->GetWidth() != unsigned(kWidth) ||
        buffer->GetHeight() != unsigned(kHeight))
        throw std::runtime_error("missing or invalid colour AOV");
    buffer->Resolve();
    auto const* data = static_cast<float const*>(buffer->Map());
    std::vector<float> rgba(data, data + size_t(kWidth) * kHeight * 4);
    buffer->Unmap();
    RequireNoPreview(engine);
    if (log) *log = captured->End();
    return rgba;
}

size_t Differing(std::vector<float> const& a, std::vector<float> const& b)
{
    if (a.size() != b.size()) return std::max(a.size(), b.size());
    size_t count = 0;
    for (size_t i = 0; i < a.size(); ++i) count += std::memcmp(&a[i], &b[i], sizeof(float)) != 0;
    return count;
}

double Mean(std::vector<float> const& rgba)
{
    double sum = 0;
    for (size_t i = 0; i < rgba.size(); i += 4) sum += rgba[i] + rgba[i + 1] + rgba[i + 2];
    return sum / double(std::max<size_t>(rgba.size() / 4 * 3, 1));
}

// The features the last "kernel features" line of `log` names as compiled
// out, or "?" without one.
std::string AbsentFeatures(std::string const& log)
{
    constexpr std::string_view tag = "kernel features: without ";
    const size_t at = log.rfind(tag);
    if (at == std::string::npos) return "?";
    const size_t start = at + tag.size();
    return log.substr(start, log.find_first_of("\r\n", start) - start);
}

bool Names(std::string const& list, std::string const& feature)
{
    std::string padded = "," + list + ",";
    return padded.find("," + feature + ",") != std::string::npos;
}

} // namespace

int main(int argc, char** argv)
{
    // Before any engine starts a thread that writes to std::cerr.
    prism_test::CerrCapture::Instance();
    if (argc > 1) gDevice = argv[1];
    try {
        UsdStageRefPtr stage = BuildStage();
        auto engine = MakeEngine();
        struct Step {
            const char* what;
            bool light, sphere;
        };
        const Step steps[] = {{"initial: no analytic light, no sphere", false, false},
                              {"add a sphere light", true, false},
                              {"turn the mesh into a sphere", true, true},
                              {"remove the sphere light", false, true}};
        double previousMean = 0;
        for (size_t s = 0; s < std::size(steps); ++s) {
            Step const& step = steps[s];
            if (s > 0) {
                if (step.light != steps[s - 1].light) SetLight(stage, step.light);
                if (step.sphere != steps[s - 1].sphere) DefineShape(stage, step.sphere);
            }
            std::string log;
            const std::vector<float> image = Render(*engine, stage, &log);
            std::vector<float> fresh;
            {
                auto engineFresh = MakeEngine();
                fresh = Render(*engineFresh, stage);
            }
            const std::string absent = AbsentFeatures(log);
            const double mean = Mean(image);
            std::cout << "step " << s << " (" << step.what << "): compiled out " << absent << ", "
                      << Differing(image, fresh) << " values differ from a fresh engine, mean " << mean << std::endl;
            const std::string name = "step " + std::to_string(s) + " (" + step.what + ")";
            check(absent != "?", name + ": the " + gDevice + " device rebuilt no kernel (no such device, or features not followed)");
            check(Names(absent, "analytic_lights") == !step.light,
                  name + ": analytic lights compiled " + (step.light ? "out" : "in"));
            check(Names(absent, "spheres") == !step.sphere, name + ": spheres compiled " + (step.sphere ? "out" : "in"));
            check(Differing(image, fresh) == 0, name + ": the updated image differs from a fresh engine's");
            check(mean > 1e-3, name + ": black image");
            if (s == 1) check(mean > previousMean * 1.2, name + ": the light added no light");
            previousMean = mean;
        }
    } catch (std::exception const& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Kernel feature edit checks passed\n";
    return 0;
}
