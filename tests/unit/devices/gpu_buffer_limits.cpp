// The size/limit arithmetic of the per-image GPU buffers
// (src/device/gpu/buffer_limits.h). No GPU needed.

#include "device/gpu/buffer_limits.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace prism::device::gpu;

namespace {

int failures = 0;

void check(bool condition, std::string const& what)
{
    if (condition) return;
    std::cerr << "FAILED: " << what << '\n';
    ++failures;
}

void setHook(const char* value)
{
#ifdef _WIN32
    _putenv_s("PRISM_GPU_MAX_BUFFER_BYTES", value ? value : "");
#else
    if (value) setenv("PRISM_GPU_MAX_BUFFER_BYTES", value, 1);
    else unsetenv("PRISM_GPU_MAX_BUFFER_BYTES");
#endif
}

} // namespace

int main()
{
    setHook(nullptr);
    constexpr uint64_t GiB = 1ull << 30;

    // 11586 x 11586 at 32 B per pixel is just over 4 GiB (the usual
    // maxStorageBufferRange); 11585 x 11585 fits. The sizes are 64-bit.
    const uint32_t over = 11586, under = 11585;
    const uint64_t overBytes = uint64_t(over) * over * 32, underBytes = uint64_t(under) * under * 32;
    check(overBytes > 4 * GiB && underBytes <= 4 * GiB, "the 11586 px boundary of a 4 GiB limit");
    check(BufferLimitError(under, under, {{"accumulation", underBytes}}, 4 * GiB).empty(), "a fitting image passes");
    const std::string error = BufferLimitError(over, over, {{"rng", over * 4ull}, {"accumulation", overBytes}}, 4 * GiB);
    check(error.find("11586x11586") != std::string::npos, "the error names the image size: " + error);
    check(error.find("accumulation") != std::string::npos, "the error names the buffer: " + error);
    check(error.find(std::to_string(overBytes)) != std::string::npos, "the error gives the bytes: " + error);
    check(error.find(std::to_string(4 * GiB)) != std::string::npos, "the error gives the limit: " + error);
    check(BufferLimitError(1, 1, {}, 16).empty(), "no buffers, no error");
    // A size past 32 bits must not wrap into a small value.
    check(!BufferLimitError(65535, 65535, {{"accumulation", uint64_t(65535) * 65535 * 32}}, 4 * GiB).empty(),
          "a size past 32 bits is over the limit");

    // The device limit, no limit known, and the test hook.
    check(EffectiveBufferLimit(123456) == 123456, "the device limit is used");
    check(EffectiveBufferLimit(0) == UINT64_MAX, "no device limit: unlimited");
    setHook("1000");
    check(EffectiveBufferLimit(123456) == 1000, "the hook lowers the limit");
    check(EffectiveBufferLimit(0) == 1000, "the hook limits a device without a limit");
    setHook("999999999");
    check(EffectiveBufferLimit(123456) == 123456, "the hook never raises the limit");
    setHook("garbage");
    check(EffectiveBufferLimit(123456) == 123456, "a malformed hook is ignored");
    setHook(nullptr);

    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "gpu buffer limits: ok\n";
    return 0;
}
