#pragma once

// The size of the MDL code a link unit of programs would give the compute
// kernel, estimated from the programs translated alone (no translation).

#include "device/gpu/program_set_code.h"
#include "material/program/material_program.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_set>
#include <vector>

namespace prism::device::gpu {

// The top-level declarations of generated HLSL, as [begin, end) ranges: a
// function definition ends with its body, anything else with a semicolon at
// depth zero; preprocessor lines stand alone (as LinkUnitTrimmer splits).
// Comments before a declaration belong to its range.
std::vector<std::pair<size_t, size_t>> TopLevelDeclarations(std::string_view code);

// An estimate, in bytes, of the MDL code a link unit of the added programs
// would give the compute kernel: their target code with the declarations
// they share counted once (by text), plus their dispatch. A single program's
// is its link unit's size; several programs' can exceed it where the SDK
// specializes shared code per program.
class LinkUnitEstimate {
public:
    void add(MdlProgramCode const& program);
    size_t bytes() const { return m_bytes; }
private:
    std::unordered_set<uint64_t> m_declarations;
    std::unordered_set<std::string> m_programs;
    size_t m_bytes = 0;
};
size_t EstimatedLinkUnitBytes(std::vector<std::shared_ptr<const MdlProgramCode>> const& programs);

} // namespace prism::device::gpu
