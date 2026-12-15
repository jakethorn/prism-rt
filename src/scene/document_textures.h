#pragma once

// The textures of a standalone MaterialX document (MaterialDesc's
// MaterialXFile and MaterialXString): found as MaterialX names them and
// published into the material cache, since MDL resolves neither absolute nor
// "../" paths in the module generated from the document.

#include "scene_impl.h"

#include <filesystem>
#include <vector>

namespace prism::scene_detail {

// MaterialSettings::textureResolver for documents whose textures are also
// looked for in `searchPaths`. A name is looked for as an absolute path, then
// beside the file that names it, beside the document, in searchPaths and in
// MATERIALX_SEARCH_PATH; one that starts with a slash also below those.
// `cache`: the material cache; files in it are named as they are.
MaterialTextureResolver DocumentTextureResolver(std::filesystem::path cache,
                                                std::vector<std::filesystem::path> searchPaths);

} // namespace prism::scene_detail
