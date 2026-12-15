#pragma once

// Libraries prism.dll delay-loads on Windows (cmake/PrismCore.cmake): Vulkan's
// loader and Open Image Denoise, which a CPU render without denoising never
// calls. Each is loaded at its first use instead of at process start (fewer
// images to map and scan before main).

namespace prism::delay_load {

// Loads a delay-loaded library now: from prism.dll's directory if it is
// there, else through the default DLL search (what a static import found),
// else from the directories added with AddDllDirectory.
// The delay-load helper loads through this too. Callers check it before
// their first call into the library, so a missing library is an error they
// report rather than an exception at the call. True where nothing is
// delay-loaded.
bool Load(const char* name);

} // namespace prism::delay_load
