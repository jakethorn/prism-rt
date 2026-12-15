#pragma once

// What materials need from the machine: the MaterialX libraries (standard
// library documents and their MDL modules) and the MDL SDK. Without either no
// material compiles, so each front end names the problem once, on stderr, and
// gives the materials the magenta error material.

#include "core/internal_export.h"

#include <string>

namespace prism::materials {

// What is missing or wrong, in a sentence that says how to fix it; empty when
// materials can compile. Loads the shared MDL context (once per process) when
// the library paths are usable.
PRISM_INTERNAL_API std::string MaterialEnvironmentProblem(std::string const& libraries,
                                                          std::string const& mdlPath);

// Prints the problem to stderr, once per distinct text, and notes that the
// process has one. Does nothing for an empty problem.
PRISM_INTERNAL_API void ReportMaterialEnvironmentProblem(std::string const& problem);

// True once a problem was reported.
PRISM_INTERNAL_API bool MaterialEnvironmentFailed();

// The two together: the problem (empty when none), reported when there is one.
PRISM_INTERNAL_API std::string CheckMaterialEnvironment(std::string const& libraries,
                                                        std::string const& mdlPath);

} // namespace prism::materials
