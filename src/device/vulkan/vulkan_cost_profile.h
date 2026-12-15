#pragma once

// The GPU cost profile of the Vulkan device (PRISM_GPU_COST_PROFILE): an
// opt-in variant of the kernel or raygen shader that times the stages of
// each sample with the shader clock (VK_KHR_shader_clock) and counts the
// path's events per pixel (shaders/gpu/vulkan/cost_profile.hlsl), written
// after an image render as a multi-channel EXR with a summary line in the
// log. A diagnostic: the profiled kernel is slower, and its shares are
// estimates.

#include "core/internal_export.h"

#include <cstdint>
#include <string>

namespace prism::device::vulkan {

// The profile's EXR path: PRISM_GPU_COST_PROFILE=1 writes
// prism_cost_profile.exr in the working directory, another value (not 0)
// names the file. Empty: no profile. Read once.
PRISM_INTERNAL_API std::string const& CostProfilePath();

// Whether the Vulkan kernels and raygen shaders are assembled with the
// profile: it is asked for and the device has the device-scope shader clock
// (SetCostProfileSupported, at device creation). Other kernels and the
// material callables never contain it.
PRISM_INTERNAL_API bool CostProfileActive();
void SetCostProfileSupported(bool supported);

// Writes the profile of a width x height image from the kernel's per-pixel
// sums (kCostEntries words per pixel, shaders/shared/cost_profile.h) to
// `path`; returns the summary line (stage shares, counts per sample), or
// an empty string with `error` set.
PRISM_INTERNAL_API std::string WriteCostProfile(std::string const& path, unsigned width, unsigned height,
                                                uint32_t const* sums, std::string* error);

} // namespace prism::device::vulkan
