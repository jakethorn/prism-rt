#pragma once

// The grid of a compute dispatch or a ray tracing launch over a linear range
// of threads. maxComputeWorkGroupCount[0] can be as low as 65535 (the
// minimum the specification allows), which 64-thread groups exceed past
// about 4.19M threads (a 4K image): the groups past one row then go to
// further rows (y), and the kernels rebuild the linear index from the row
// width and skip the indices past the thread count. A range that fits in one
// row is dispatched as before, one-dimensional.

#include "core/internal_export.h"

#include "vulkan_api.h"

#include <cstdint>

namespace prism::device::vulkan {

// The device limits a dispatch is checked against.
struct DispatchLimits {
    uint32_t groupsX = 65535; // maxComputeWorkGroupCount[0], lowered by PRISM_VULKAN_MAX_GROUP_COUNT_X
    uint32_t groupsY = 65535; // maxComputeWorkGroupCount[1]
    uint32_t groupSizeX = 128; // maxComputeWorkGroupSize[0]
    uint32_t groupSizeY = 128; // maxComputeWorkGroupSize[1]
};

// The limits of a device. PRISM_VULKAN_MAX_GROUP_COUNT_X (a positive count)
// lowers groupsX, so tests run the two-dimensional path on any device.
PRISM_INTERNAL_API DispatchLimits DispatchLimitsOf(VkPhysicalDeviceLimits const& limits);
// The value of PRISM_VULKAN_MAX_GROUP_COUNT_X (0: unset or invalid).
PRISM_INTERNAL_API uint32_t ParseMaxGroupCountX(const char* value);

// x by y groups (compute) or invocations (ray tracing); y == 0: the range
// does not fit the device's limits.
struct DispatchGrid {
    uint32_t x = 0;
    uint32_t y = 0;
};

// The groups of a compute dispatch of `groups` groups: one row when they fit,
// else rows of limits.groupsX groups.
PRISM_INTERNAL_API DispatchGrid ComputeGrid(uint32_t groups, DispatchLimits const& limits);
// The invocations of a ray tracing launch of `threads` threads: one row when
// they fit maxComputeWorkGroupCount[0] * maxComputeWorkGroupSize[0], else rows
// of that width; the whole launch within maxRayDispatchInvocationCount.
PRISM_INTERNAL_API DispatchGrid TraceGrid(uint32_t threads, DispatchLimits const& limits,
                                          uint32_t maxInvocations);

} // namespace prism::device::vulkan
