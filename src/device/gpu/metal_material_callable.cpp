#include "metal_material_callable.h"

#include "hlsl_fp32_rewrite.h"
#include "kernel_features.h"
#include "shader_sources.h"
#include "material/program/gpu_program_code.h"
#include "material/program/texcoord_sets.h"

#include <algorithm>
#include <format>

namespace prism::device::gpu {

bool MetalMaterialCallableSource(prism::material::MdlProgramCode const& program, uint32_t features,
                                 std::string* source, std::string* error)
{
    std::string fp32;
    if (!RewriteHlslToFp32(program.code, &fp32, error)) return false;
    std::string body;
    if (!AssembleShader("gpu/metal/material_callable.hlsl", {"gpu/metal"}, fp32, &body, error)) return false;
    const std::string fusedLights = (features & kFeatureFusedLights) != 0u ? "#define PRISM_FUSED_LIGHTS 1\n" : "";
    // Without the reference filter, the hardware sampler's lookups are the
    // code they were before that filter existed (shaders/gpu/accessors.hlsl).
    const std::string referenceTextures =
        (features & kFeatureReferenceTextures) != 0u ? "" : "#define PRISM_FEATURE_REFERENCE_TEXTURES 0\n";
    *source = "#define PRISM_MDL_PROGRAM_TABLES 1\n#define PRISM_MATERIAL_CALL_WHOLE 1\n" + fusedLights +
              referenceTextures +
              std::format("#define PRISM_FEATURE_TEXTURE_SPACES {}\n",
                          std::clamp<uint32_t>(program.textureSpaces, 1u,
                                               uint32_t(prism::material::kMaxTextureSpaces))) +
              body;
    return true;
}

} // namespace prism::device::gpu
