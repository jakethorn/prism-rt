#pragma once

// Texture coordinate sets: MDL's texture spaces (state::texture_coordinate(i),
// MaterialX's texcoord index) and the mesh primvars that feed them.
//
// Every device's material state holds kMaxTextureSpaces sets (the MDL
// backends' num_texture_spaces); set 0 is the mesh's primary texture
// coordinates, sets 1 .. kMaxTextureSpaces - 1 come from primvars named by
// the conventions below. A set that a mesh does not have reads zero.

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <string>
#include <string_view>

namespace prism::material {

inline constexpr int kMaxTextureSpaces = 4;

// The texture coordinate set a primvar name feeds, or -1.
//   set 0: st, uv, UV, st0, uv0, UV0, map1, UVMap, primvars:st
//   set k (1 .. kMaxTextureSpaces - 1): st<k>, st_<k>, uv<k>, UV<k>, map<k+1>, UVMap<k>, TEXCOORD_<k>,
//   primvars:st<k>
inline int TexcoordSetOfPrimvar(std::string_view name)
{
    for (std::string_view zero : {"st", "uv", "UV", "st0", "uv0", "UV0", "map1", "UVMap", "primvars:st"})
        if (name == zero) return 0;
    // A name `prefix` followed by a decimal number n: the set n + offset.
    auto numbered = [&](std::string_view prefix, int offset) {
        if (name.size() <= prefix.size() || name.substr(0, prefix.size()) != prefix) return -1;
        const std::string_view digits = name.substr(prefix.size());
        if (digits.size() > 1 && digits[0] == '0') return -1;
        int n = 0;
        auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        if (error != std::errc() || end != digits.data() + digits.size()) return -1;
        const int set = n + offset;
        return set >= 1 && set < kMaxTextureSpaces ? set : -1;
    };
    for (std::string_view prefix : {"primvars:st", "st_", "st", "uv", "UV", "UVMap", "TEXCOORD_"})
        if (int set = numbered(prefix, 0); set >= 0) return set;
    return numbered("map", -1);
}

// The texture coordinate sets a generated MDL material module reads: one
// more than the largest index of its MaterialX texcoord, tangent and
// bitangent nodes (mxp_index) and of direct state calls, 1 when it reads
// none. An index is a literal or a uniform int parameter of the module,
// whose default the module gives (the generator writes the material's own
// value there); kMaxTextureSpaces when an index resolves to neither.
inline int TextureSpacesOfMdl(std::string_view source)
{
    auto blank = [&](size_t i) {
        while (i < source.size() && (source[i] == ' ' || source[i] == '\t')) ++i;
        return i;
    };
    auto word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    // An integer literal at `at`, or -1.
    auto literal = [&](size_t at, size_t* end) {
        size_t last = at;
        while (last < source.size() && source[last] >= '0' && source[last] <= '9') ++last;
        int value = -1;
        if (last == at || std::from_chars(source.data() + at, source.data() + last, value).ec != std::errc())
            return -1;
        *end = last;
        return value;
    };
    // The default of the int parameter `name` (`int name = <literal>`), or -1.
    auto parameter = [&](std::string_view name) {
        for (size_t at = source.find(name); at != std::string_view::npos; at = source.find(name, at + 1)) {
            if (at < 4 || source.substr(at - 4, 4) != "int " ||
                (at + name.size() < source.size() && word(source[at + name.size()])))
                continue;
            size_t i = blank(at + name.size());
            if (i >= source.size() || source[i] != '=') continue;
            size_t end = 0;
            return literal(blank(i + 1), &end);
        }
        return -1;
    };
    int spaces = 1;
    for (std::string_view needle : {"mxp_index:", "texture_coordinate(", "texture_tangent_u(", "texture_tangent_v("})
        for (size_t at = source.find(needle); at != std::string_view::npos; at = source.find(needle, at + 1)) {
            const size_t first = blank(at + needle.size());
            size_t last = first;
            while (last < source.size() && word(source[last])) ++last;
            const size_t next = blank(last);
            if (last == first || next >= source.size() || (source[next] != ',' && source[next] != ')'))
                return kMaxTextureSpaces;
            size_t end = 0;
            int index = literal(first, &end);
            if (index < 0 || end != last) index = parameter(source.substr(first, last - first));
            if (index < 0) return kMaxTextureSpaces;
            spaces = std::max(spaces, std::min(index + 1, kMaxTextureSpaces));
        }
    return spaces;
}

// A compiled class that reads texture coordinate sets beyond the first is
// another program: its key carries the count (TextureSpacesClassSuffix),
// which GPU backends translate the class for (num_texture_spaces).
inline std::string TextureSpacesClassSuffix(int spaces)
{
    return spaces > 1 ? "|texture-spaces-" + std::to_string(spaces) : std::string();
}
inline int TextureSpacesOfClassKey(std::string_view key)
{
    constexpr std::string_view marker = "|texture-spaces-";
    const size_t at = key.rfind(marker);
    if (at == std::string_view::npos || at + marker.size() >= key.size()) return 1;
    const int spaces = key[at + marker.size()] - '0';
    return spaces >= 1 && spaces <= kMaxTextureSpaces ? spaces : 1;
}

} // namespace prism::material
