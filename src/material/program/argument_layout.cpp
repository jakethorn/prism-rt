#include "material/program/argument_layout.h"

namespace prism::material {

char const* ArgumentKindName(ArgumentKind kind)
{
    switch (kind) {
    case ArgumentKind::Invalid: return "invalid";
    case ArgumentKind::Bool: return "bool";
    case ArgumentKind::Int: return "int";
    case ArgumentKind::Enum: return "enum";
    case ArgumentKind::Float: return "float";
    case ArgumentKind::Double: return "double";
    case ArgumentKind::String: return "string";
    case ArgumentKind::Vector: return "vector";
    case ArgumentKind::Matrix: return "matrix";
    case ArgumentKind::Color: return "color";
    case ArgumentKind::Array: return "array";
    case ArgumentKind::Struct: return "struct";
    case ArgumentKind::Texture: return "texture";
    case ArgumentKind::LightProfile: return "light_profile";
    case ArgumentKind::BsdfMeasurement: return "bsdf_measurement";
    }
    return "invalid";
}

ArgumentField const* ArgumentLayout::find(std::string_view path) const
{
    for (auto const& field : fields)
        if (field.path == path) return &field;
    return nullptr;
}

size_t ArgumentLayout::parameterCount() const
{
    size_t count = 0;
    for (auto const& field : fields) count += field.depth == 0;
    return count;
}

std::string ElementPath(std::string_view parent, size_t element)
{
    std::string path(parent);
    path += '.';
    path += std::to_string(element);
    return path;
}

uint64_t ComputeDigest(ArgumentLayout const& layout)
{
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&](uint64_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) hash = (hash ^ ((value >> (8 * i)) & 0xffu)) * 1099511628211ull;
    };
    mix(layout.blockSize, 4);
    mix(layout.fields.size(), 8);
    for (auto const& field : layout.fields) {
        mix(field.path.size(), 8);
        for (unsigned char c : field.path) mix(c, 1);
        mix(field.offset, 4);
        mix(field.size, 4);
        mix(uint64_t(field.kind), 1);
        mix(field.depth, 2);
        mix(field.elements, 4);
    }
    return hash;
}

} // namespace prism::material
