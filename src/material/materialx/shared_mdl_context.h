#pragma once

// The process-lifetime MDL runtime:
// one mdl::Context (INeuray) per process, shared by every renderer and both
// front ends. Renderer objects may be created and destroyed repeatedly while
// compiled materials still reference SDK state, so it outlives them.

#include "core/internal_export.h"

namespace mdl { class Context; }

namespace prism::materials {

PRISM_INTERNAL_API mdl::Context& SharedMdlContext();
// The shared context if it was created, else null (without creating it).
PRISM_INTERNAL_API mdl::Context* SharedMdlContextIfCreated();

} // namespace prism::materials
