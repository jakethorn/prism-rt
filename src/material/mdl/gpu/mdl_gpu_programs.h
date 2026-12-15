#pragma once

// MDL programs translated alone for GPU devices: early translation beside
// the native code generation (ObserveClass, while some renderer's program
// events have a listener; announced on the compiling renderer's events) and
// the process registry of translations. Translations hold no SDK objects, so
// they may outlive the SDK.

#include "material/mdl/backend_compiler.h"
#include "material/program/gpu_program_code.h"

#include <functional>
#include <memory>
#include <string>

namespace prism::material::mdl_gpu {

// The translation of `program`: the early one, or one made now from its
// stored class (kept for later scenes when the class is shareable).
std::shared_ptr<const MdlProgramCode> ProgramCodeFor(mdl::CompiledProgram const& program);

// A stored translation names an image the scene could not resolve: the class
// is translated anew from then on.
void MarkStale(mdl::Context const* context, std::string const& classKey);

} // namespace prism::material::mdl_gpu
