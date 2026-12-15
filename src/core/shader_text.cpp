#include "core/shader_text.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace prism::shaders {

bool LoadShaderSource(std::string_view path, std::string* source)
{
    if (const char* dir = std::getenv("PRISM_SHADER_DIR"); dir && *dir) {
        std::ifstream file(std::filesystem::path(dir) / std::string(path), std::ios::binary);
        if (file) {
            std::ostringstream text;
            text << file.rdbuf();
            *source = text.str();
            return true;
        }
    }
    for (EmbeddedShader const& shader : EmbeddedShaders()) {
        if (path != shader.path) continue;
        source->clear();
        for (size_t i = 0; i < shader.chunkCount; ++i) source->append(shader.chunks[i]);
        return true;
    }
    return false;
}

} // namespace prism::shaders
