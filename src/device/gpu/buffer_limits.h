#pragma once

// Size limits of the per-image GPU buffers (rng, accumulation, output, pixel
// list). Pure arithmetic, so the checks can be tested without a device.

#include <cstdint>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>

namespace prism::device::gpu {

// A buffer an image needs and its size in bytes.
struct BufferNeed {
    const char* name;
    uint64_t bytes;
};

// The largest buffer the device binds or allocates: `deviceLimit` (0 = no
// limit known), lowered by PRISM_GPU_MAX_BUFFER_BYTES when that is set (a
// test hook: it lets a small image hit the error without a huge allocation).
inline uint64_t EffectiveBufferLimit(uint64_t deviceLimit)
{
    uint64_t limit = deviceLimit ? deviceLimit : UINT64_MAX;
    const char* hook = std::getenv("PRISM_GPU_MAX_BUFFER_BYTES");
    if (hook && *hook) {
        char* end = nullptr;
        const unsigned long long value = std::strtoull(hook, &end, 10);
        if (end != hook && *end == 0 && value > 0 && value < limit) limit = value;
    }
    return limit;
}

// Empty when every buffer fits `limit`, else the error naming the image, the
// first buffer over the limit and the limit. The sizes are 64-bit: nothing here
// wraps for any image the session accepts.
inline std::string BufferLimitError(uint32_t width, uint32_t height, std::vector<BufferNeed> const& needs,
                                    uint64_t limit)
{
    for (BufferNeed const& need : needs)
        if (need.bytes > limit)
            return std::format("a {}x{} image does not fit the GPU: the {} buffer needs {} bytes and the "
                               "device allows {} bytes per buffer; render a smaller "
                               "image or in tiles (a data window), or use --device cpu",
                               width, height, need.name, need.bytes, limit);
    return {};
}

} // namespace prism::device::gpu
