// Fails when the code that decides what a cache entry holds changes without
// the cache's format version (src/cache/cache_formats.h). The code between
//   // PRISM_CACHE_FORMAT(<id>) begin  ...  // PRISM_CACHE_FORMAT(<id>) end
// markers is hashed and compared with tests/unit/cache/cache_formats.manifest, which
// records the hash and the version it was last reviewed with. The manifest is
// refreshed by tools/update_cache_manifest.py, which accepts a changed region
// only with a raised version (or --unchanged-format, for a change that leaves
// every stored entry as it was). docs/cache_internals.md, "Format versions".
#include "cache/cache_formats.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;
void fail(std::string const& message)
{
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}

std::string trim(std::string const& text)
{
    const auto begin = text.find_first_not_of(" \t\r");
    if (begin == std::string::npos) return {};
    const auto end = text.find_last_not_of(" \t\r");
    return text.substr(begin, end - begin + 1);
}

// FNV-1a over the region's lines, trimmed, without blank lines and comment lines.
struct Region {
    uint64_t hash = 14695981039346656037ull;
    int blocks = 0;
    std::string files;
    void add(std::string const& line)
    {
        for (unsigned char c : line) { hash = (hash ^ c) * 1099511628211ull; }
        hash = (hash ^ '\n') * 1099511628211ull;
    }
};

std::string hex(uint64_t value)
{
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return buffer;
}

// "// PRISM_CACHE_FORMAT(id) begin|end" -> id, kind
bool marker(std::string const& line, std::string* id, std::string* kind)
{
    static const std::string prefix = "// PRISM_CACHE_FORMAT(";
    if (line.rfind(prefix, 0) != 0) return false;
    const auto close = line.find(')', prefix.size());
    if (close == std::string::npos) return false;
    *id = line.substr(prefix.size(), close - prefix.size());
    *kind = trim(line.substr(close + 1));
    return *kind == "begin" || *kind == "end";
}

int versionOf(std::string const& name)
{
    int version = -1;
#define PRISM_CACHE_FORMAT_LOOKUP(constant, value, what) if (name == #constant) version = prism::cache::format::constant;
    PRISM_CACHE_FORMATS(PRISM_CACHE_FORMAT_LOOKUP)
#undef PRISM_CACHE_FORMAT_LOOKUP
    return version;
}

} // namespace

int main()
{
    const fs::path source = fs::path(PRISM_SOURCE_DIR);
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(source / "src"), end; it != end; ++it) {
        const auto extension = it->path().extension();
        if (it->is_regular_file() && (extension == ".h" || extension == ".cpp" || extension == ".mm"))
            files.push_back(it->path());
    }
    std::sort(files.begin(), files.end(), [&](fs::path const& a, fs::path const& b) {
        return a.lexically_relative(source).generic_string() < b.lexically_relative(source).generic_string();
    });

    std::map<std::string, Region> regions;
    for (auto const& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::string line, open;
        int number = 0;
        const std::string name = file.lexically_relative(source).generic_string();
        while (std::getline(in, line)) {
            ++number;
            const std::string text = trim(line);
            std::string id, kind;
            if (marker(text, &id, &kind)) {
                if (kind == "begin") {
                    if (!open.empty()) fail(name + ":" + std::to_string(number) + ": region " + open + " is not closed");
                    open = id;
                    ++regions[id].blocks;
                    regions[id].files += (regions[id].files.empty() ? "" : ", ") + name;
                } else {
                    if (open != id) fail(name + ":" + std::to_string(number) + ": end of " + id + " without its begin");
                    open.clear();
                }
                continue;
            }
            if (open.empty() || text.empty() || text.rfind("//", 0) == 0) continue;
            regions[open].add(text);
        }
        if (!open.empty()) fail(name + ": region " + open + " is not closed");
    }

    struct Entry { std::string constant; int version; std::string hash; };
    std::map<std::string, Entry> manifest;
    {
        std::ifstream in(source / "tests" / "unit" / "cache" / "cache_formats.manifest");
        if (!in) fail("tests/unit/cache/cache_formats.manifest is missing; run tools/update_cache_manifest.py");
        std::string line;
        while (std::getline(in, line)) {
            line = trim(line);
            if (line.empty() || line[0] == '#') continue;
            std::istringstream fields(line);
            std::string id;
            Entry entry;
            if (!(fields >> id >> entry.constant >> entry.version >> entry.hash)) {
                fail("bad manifest line: " + line);
                continue;
            }
            manifest[id] = entry;
        }
    }

    for (auto const& [id, region] : regions) {
        const auto found = manifest.find(id);
        if (found == manifest.end()) {
            fail("cache format region " + id + " (" + region.files + ") is not in tests/unit/cache/cache_formats.manifest; "
                 "run tools/update_cache_manifest.py");
            continue;
        }
        const auto& entry = found->second;
        const int current = versionOf(entry.constant);
        if (current < 0) fail("the manifest names " + entry.constant + " for " + id + ", which cache_formats.h does not define");
        if (hex(region.hash) != entry.hash) {
            fail("the code that decides the cache entries of " + id + " (" + region.files + ") changed. If entries "
                 "written by the old code are wrong for the new, raise " + entry.constant + " in "
                 "src/cache/cache_formats.h; then run tools/update_cache_manifest.py (--unchanged-format when the "
                 "change leaves every stored entry as it was)");
        } else if (current != entry.version) {
            fail(entry.constant + " is " + std::to_string(current) + " but the manifest has " +
                 std::to_string(entry.version) + " for " + id + "; run tools/update_cache_manifest.py");
        }
    }
    for (auto const& [id, entry] : manifest)
        if (!regions.contains(id)) fail("the manifest lists " + id + ", but no source marks that region");

    // Every format constant guards at least one region.
    std::map<std::string, int> used;
    for (auto const& [id, entry] : manifest) ++used[entry.constant];
#define PRISM_CACHE_FORMAT_USED(constant, value, what) \
    if (!used.contains(#constant)) fail(#constant " (" what ") guards no marked region");
    PRISM_CACHE_FORMATS(PRISM_CACHE_FORMAT_USED)
#undef PRISM_CACHE_FORMAT_USED

    if (failures) return 1;
    std::cout << "cache format test passed (" << regions.size() << " regions)\n";
    return 0;
}
