// Process start: what prism.dll makes
// the loader map before main. tbbmalloc is imported, so tbb12 does not run its
// signature check of it; the Vulkan loader and OIDN are
// delay-loaded and load at their first use.
#include "device/denoiser.h"

#include <iostream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
int failures = 0;
void check(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}
} // namespace

int main()
{
#if defined(_WIN32)
    // Before anything in this process calls into prism.dll.
    check(GetModuleHandleW(L"tbbmalloc.dll") != nullptr, "tbbmalloc.dll is loaded with prism.dll");
    // WinVerifyTrust's chain building loads these (crypt32 loads for other reasons).
    check(GetModuleHandleW(L"cryptnet.dll") == nullptr && GetModuleHandleW(L"imagehlp.dll") == nullptr,
          "no signature check at start-up (cryptnet.dll and imagehlp.dll are not loaded)");
    check(GetModuleHandleW(L"vulkan-1.dll") == nullptr, "the Vulkan loader is not loaded at start-up");
    check(GetModuleHandleW(L"OpenImageDenoise.dll") == nullptr, "OIDN is not loaded at start-up");
#endif
    if (prism::device::DenoisingAvailable()) {
        // Its first use loads OIDN.
        std::string error;
        check(prism::device::SharedCpuDenoiser(&error) != nullptr, "OIDN's CPU denoiser: " + error);
#if defined(_WIN32)
        check(GetModuleHandleW(L"OpenImageDenoise.dll") != nullptr, "OIDN loads at its first use");
#endif
    }
    if (failures) return 1;
    std::cout << "start-up imports: ok\n";
    return 0;
}
