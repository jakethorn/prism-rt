#pragma once

// The material code and data of a scene for GPU devices: the program types
// (material/program/gpu_program_code.h) and the per-program layout, which
// places each program's resources with per-material tables.

#include "core/internal_export.h"
#include "material/program/gpu_program_code.h"
#include "material/program/program_producers.h"

#include <memory>
#include <string>
#include <vector>

class Material;

namespace prism::device::gpu {

using prism::material::MdlMaterialRecord;
using prism::material::MdlProgramCode;
using prism::material::MdlShaderCode;
using prism::material::MdlTexture;
using prism::material::kGpuTextureResults;
using prism::material::ProgramUsesImages;
using prism::material::ProgramUsesMedium;
using prism::material::ProgramUsesScattering;
using prism::material::GenerateMdlShaderCode;
using prism::material::ProgramCodes;

// The per-program layout of the materials: each distinct program's own code
// (ProgramCodes), with read-only data, texture and string tables placed per
// program and material.
PRISM_INTERNAL_API MdlShaderCode GenerateProgramShaderCode(std::vector<Material const*> const& materials);

// The compute kernel's MDL code from programs translated alone: each
// program's code (`codes[p]`, MdlProgramCode::code) in a namespace of its
// own, then prism_mdl_* functions dispatching on the program index to them
// (the *_emitter ones to the programs `emitters` marks only, as a link unit's;
// prism_mdl_{init,cutout,bsdf_sample}_thin to those `thinWalls` marks)
// and prism_scene_data_* functions answering for the program dispatched to.
// False (with `reason`) for code it does not recognise.
PRISM_INTERNAL_API bool ProgramKernelSource(std::vector<std::string> const& codes, std::vector<bool> const& emitters,
                                            std::string* out, std::string* reason,
                                            std::vector<bool> const& thinWalls = {});

// The compute kernel of the per-program layout (CachedProgramShaderCode) of
// MDL programs (form HlslPrograms): the translations the layout rule's
// estimate made, instead of translating the set again as one link unit.
// Null (with `reason`) when a program's code is not recognised.
PRISM_INTERNAL_API std::shared_ptr<const MdlShaderCode> CachedProgramKernelCode(
    std::vector<Material const*> const& materials, std::string* reason);

// The code of the callables a compute kernel's code falls back to (above the
// size threshold, too large for DXC or for the driver): the per-program
// layout of a kernel of programs translated alone (MdlShaderCode::programSet),
// otherwise the code itself; either way with the kernel's features and light
// AOV variant, so the raygen shader compiles out the features the scene
// cannot reach, as the kernel would have.
PRISM_INTERNAL_API std::shared_ptr<const MdlShaderCode> CallableFallbackCode(
    std::shared_ptr<const MdlShaderCode> const& kernel);

} // namespace prism::device::gpu
