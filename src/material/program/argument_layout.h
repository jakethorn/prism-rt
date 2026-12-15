#pragma once

// The argument block layout of a compiled material class as plain data. The
// MDL class compile emits it; the native and HLSL backends lay arguments out
// alike, so one layout serves every device.

#include "core/internal_export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace prism::material {

// The kind of an argument or of one of its elements, as the MDL value kinds.
enum class ArgumentKind : uint8_t {
    Invalid, Bool, Int, Enum, Float, Double, String, Vector, Matrix, Color, Array, Struct,
    Texture, LightProfile, BsdfMeasurement,
};

PRISM_INTERNAL_API char const* ArgumentKindName(ArgumentKind kind);
// Vectors, matrices, colours, arrays and structs: their elements are fields too.
constexpr bool IsCompound(ArgumentKind kind)
{
    return kind == ArgumentKind::Vector || kind == ArgumentKind::Matrix || kind == ArgumentKind::Color ||
           kind == ArgumentKind::Array || kind == ArgumentKind::Struct;
}
// Resource kinds hold an index into the program's resource table, not a value.
constexpr bool IsResource(ArgumentKind kind)
{
    return kind == ArgumentKind::Texture || kind == ArgumentKind::LightProfile ||
           kind == ArgumentKind::BsdfMeasurement || kind == ArgumentKind::String;
}

// One argument or element. A top-level path is the class parameter's name; an
// element's path is its parent's followed by ".<index>" (struct members by
// position, matrices by column then row).
struct ArgumentField {
    std::string path;
    uint32_t offset = 0;      // bytes from the start of the block
    uint32_t size = 0;        // bytes
    ArgumentKind kind = ArgumentKind::Invalid;
    uint16_t depth = 0;       // 0 for a class parameter
    uint32_t elements = 0;    // compound: the number of direct elements
};

struct ArgumentLayout {
    // Pre-order: each parameter (in class parameter order), then its elements.
    std::vector<ArgumentField> fields;
    uint32_t blockSize = 0;
    // Equal digests: equal layouts (paths, offsets, sizes, kinds, block size).
    uint64_t digest = 0;

    PRISM_INTERNAL_API ArgumentField const* find(std::string_view path) const;
    PRISM_INTERNAL_API size_t parameterCount() const;
};

PRISM_INTERNAL_API std::string ElementPath(std::string_view parent, size_t element);
// The digest of the layout's fields and block size (ArgumentLayout::digest).
PRISM_INTERNAL_API uint64_t ComputeDigest(ArgumentLayout const& layout);

} // namespace prism::material
