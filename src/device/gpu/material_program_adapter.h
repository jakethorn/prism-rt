#pragma once

// MdlProgramCode as the device-neutral MaterialProgram
// (material/program/material_program.h), for consumers of the typed interface.

#include "core/internal_export.h"
#include "device/gpu/program_set_code.h"
#include "material/program/material_program.h"

#include <memory>

namespace prism::device::gpu {

// `arguments`: the layout of the program's class (mdl::CompiledProgram::arguments),
// which MdlProgramCode does not carry. Null for a failed program.
PRISM_INTERNAL_API std::shared_ptr<const prism::material::MaterialProgram> ToMaterialProgram(
    MdlProgramCode const& program, std::shared_ptr<const prism::material::ArgumentLayout> arguments = {});

} // namespace prism::device::gpu
