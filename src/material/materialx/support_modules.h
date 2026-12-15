#pragma once

// The MDL modules every generated material imports (the MaterialX support
// modules, ::df, ::state, ...). Loading them is most of the first generated
// module's class compilation, and workers that each load them at once only
// repeat that work: the material service's pre-warm and the SDK's compile pool
// (Scene::Impl::compileAll) load them once, before their workers start.

#include "core/internal_export.h"

#include <filesystem>
#include <string>
#include <vector>

namespace mdl { class Context; }
namespace prism::color { class ColorManagement; }

namespace prism::materials {

// Loads MDL modules by name in one transaction of the global scope; returns
// the first failure (empty: all loaded). Already loaded modules return at once.
PRISM_INTERNAL_API std::string LoadModules(mdl::Context& context, const std::vector<std::string>& modules);

// Loads the modules generated MDL imports, discovered from a minimal generated
// module (so they follow the installed MaterialX version). The names of the
// last run, kept in `cacheDir`/support_modules.txt, load at once beside the
// discovery. Returns the failure (empty: loaded). The MaterialX MDL path must
// be registered with the context first.
PRISM_INTERNAL_API std::string LoadSupportModules(mdl::Context& context, const std::string& libraries,
                                                  const std::filesystem::path& cacheDir,
                                                  prism::color::ColorManagement const& color);

// LoadSupportModules once per context, libraries, MDL path and cache directory
// for the whole process (the loaded modules are process-wide); registers the
// MaterialX MDL path first. Concurrent callers of one key wait for the first.
// Returns that load's failure (empty: loaded).
PRISM_INTERNAL_API std::string EnsureSupportModules(mdl::Context& context, const std::string& libraries,
                                                    const std::string& mdlPath,
                                                    const std::filesystem::path& cacheDir,
                                                    prism::color::ColorManagement const& color);

} // namespace prism::materials
