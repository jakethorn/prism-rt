#include <prism/version.h>

#include "core/build_info_data.h"

#include <algorithm>
#include <sstream>

namespace prism {

namespace {

std::vector<std::string> Split(std::string const& text, char separator)
{
    std::vector<std::string> parts;
    std::istringstream stream(text);
    for (std::string part; std::getline(stream, part, separator);)
        if (!part.empty()) parts.push_back(part);
    return parts;
}

std::string Join(std::vector<std::string> const& parts, const char* separator)
{
    std::string out;
    for (auto const& part : parts) out += (out.empty() ? "" : separator) + part;
    return out;
}

std::string Dependencies(BuildDescription const& info, std::vector<std::string> const& names)
{
    std::vector<std::string> parts;
    for (auto const& name : names)
        for (auto const& dependency : info.dependencies)
            if (dependency.name == name) parts.push_back(dependency.name + " " + dependency.version);
    return Join(parts, ", ");
}

} // namespace

std::string Version() { return detail::kGeneratedBuildInfo.version; }

BuildDescription BuildInfo()
{
    auto const& data = detail::kGeneratedBuildInfo;
    BuildDescription info;
    info.version = data.version;
    info.gitHash = data.gitHash;
    info.gitDirty = data.gitDirty;
    info.commitDate = data.commitDate;
    info.buildTime = data.buildTime;
    info.buildType = data.buildType;
    info.compiler = data.compiler;
    info.platform = data.platform;
    info.architecture = data.architecture;
    info.devices = Split(data.devices, ',');
    for (auto const& entry : Split(data.dependencies, ';')) {
        const size_t equals = entry.find('=');
        if (equals == std::string::npos) continue;
        info.dependencies.push_back({entry.substr(0, equals), entry.substr(equals + 1)});
    }
    return info;
}

std::string VersionHeader()
{
    const BuildDescription info = BuildInfo();
    std::string commit = info.gitHash + (info.gitDirty ? "-dirty" : "");
    if (info.commitDate != "unknown") commit += ", " + info.commitDate;
    return "PrismRT " + info.version + " (" + commit + ") " + info.buildType + ", " + info.compiler + ", "
        + info.architecture + " | devices: " + Join(info.devices, ", ");
}

std::string DependencyLine()
{
    return Dependencies(BuildInfo(),
        {"OpenUSD", "MaterialX", "MDL SDK", "OpenColorIO", "OpenImageIO", "Embree", "oneTBB", "OIDN"});
}

std::string FormatBuildInfo()
{
    const BuildDescription info = BuildInfo();
    std::ostringstream out;
    out << "PrismRT " << info.version << '\n'
        << "commit: " << info.gitHash << (info.gitDirty ? " (modified)" : "") << ", " << info.commitDate << '\n'
        << "built: " << info.buildTime << '\n'
        << "configuration: " << info.buildType << '\n'
        << "compiler: " << info.compiler << '\n'
        << "platform: " << info.platform << ' ' << info.architecture << '\n'
        << "devices: " << Join(info.devices, ", ") << '\n'
        << "dependencies:\n";
    for (auto const& dependency : info.dependencies)
        out << "  " << dependency.name << ' ' << dependency.version << '\n';
    return out.str();
}

} // namespace prism
