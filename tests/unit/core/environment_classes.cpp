// Every PRISM_* name in src/, include/ and python/ is classified in
// core/environment_variables.h, every classified name still occurs in the
// sources, and docs/environment.md lists every name that is a variable.
// Arguments: the source directory.

#include "core/environment_variables.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using prism::environment::Class;

static std::string ReadFile(fs::path const& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: environment_classes <source dir>\n";
        return 2;
    }
    const fs::path root = argv[1];
    std::set<std::string> known, found;
    int failures = 0;
    for (auto const& variable : prism::environment::kVariables) {
        if (!known.insert(std::string(variable.name)).second) {
            std::cerr << "listed twice: " << variable.name << "\n";
            ++failures;
        }
    }

    const std::regex literal("\"(PRISM_[A-Z0-9_]+)\"");
    for (const char* directory : {"src", "include", "python"}) {
        for (auto const& entry : fs::recursive_directory_iterator(root / directory)) {
            if (!entry.is_regular_file()) continue;
            const std::string extension = entry.path().extension().string();
            if (extension != ".cpp" && extension != ".h" && extension != ".hpp" && extension != ".mm" &&
                extension != ".py" && extension != ".inl")
                continue;
            if (entry.path().filename() == "environment_variables.h") continue;
            const std::string text = ReadFile(entry.path());
            for (std::sregex_iterator it(text.begin(), text.end(), literal), end; it != end; ++it)
                found.insert((*it)[1].str());
        }
    }

    for (auto const& name : found)
        if (!known.count(name)) {
            std::cerr << "not classified in core/environment_variables.h: " << name << "\n";
            ++failures;
        }
    for (auto const& name : known)
        if (!found.count(name)) {
            std::cerr << "classified but not in the sources any more: " << name << "\n";
            ++failures;
        }

    const std::string docs = ReadFile(root / "docs" / "environment.md");
    if (docs.empty()) {
        std::cerr << "docs/environment.md is missing\n";
        ++failures;
    }
    for (auto const& variable : prism::environment::kVariables) {
        if (variable.kind == Class::NotVariable) continue;
        if (docs.find("`" + std::string(variable.name) + "`") == std::string::npos) {
            std::cerr << "not in docs/environment.md: " << variable.name << "\n";
            ++failures;
        }
    }
    std::cout << known.size() << " classified, " << found.size() << " found, " << failures << " problems\n";
    return failures ? 1 : 0;
}
