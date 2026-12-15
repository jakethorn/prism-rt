#pragma once

// The Vulkan API as the Vulkan device's sources see it.
//
// On Windows prism.dll links the loader and delay-loads it (src/core/delay_load.h).
// Elsewhere (PRISM_VULKAN_RUNTIME_LOADER, cmake/PrismCore.cmake) the library
// has no link-time dependency on the loader, so it loads where none is
// installed and renders on the CPU there: its sources are compiled with
// VK_NO_PROTOTYPES, and each core function they call (vulkan_functions.inc)
// is a pointer of the same name, which LoadVulkanLoader fills from
// libvulkan.so.1 before the first Vulkan call.

#include <vulkan/vulkan.h>

#if defined(PRISM_VULKAN_RUNTIME_LOADER)
#include <string>

#define PRISM_VULKAN_FUNCTION(name) extern PFN_##name name;
#include "vulkan_functions.inc"
#undef PRISM_VULKAN_FUNCTION

namespace prism::vulkan {

// Opens the loader and resolves every function of vulkan_functions.inc, once
// per process (later calls return the first result). False, with the reason,
// if the loader or one of the functions is missing.
bool LoadVulkanLoader(std::string* reason);

} // namespace prism::vulkan
#endif
