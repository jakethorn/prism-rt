#include "device/gpu/link_unit.h"

#include <cctype>
#include <string_view>
#include <utility>

namespace prism::device::gpu {

namespace {

bool IdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

} // namespace

std::vector<std::pair<size_t, size_t>> TopLevelDeclarations(std::string_view code)
{
    std::vector<std::pair<size_t, size_t>> chunks;
    size_t start = 0, depth = 0, parens = 0;
    bool sawAssign = false, sawParen = false;
    for (size_t i = 0; i < code.size();) {
        const char c = code[i];
        if (c == '/' && i + 1 < code.size() && code[i + 1] == '/') {
            const size_t end = code.find('\n', i);
            i = end == std::string_view::npos ? code.size() : end;
            continue;
        }
        if (c == '/' && i + 1 < code.size() && code[i + 1] == '*') {
            const size_t end = code.find("*/", i + 2);
            i = end == std::string_view::npos ? code.size() : end + 2;
            continue;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < code.size() && code[j] != c) j += code[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (c == '#' && depth == 0 && parens == 0) {
            if (i > start) chunks.emplace_back(start, i);
            const size_t end = code.find('\n', i);
            const size_t next = end == std::string_view::npos ? code.size() : end + 1;
            chunks.emplace_back(i, next);
            i = start = next;
            sawAssign = sawParen = false;
            continue;
        }
        if (IdentifierChar(c)) {
            while (i < code.size() && IdentifierChar(code[i])) ++i;
            continue;
        }
        if (depth == 0) {
            if (c == '(') { if (parens++ == 0 && !sawAssign) sawParen = true; }
            else if (c == ')') { if (parens > 0) --parens; }
            else if (c == '=' && parens == 0) sawAssign = true;
            else if (c == ';' && parens == 0) {
                chunks.emplace_back(start, ++i);
                start = i;
                sawAssign = sawParen = false;
                continue;
            }
        }
        if (c == '{') ++depth;
        else if (c == '}' && depth > 0 && --depth == 0 && sawParen && !sawAssign) {
            chunks.emplace_back(start, ++i);
            start = i;
            sawAssign = sawParen = false;
            continue;
        }
        ++i;
    }
    if (start < code.size()) chunks.emplace_back(start, code.size());
    return chunks;
}

namespace {

uint64_t TextHash(std::string_view text)
{
    uint64_t a = 1469598103934665603ull;
    for (unsigned char c : text) a = (a ^ c) * 1099511628211ull;
    return a ^ (uint64_t(text.size()) * 0x9e3779b97f4a7c15ull);
}

} // namespace

void LinkUnitEstimate::add(MdlProgramCode const& program)
{
    if (!program.success || !m_programs.insert(program.digest).second) return;
    std::string_view target(program.code.data(), program.targetCodeBytes);
    for (auto const& [begin, end] : TopLevelDeclarations(target))
        if (m_declarations.insert(TextHash(target.substr(begin, end - begin))).second) m_bytes += end - begin;
    m_bytes += program.code.size() - program.targetCodeBytes;
}

size_t EstimatedLinkUnitBytes(std::vector<std::shared_ptr<const MdlProgramCode>> const& programs)
{
    LinkUnitEstimate estimate;
    for (auto const& program : programs)
        if (program) estimate.add(*program);
    return estimate.bytes();
}

} // namespace prism::device::gpu
