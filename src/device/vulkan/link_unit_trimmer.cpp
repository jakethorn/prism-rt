// The link unit's top-level declarations, and the functions each callable
// keeps (src/device/vulkan/link_unit_trimmer.h).

#include "link_unit_trimmer.h"

#include <cctype>

namespace prism::device::vulkan {

namespace {

bool IdentifierStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool IdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// Calls `f` with every identifier of `text` outside comments and literals.
template<class F> void ForEachIdentifier(std::string_view text, F&& f)
{
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            i = text.find('\n', i);
            if (i == std::string_view::npos) return;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            i = text.find("*/", i + 2);
            if (i == std::string_view::npos) return;
            i += 2;
        } else if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < text.size() && text[j] != c) j += text[j] == '\\' ? 2 : 1;
            i = j + 1;
        } else if (IdentifierStart(c)) {
            size_t j = i + 1;
            while (j < text.size() && IdentifierChar(text[j])) ++j;
            f(text.substr(i, j - i));
            i = j;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i + 1;
            while (j < text.size() && (IdentifierChar(text[j]) || text[j] == '.')) ++j;
            i = j;
        } else {
            ++i;
        }
    }
}

} // namespace

namespace detail {

std::string LinkUnitTrimmer::trim(std::string const& roots) const
{
    std::vector<bool> keep(m_chunks.size(), false);
    std::vector<size_t> pending;
    auto reachChunk = [&](size_t k) {
        if (!keep[k]) {
            keep[k] = true;
            pending.push_back(k);
        }
    };
    ForEachIdentifier(roots, [&](std::string_view identifier) {
        if (auto found = m_definitions.find(identifier); found != m_definitions.end())
            for (size_t k : found->second) reachChunk(k);
    });
    for (size_t k : m_alwaysReached) reachChunk(k);
    while (!pending.empty()) {
        const size_t k = pending.back();
        pending.pop_back();
        for (size_t r : m_references[k]) reachChunk(r);
    }
    std::string trimmed;
    trimmed.reserve(m_code.size());
    for (size_t k = 0; k < m_chunks.size(); ++k)
        if (m_chunks[k].name.empty() || keep[k])
            trimmed.append(m_code, m_chunks[k].begin, m_chunks[k].end - m_chunks[k].begin);
    return trimmed;
}

bool LinkUnitTrimmer::split()
{
    std::string const& code = m_code;
    size_t start = 0, depth = 0, parenDepth = 0;
    bool sawAssign = false, sawParen = false;
    std::string_view name, lastIdentifier;
    auto reset = [&] {
        sawAssign = sawParen = false;
        name = lastIdentifier = {};
    };
    auto finish = [&](size_t end, bool function) {
        m_chunks.push_back({start, end, function ? name : std::string_view()});
        start = end;
        reset();
    };
    for (size_t i = 0; i < code.size();) {
        const char c = code[i];
        if (c == '/' && i + 1 < code.size() && code[i + 1] == '/') {
            const size_t end = code.find('\n', i);
            i = end == std::string::npos ? code.size() : end;
            continue;
        }
        if (c == '/' && i + 1 < code.size() && code[i + 1] == '*') {
            const size_t end = code.find("*/", i + 2);
            if (end == std::string::npos) return false;
            i = end + 2;
            continue;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < code.size() && code[j] != c) j += code[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (c == '#' && depth == 0 && parenDepth == 0) {
            // Preprocessor lines stand alone, kept like declarations.
            if (i > start) m_chunks.push_back({start, i, {}});
            const size_t end = code.find('\n', i);
            const size_t next = end == std::string::npos ? code.size() : end + 1;
            m_chunks.push_back({i, next, {}});
            i = start = next;
            reset();
            continue;
        }
        if (IdentifierStart(c)) {
            size_t j = i + 1;
            while (j < code.size() && IdentifierChar(code[j])) ++j;
            if (depth == 0 && parenDepth == 0) lastIdentifier = std::string_view(code).substr(i, j - i);
            i = j;
            continue;
        }
        if (depth == 0) {
            if (c == '(') {
                if (parenDepth++ == 0 && !sawParen && !sawAssign) {
                    sawParen = true;
                    name = lastIdentifier;
                }
            } else if (c == ')') {
                if (parenDepth == 0) return false;
                --parenDepth;
            } else if (c == '=' && parenDepth == 0) {
                sawAssign = true;
            } else if (c == ';' && parenDepth == 0) {
                finish(++i, false);
                continue;
            }
        }
        if (c == '{') {
            ++depth;
        } else if (c == '}') {
            if (depth == 0) return false;
            if (--depth == 0 && sawParen && !sawAssign) {
                finish(++i, !name.empty());
                continue;
            }
        }
        ++i;
    }
    if (depth != 0 || parenDepth != 0) return false;
    if (start < code.size()) m_chunks.push_back({start, code.size(), {}});
    return true;
}

void LinkUnitTrimmer::index()
{
    for (size_t k = 0; k < m_chunks.size(); ++k)
        if (!m_chunks[k].name.empty()) m_definitions[m_chunks[k].name].push_back(k);
    m_references.resize(m_chunks.size());
    for (size_t k = 0; k < m_chunks.size(); ++k) {
        auto& references = m_chunks[k].name.empty() ? m_alwaysReached : m_references[k];
        ForEachIdentifier(std::string_view(m_code).substr(m_chunks[k].begin, m_chunks[k].end - m_chunks[k].begin),
                          [&](std::string_view identifier) {
                              if (auto found = m_definitions.find(identifier); found != m_definitions.end())
                                  references.insert(references.end(), found->second.begin(), found->second.end());
                          });
    }
}

} // namespace detail

} // namespace prism::device::vulkan
