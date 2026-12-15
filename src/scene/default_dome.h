#pragma once

// USD's default dome texture for scenes whose SceneOptions::defaultDomeTexture
// is empty (prism::DefaultDomeTexture, include/prism/scene.h). The core has
// no USD: the USD module (prism_usd) registers the lookup when it loads.

#include "core/internal_export.h"

#include <string>

namespace prism {

using DefaultDomeTextureProvider = std::string (*)();
PRISM_INTERNAL_API void SetDefaultDomeTextureProvider(DefaultDomeTextureProvider provider);

} // namespace prism
