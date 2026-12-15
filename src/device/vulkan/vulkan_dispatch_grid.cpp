#include "vulkan_dispatch_grid.h"

#include <algorithm>
#include <cstdlib>

namespace prism::device::vulkan {

uint32_t ParseMaxGroupCountX(const char* value)
{
    if (!value || !*value) return 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(value, &end, 10);
    if (*end != '\0' || parsed == 0 || parsed > 0xffffffffull) return 0;
    return uint32_t(parsed);
}

DispatchLimits DispatchLimitsOf(VkPhysicalDeviceLimits const& limits)
{
    static const uint32_t overrideX = ParseMaxGroupCountX(std::getenv("PRISM_VULKAN_MAX_GROUP_COUNT_X"));
    DispatchLimits result;
    result.groupsX = std::max(limits.maxComputeWorkGroupCount[0], 1u);
    if (overrideX) result.groupsX = std::min(result.groupsX, overrideX);
    result.groupsY = std::max(limits.maxComputeWorkGroupCount[1], 1u);
    result.groupSizeX = std::max(limits.maxComputeWorkGroupSize[0], 1u);
    result.groupSizeY = std::max(limits.maxComputeWorkGroupSize[1], 1u);
    return result;
}

DispatchGrid ComputeGrid(uint32_t groups, DispatchLimits const& limits)
{
    if (groups <= limits.groupsX) return {groups, 1u};
    const uint32_t rows = (groups + limits.groupsX - 1u) / limits.groupsX;
    if (rows > limits.groupsY) return {};
    return {limits.groupsX, rows};
}

DispatchGrid TraceGrid(uint32_t threads, DispatchLimits const& limits, uint32_t maxInvocations)
{
    if (maxInvocations && threads > maxInvocations) return {};
    const uint64_t maxWidth = uint64_t(limits.groupsX) * limits.groupSizeX;
    if (threads <= maxWidth) return {threads, 1u};
    const uint32_t width = uint32_t(maxWidth);
    const uint64_t rows = (uint64_t(threads) + width - 1u) / width;
    if (rows >uint64_t(limits.groupsY) * limits.groupSizeY) return {};
    if (maxInvocations && uint64_t(width) * rows > maxInvocations) return {};
    return {width, uint32_t(rows)};
}

} // namespace prism::device::vulkan
