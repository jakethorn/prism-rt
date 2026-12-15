#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace prism::device::vulkan::detail {

// The link unit's code split into top-level declarations once, to keep for
// each program only the functions its dispatch reaches: DXC parses and
// legalizes much less, and a callable's source no longer changes with the
// other programs. Declarations other than function definitions are all kept.
class LinkUnitTrimmer {
public:
    explicit LinkUnitTrimmer(std::string const& code) : m_code(code) { m_valid = split(); if (m_valid) index(); }
    bool valid() const { return m_valid; }

    // The code with the functions reachable from `roots`.
    std::string trim(std::string const& roots) const;

private:
    struct Chunk {
        size_t begin, end;
        std::string_view name; // function definitions only
    };

    bool split();

    // The functions each declaration names, and those other declarations (types, constants) name.
    void index();

    std::string const& m_code;
    bool m_valid = false;
    std::vector<Chunk> m_chunks;
    std::unordered_map<std::string_view, std::vector<size_t>> m_definitions;
    std::vector<std::vector<size_t>> m_references;
    std::vector<size_t> m_alwaysReached;
};

} // namespace prism::device::vulkan::detail
