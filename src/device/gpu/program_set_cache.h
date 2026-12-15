#pragma once

// Material code of a scene reused for the same material bindings (bindings
// are immutable, so equal bindings give equal code and data): scene edits
// that keep the materials skip the translation and the layout.

#include "core/internal_export.h"
#include "device/gpu/program_set_code.h"

#include <memory>
#include <vector>

class Material;

namespace prism::device::gpu {

// GenerateMdlShaderCode (the link unit), cached.
std::shared_ptr<const MdlShaderCode> CachedMdlShaderCode(std::vector<Material const*> const& materials);
// GenerateProgramShaderCode (the per-program layout), cached.
PRISM_INTERNAL_API std::shared_ptr<const MdlShaderCode> CachedProgramShaderCode(std::vector<Material const*> const& materials);

} // namespace prism::device::gpu
