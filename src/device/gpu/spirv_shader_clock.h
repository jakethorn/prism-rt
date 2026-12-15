#pragma once

// The shader clock of the GPU cost profile (shaders/gpu/vulkan/cost_profile.hlsl)
// in SPIR-V. The SDK's DXC 1.8 leaves modules that declare
// SPV_KHR_shader_clock unlegalized (a ray query's acceleration structure
// stays in a function variable, which Vulkan forbids), so the kernel reads a
// placeholder instead: an atomic add of PRISM_COST_CLOCK_TOKEN to the
// profile buffer. After DXC, each such add becomes OpReadClockKHR at
// device scope (its low word), and the module declares the capability and
// the extension.

#include "core/internal_export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace prism::device::gpu {

// Rewrites the placeholders of `spirv` (a module of 32-bit words, as bytes).
// True when the module has none (left unchanged) or all were rewritten;
// false, with the reason, when the module is malformed.
PRISM_INTERNAL_API bool PatchShaderClock(std::vector<char>& spirv, std::string* error);

} // namespace prism::device::gpu
