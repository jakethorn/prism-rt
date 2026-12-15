#pragma once

// The source of a Metal material callable: shaders/gpu/metal/material_callable.hlsl
// around one MDL program's code, after the defines the kernel's features give
// it. The Metal device prepends its shader salt and names the entry.

#include "core/internal_export.h"

#include <cstdint>
#include <string>

namespace prism::material {
struct MdlProgramCode;
}

namespace prism::device::gpu {

// `features` are the kernel's (KernelFeatureDefines): a callable compiles the
// fused lights and the reference texture filter only when they are present,
// as the raygen kernel does, so its code without them does not depend on
// theirs.
PRISM_INTERNAL_API bool MetalMaterialCallableSource(prism::material::MdlProgramCode const& program, uint32_t features,
                                                    std::string* source, std::string* error);

} // namespace prism::device::gpu
