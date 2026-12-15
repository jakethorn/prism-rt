// Edit latency of material value edits in one open Hydra session: the wall time from an edit to the
// converged image, for an edit that keeps the program (a colour) and for edits that change a weight
// between 0, 1 and other values (a new program when 0/1 weights are folded). The compile mode and
// folding come from the environment (PRISM_MDL_COMPILE_MODE, PRISM_MDL_FOLD).
//   argv: <device: vulkan|cpu> [<repeats>]
//   prism_hydra_fold_edit_latency (not a test: prints one line per edit)
#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/rotation.h>
#include <pxr/imaging/hd/renderBuffer.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/usd/sdf/types.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/camera.h>
#include <pxr/usd/usdGeom/metrics.h>
#include <pxr/usd/usdGeom/sphere.h>
#include <pxr/usd/usdGeom/xformable.h>
#include <pxr/usd/usdLux/distantLight.h>
#include <pxr/usd/usdLux/domeLight.h>
#include <pxr/usd/usdLux/lightAPI.h>
#include <pxr/usd/usdShade/material.h>
#include <pxr/usd/usdShade/materialBindingAPI.h>
#include <pxr/usd/usdShade/shader.h>
#include <pxr/usdImaging/usdImagingGL/engine.h>
#include <pxr/usdImaging/usdImagingGL/renderParams.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

constexpr int kWidth = 320, kHeight = 240, kSamples = 16;
const SdfPath kLooks("/World/Looks");

UsdShadeShader Surface(UsdStageRefPtr const& stage, std::string const& material)
{
    return UsdShadeShader(stage->GetPrimAtPath(kLooks.AppendChild(TfToken(material)).AppendChild(TfToken("Surface"))));
}

void DefineMaterial(UsdStageRefPtr const& stage, std::string const& name, GfVec3f const& base, float roughness,
                    float metalness, float coat)
{
    const SdfPath path = kLooks.AppendChild(TfToken(name));
    UsdShadeMaterial material = UsdShadeMaterial::Define(stage, path);
    UsdShadeShader surface = UsdShadeShader::Define(stage, path.AppendChild(TfToken("Surface")));
    surface.CreateIdAttr(VtValue(TfToken("ND_open_pbr_surface_surfaceshader")));
    surface.CreateInput(TfToken("base_color"), SdfValueTypeNames->Color3f).Set(base);
    surface.CreateInput(TfToken("specular_roughness"), SdfValueTypeNames->Float).Set(roughness);
    surface.CreateInput(TfToken("base_metalness"), SdfValueTypeNames->Float).Set(metalness);
    surface.CreateInput(TfToken("coat_weight"), SdfValueTypeNames->Float).Set(coat);
    material.CreateSurfaceOutput(TfToken("mtlx")).ConnectToSource(
        surface.CreateOutput(TfToken("out"), SdfValueTypeNames->Token));
}

void DefineSphere(UsdStageRefPtr const& stage, std::string const& name, double x)
{
    UsdGeomSphere sphere = UsdGeomSphere::Define(stage, SdfPath("/World/Spheres").AppendChild(TfToken(name)));
    sphere.CreateRadiusAttr(VtValue(0.45));
    GfMatrix4d place;
    place.SetTranslate(GfVec3d(x, 0.5, 0));
    UsdGeomXformable(sphere.GetPrim()).AddTransformOp().Set(place);
    UsdShadeMaterialBindingAPI::Apply(sphere.GetPrim()).Bind(
        UsdShadeMaterial(stage->GetPrimAtPath(kLooks.AppendChild(TfToken(name)))));
}

UsdStageRefPtr BuildStage()
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdGeomSetStageUpAxis(stage, UsdGeomTokens->y);
    stage->DefinePrim(SdfPath("/World"), TfToken("Xform"));
    UsdGeomCamera camera = UsdGeomCamera::Define(stage, SdfPath("/World/Camera"));
    GfMatrix4d view;
    view.SetLookAt(GfVec3d(0, 1.6, 6.5), GfVec3d(0, 0.5, 0), GfVec3d(0, 1, 0));
    camera.AddTransformOp().Set(view.GetInverse());
    camera.GetFocalLengthAttr().Set(24.0f);
    camera.GetClippingRangeAttr().Set(GfVec2f(0.1f, 100.0f));
    DefineMaterial(stage, "Clay", GfVec3f(0.7f, 0.45f, 0.3f), 0.5f, 0, 0);
    DefineMaterial(stage, "Lacquer", GfVec3f(0.2f, 0.35f, 0.7f), 0.4f, 0, 1);
    DefineSphere(stage, "Clay", -0.7);
    DefineSphere(stage, "Lacquer", 0.7);
    UsdLuxDomeLight dome = UsdLuxDomeLight::Define(stage, SdfPath("/World/Dome"));
    UsdLuxLightAPI(dome.GetPrim()).CreateIntensityAttr(VtValue(0.6f));
    UsdLuxDistantLight key = UsdLuxDistantLight::Define(stage, SdfPath("/World/Key"));
    UsdLuxLightAPI(key.GetPrim()).CreateIntensityAttr(VtValue(2.0f));
    GfMatrix4d aim;
    aim.SetRotate(GfRotation(GfVec3d(1, 0, 0), -40.0));
    UsdGeomXformable(key.GetPrim()).AddTransformOp().Set(aim);
    return stage;
}

double Render(UsdImagingGLEngine& engine, UsdStageRefPtr const& stage)
{
    UsdImagingGLRenderParams params;
    params.enableSceneMaterials = true;
    params.enableSceneLights = true;
    const auto start = std::chrono::steady_clock::now();
    do {
        engine.Render(stage->GetPseudoRoot(), params);
        if (std::chrono::steady_clock::now() - start > std::chrono::minutes(5))
            throw std::runtime_error("the delegate did not converge within 5 minutes");
        if (!engine.IsConverged()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (!engine.IsConverged());
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: prism_hydra_fold_edit_latency <vulkan|cpu> [<repeats>]\n";
        return 2;
    }
    const std::string device = argv[1];
    const int repeats = argc > 2 ? std::max(1, std::atoi(argv[2])) : 3;
    try {
        UsdStageRefPtr stage = BuildStage();
        UsdImagingGLEngine::Parameters parameters;
        parameters.gpuEnabled = false;
        parameters.rendererPluginId = TfToken("HdPrismRendererPlugin");
        UsdImagingGLEngine engine(parameters);
        if (engine.GetCurrentRendererId() != parameters.rendererPluginId)
            throw std::runtime_error("PrismRT plugin not loaded");
        engine.SetCameraPath(SdfPath("/World/Camera"));
        engine.SetRenderViewport(GfVec4d(0, 0, kWidth, kHeight));
        auto set = [&](const char* name, VtValue value) { engine.SetRendererSetting(TfToken(name), value); };
        set("prism:device:type", VtValue(TfToken(device)));
        set("prism:sampling:samples", VtValue(kSamples));
        set("prism:sampling:seed", VtValue(1));
        set("prism:sampling:adaptiveThreshold", VtValue(0.0f));
        engine.SetEnablePresentation(false);
        engine.SetRendererAovs({HdAovTokens->color});
        std::printf("initial %.3f s\n", Render(engine, stage));
        std::printf("unchanged %.3f s\n", Render(engine, stage));
        auto in = [&](const char* material, const char* input) {
            return Surface(stage, material).GetInput(TfToken(input)).GetAttr();
        };
        for (int r = 0; r < repeats; ++r) {
            const float t = 0.1f * float(r + 1);
            in("Clay", "base_color").Set(GfVec3f(0.7f - t, 0.45f, 0.3f + t));
            std::printf("r%d colour %.3f s\n", r, Render(engine, stage));
            in("Clay", "specular_roughness").Set(0.5f - 0.1f * t);
            std::printf("r%d roughness(non 0/1) %.3f s\n", r, Render(engine, stage));
            in("Clay", "coat_weight").Set(1.0f);
            std::printf("r%d coat 0->1 %.3f s\n", r, Render(engine, stage));
            in("Clay", "coat_weight").Set(0.5f);
            std::printf("r%d coat 1->0.5 %.3f s\n", r, Render(engine, stage));
            in("Clay", "coat_weight").Set(0.25f);
            std::printf("r%d coat 0.5->0.25 %.3f s\n", r, Render(engine, stage));
            in("Clay", "coat_weight").Set(0.0f);
            std::printf("r%d coat 0.25->0 %.3f s\n", r, Render(engine, stage));
        }
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
