#include "material/program/material_program.h"

namespace prism::material {

ProgramKey ProgramKeyOf(std::string_view text)
{
    // Two independent 64-bit lanes over the text and its length.
    uint64_t a = 1469598103934665603ull, b = 0x9e3779b97f4a7c15ull;
    for (unsigned char c : text) {
        a = (a ^ c) * 1099511628211ull;
        b = (b + c) * 0x100000001b3ull ^ (b >> 29);
    }
    b ^= uint64_t(text.size()) * 0xff51afd7ed558ccdull;
    return ProgramKey{{a, b}};
}

} // namespace prism::material
