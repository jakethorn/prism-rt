// The Vulkan loader opened at run time where the build does not link it
// (PRISM_VULKAN_RUNTIME_LOADER; vulkan_api.h).

#include "vulkan_api.h"

#include <dlfcn.h>

#include <mutex>

#define PRISM_VULKAN_FUNCTION(name) PFN_##name name = nullptr;
#include "vulkan_functions.inc"
#undef PRISM_VULKAN_FUNCTION

namespace prism::vulkan {

namespace {

#if defined(__APPLE__)
constexpr const char* kLoaderName = "libvulkan.1.dylib";
#else
constexpr const char* kLoaderName = "libvulkan.so.1";
#endif

struct LoadResult {
    bool loaded = false;
    std::string reason;
};

LoadResult Load()
{
    LoadResult result;
    // Never closed: devices, their teardown threads and the driver's exit
    // handlers use the loader until the process ends.
    void* loader = dlopen(kLoaderName, RTLD_NOW | RTLD_LOCAL);
    if (!loader) {
        const char* error = dlerror();
        result.reason = std::string(kLoaderName) + " could not be loaded: " + (error ? error : "not found") +
                        "; install the Vulkan loader";
        return result;
    }
#define PRISM_VULKAN_FUNCTION(name)                                                                   \
    name = reinterpret_cast<PFN_##name>(dlsym(loader, #name));                                       \
    if (!name) {                                                                                      \
        result.reason = std::string(kLoaderName) + " does not export " #name "; update the Vulkan loader"; \
        return result;                                                                                \
    }
#include "vulkan_functions.inc"
#undef PRISM_VULKAN_FUNCTION
    result.loaded = true;
    return result;
}

} // namespace

bool LoadVulkanLoader(std::string* reason)
{
    static std::once_flag once;
    static LoadResult result;
    std::call_once(once, [] { result = Load(); });
    if (!result.loaded && reason) *reason = result.reason;
    return result.loaded;
}

} // namespace prism::vulkan
