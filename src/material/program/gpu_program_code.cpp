#include "material/program/gpu_program_code.h"

#include <string_view>

namespace prism::material {

bool GeneratedFunctionNonZero(std::string_view code, std::string_view name)
{
    // The definition, not a declaration or a call: its '{' comes before any ';'.
    size_t at = code.find(name);
    while (at != std::string_view::npos && code.find(';', at) < code.find('{', at)) at = code.find(name, at + 1);
    // Declared or called but not defined here: assume a value.
    if (at == std::string_view::npos) return code.find(name) != std::string_view::npos;
    const size_t open = code.find('{', at);
    const size_t close = code.find('}', open);
    if (close == std::string_view::npos) return true;
    std::string_view body = code.substr(open + 1, close - open - 1);
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    while (!body.empty() && space(body.front())) body.remove_prefix(1);
    while (!body.empty() && space(body.back())) body.remove_suffix(1);
    return body != "return float3(0.0f, 0.0f, 0.0f);";
}

// The volume entry functions of a program translated alone
// (material/mdl/gpu/program_traits.h: SingleProgramFunction): the target code
// defines them when the compiled material's coefficient is not the constant
// black. The backend may still fold one to black (OpenPBR's absorption and
// scattering of a colourless transmission are calls in the compiled
// material): such a program has no medium either.
bool ProgramUsesMedium(MdlProgramCode const& program)
{
    std::string_view const code(program.code.data(), program.targetCodeBytes);
    return GeneratedFunctionNonZero(code, "prism_p_volume_absorption(") ||
        GeneratedFunctionNonZero(code, "prism_p_volume_scattering(");
}

bool ProgramUsesScattering(MdlProgramCode const& program)
{
    std::string_view const code(program.code.data(), program.targetCodeBytes);
    return program.mediumScattering && GeneratedFunctionNonZero(code, "prism_p_volume_scattering(");
}

bool ProgramUsesImages(MdlProgramCode const& program)
{
    for (auto const& texture : program.textures)
        if (texture.image) return true;
    return false;
}

bool GeneratesPhaseLobes(std::string_view code)
{
    return code.find("#define PRISM_PHASE_LOBE_PROGRAMS 1") != std::string_view::npos;
}

} // namespace prism::material
