#pragma once

// prism::usd::Load with the bound MaterialX materials still compiling when it returns: they
// compile on a thread of their own while the caller adds the rest of the scene, and the scene's
// next commit finishes them (a commit barrier) while it converts the shapes it can plan
// without them. The scene the commit publishes is the one prism::usd::Load would have made.
// LoadResult::materials counts only the materials made while loading (the fallbacks).

#include "core/internal_export.h"

#include <prism/usd.h>

namespace prism::usd {

PRISM_USD_INTERNAL_API LoadResult LoadDeferringMaterials(Scene& scene, pxr::UsdStageRefPtr const& stage,
                                                         LoadOptions const& options = {});

} // namespace prism::usd
