// prism::Version() is the CMake project version (PRISM_EXPECTED_VERSION), and
// the build information is complete and carries nothing machine-specific.
#include <prism/version.h>

#include <mi/neuraylib/version.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <regex>
#include <string>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

bool hasLocalPath(std::string const& text)
{
    return text.find('\\') != std::string::npos || text.find(":/") != std::string::npos
        || text.find("/Users/") != std::string::npos || text.find("/home/") != std::string::npos;
}

} // namespace

int main()
{
    check(prism::Version() == PRISM_EXPECTED_VERSION,
          "Version() is " + prism::Version() + ", CMake says " PRISM_EXPECTED_VERSION);

    const prism::BuildDescription info = prism::BuildInfo();
    check(info.version == prism::Version(), "BuildInfo().version equals Version()");
    check(std::regex_match(info.gitHash, std::regex("[0-9a-f]{7,}|unknown")), "git hash: " + info.gitHash);
    check(std::regex_match(info.commitDate, std::regex("\\d{4}-\\d{2}-\\d{2}|unknown")), "commit date: " + info.commitDate);
    check(std::regex_match(info.buildTime, std::regex("\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z")),
          "build time: " + info.buildTime);
    check(!info.buildType.empty() && !info.compiler.empty() && !info.platform.empty() && !info.architecture.empty(),
          "configuration, compiler and platform are set");
    check(std::find(info.devices.begin(), info.devices.end(), "cpu") != info.devices.end(), "the CPU device is listed");
    for (const char* name : {"OpenUSD", "MaterialX", "OpenColorIO", "OpenImageIO", "Embree", "oneTBB"}) {
        const bool found = std::any_of(info.dependencies.begin(), info.dependencies.end(),
            [&](prism::BuildDependency const& d) { return d.name == name && !d.version.empty(); });
        check(found, std::string("dependency listed: ") + name);
    }

    const std::string header = prism::VersionHeader();
    check(header.rfind("PrismRT " + info.version, 0) == 0, "the header starts with the version: " + header);
    check(header.find(info.gitHash) != std::string::npos, "the header names the commit");
    check(header.find("\n") == std::string::npos, "the header is one line");
    for (std::string const& text : {header, prism::DependencyLine(), prism::FormatBuildInfo(), info.compiler,
                                    info.buildType, info.platform, info.architecture})
        check(!hasLocalPath(text), "no local path in: " + text);
    check(prism::FormatBuildInfo().find(info.version) != std::string::npos, "the full text names the version");

    // The MDL SDK the test environment points at: found, the headers' version,
    // one line (its path is this machine's, unlike the build information).
    const prism::MdlSdkDescription sdk = prism::MdlSdk();
    check(sdk.found, "the MDL SDK library loads: " + sdk.error);
    check(sdk.path.find("mdl_sdk") != std::string::npos, "the MDL SDK library file: " + sdk.path);
    check(sdk.version.rfind(MI_NEURAYLIB_PRODUCT_VERSION_STRING ", build ", 0) == 0,
          "the MDL SDK version: " + sdk.version);
    check(sdk.identity.rfind(sdk.version + "|fixes:", 0) == 0 && sdk.identity.find("|lib:") != std::string::npos,
          "the MDL SDK identity: " + sdk.identity);
    const std::string sdkLine = prism::MdlSdkLine();
    check(sdkLine.find(std::filesystem::path(sdk.path).filename().string()) != std::string::npos && sdkLine.find(" | fixes: ") != std::string::npos &&
              sdkLine.find('\n') == std::string::npos,
          "the MDL SDK line: " + sdkLine);

    std::cout << prism::FormatBuildInfo() << sdkLine << '\n';
    for (auto const& warning : sdk.warnings) std::cout << "warning: " << warning << '\n';
    return failures ? 1 : 0;
}
