// The matched-boundary kernel feature (kernel_features.h) follows the
// materials: a scattering medium behind an index-matched boundary (IOR 1)
// compiles it in with medium guiding, one behind a refracting boundary
// (Material::mayMatchIndex false) leaves it out, as do both without GPU
// medium guiding (PRISM_GPU_MEDIUM_GUIDING=0) when no delta light needs it.
// Both material layouts (one link unit, programs alone) agree. No GPU device
// is opened.
//   prism_matched_boundary_kernel_feature_test <matched medium> <refracting medium> (USD files)
#include "device/gpu/gpu_scene.h"
#include "device/gpu/kernel_features.h"
#include "device/gpu/program_set_code.h"
#include "material/builtin_materials.h"
#include "material/program/gpu_program_code.h"
#include "../scene_api_test_util.h"
#include "scene/scene_manager.h"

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

int main(int argc, char** argv)
{
    using namespace prism::device::gpu;
    if (argc < 3) {
        std::cerr << "usage: prism_matched_boundary_kernel_feature_test <matched medium> <refracting medium>\n";
        return 2;
    }
    const bool guiding = GpuMediumGuidingEnabled();
    const prism::Renderer renderer(prism::test::TestRendererOptions());
    for (const bool matched : {true, false}) {
        const std::string path = argv[matched ? 1 : 2];
        prism::Scene api = renderer.createScene();
        SceneManager& scene = prism::test::LoadUsd(api, path);
        const GpuSceneData data = BuildGpuScene(scene);
        check(!data.mdlMaterials.empty(), path + ": the scene has MDL materials");
        bool mayMatch = false;
        for (auto const* material : data.mdlMaterials)
            mayMatch = mayMatch || (material && material->hasMedium() && material->mayMatchIndex());
        check(mayMatch == matched, path + ": a material's boundary may be index-matched");
        const MdlShaderCode linked = GenerateMdlShaderCode(data.mdlMaterials);
        const MdlShaderCode alone = GenerateProgramShaderCode(data.mdlMaterials);
        for (MdlShaderCode const* code : {&linked, &alone}) {
            const std::string what = path + (code == &linked ? " (link unit)" : " (programs)");
            check(code->success && code->mediumScattering, what + ": a scattering medium");
            GpuSceneData applied = data;
            ApplyMdlShaderCode(applied, *code);
            const bool present = (SceneKernelFeatures(applied, *code, false) & kFeatureMatchedBoundary) != 0u;
            check(present == (matched && guiding), what + ": the matched-boundary feature");
        }
    }
    if (failures) return 1;
    std::cout << "matched-boundary kernel feature: ok (GPU medium guiding " << (guiding ? "on" : "off") << ")\n";
    return 0;
}
