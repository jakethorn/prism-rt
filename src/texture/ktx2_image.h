#pragma once

// KTX2 textures (KHR_texture_basisu, docs/gltf.md). A KTX2 material resource
// is published as a PNG of its level 0 (src/material/materialx/material_resource.h),
// so that every image reader takes it: the MDL SDK's own and texture
// preparation, which builds the MIP levels as for any image. Basis Universal
// payloads (ETC1S, UASTC) are transcoded to RGBA8 with Khronos libktx when
// the build has it (PRISM_ENABLE_KTX).

#include "core/internal_export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace prism::ktx2 {

// Whether this build reads KTX2 files (libktx).
PRISM_INTERNAL_API bool Supported();

// Whether the bytes start with the KTX2 file identifier.
PRISM_INTERNAL_API bool IsKtx2(const void *data, size_t size);

// What a KTX2 file's header and data format descriptor say about its texels.
struct Info {
    bool valid = false;  // a KTX2 file this build reads (else error says why)
    bool srgb = false;   // the transfer function is sRGB (else linear)
    uint32_t width = 0, height = 0, levels = 0;
    std::string encoding;  // "ETC1S", "UASTC" or "vkFormat N"
    std::string error;
};
PRISM_INTERNAL_API Info Inspect(const void *data, size_t size);

// Level 0 of a KTX2 file as an 8-bit PNG (RGB, or RGBA with straight alpha
// when the file has alpha), tagged sRGB or linear as the file's transfer
// function says. The same bytes for the same file. Throws std::runtime_error
// for files this build cannot read.
PRISM_INTERNAL_API std::vector<char> TranscodeToPng(const void *data, size_t size);

} // namespace prism::ktx2
