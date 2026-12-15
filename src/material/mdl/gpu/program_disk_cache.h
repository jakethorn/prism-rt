#pragma once

// The persistent caches of the GPU producers (under PersistentCacheRoot()):
// structural keys of link-unit programs (gpu-structure) and programs
// translated alone (gpu-programs), keyed by class identity and SDK version.

#include "material/program/gpu_program_code.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace prism::material::mdl_gpu {

// A 128-bit digest of a structural key; equal digests mean equal programs.
std::string Digest(std::string const& text);
// The structural key file of a program's class identity.
std::filesystem::path StructuralKeyFile(std::string const& identity);
// Stores a successful translation of a class.
void SaveProgram(std::string const& classKey, MdlProgramCode const& code);
// The stored translation of a class (null when absent or unreadable).
std::shared_ptr<MdlProgramCode> LoadProgram(std::string const& classKey);

// A link unit's translation (gpu-link-units): what the device's code is made
// of besides the materials' argument blocks. Keyed by the structural keys of
// its programs in order and the entries asked of each, so a set whose
// programs are interchangeable with a stored one's reuses it.
struct StoredLinkUnit {
    struct Texture {
        bool image = true;            // a 2D image (database name) or a BSDF data table
        std::string name;
        size_t width = 0, height = 0, depth = 0, components = 0;
        std::shared_ptr<const std::vector<float>> values;
    };
    std::string targetCode;
    std::string sceneData;            // GenerateSceneData of the target code
    std::vector<Texture> textures;    // the target code's textures 1..n
    std::vector<char> roData;
    std::vector<std::string> stringConstants;
    std::vector<uint8_t> present;     // programs x entries: the entry functions generated
};
void SaveLinkUnit(std::string const& key, StoredLinkUnit const& unit);
std::optional<StoredLinkUnit> LoadLinkUnit(std::string const& key);

} // namespace prism::material::mdl_gpu
