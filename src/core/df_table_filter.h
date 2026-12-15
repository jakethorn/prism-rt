#pragma once

// How the MDL runtime filters the BSDF data tables (the CPU runtime and the
// GPU HLSL alike): as the MDL SDK's runtime filters 3D textures (smootherstep
// weights across the angle and roughness axes; the default,
// prism::defaults::kDfTableSdkFilter), or trilinearly.
// PRISM_DF_TABLE_FILTER=sdk|trilinear overrides it; read once.

#include <prism/defaults.h>

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace prism::core {

inline bool DfTableSdkFilter()
{
    static const bool sdk = [] {
        const char* value = std::getenv("PRISM_DF_TABLE_FILTER");
        if (!value || !*value) return prism::defaults::kDfTableSdkFilter;
        const std::string_view filter(value);
        if (filter == "sdk") return true;
        if (filter == "trilinear") return false;
        std::fprintf(stderr, "PrismRT: PRISM_DF_TABLE_FILTER must be sdk or trilinear; using %s\n",
                     prism::defaults::kDfTableSdkFilter ? "sdk" : "trilinear");
        return prism::defaults::kDfTableSdkFilter;
    }();
    return sdk;
}

} // namespace prism::core
