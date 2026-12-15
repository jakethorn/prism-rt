#pragma once

// The version of PrismRT and how this build was made (docs/sdk.md).

#include "export.h"

#include <string>
#include <vector>

namespace prism {

// One dependency the build linked against, with the version it was built with.
struct BuildDependency {
    std::string name;    // "OpenUSD", "MaterialX", "MDL SDK", ...
    std::string version;
};

// What a build of the library was made from. Values that are not known (no
// git, a source archive) are "unknown".
struct BuildDescription {
    std::string version;       // "1.0.0" (PEP 440, the Python package's version)
    std::string gitHash;       // abbreviated commit hash
    bool gitDirty = false;     // tracked files differed from that commit
    std::string commitDate;    // date of the commit, YYYY-MM-DD
    std::string buildTime;     // UTC, ISO 8601; SOURCE_DATE_EPOCH when set
    std::string buildType;     // "RelWithDebInfo", "Release", ...
    std::string compiler;      // "MSVC 19.44.35219"
    std::string platform;      // "windows", "linux", "macos"
    std::string architecture;  // "x64", "arm64"
    std::vector<std::string> devices;           // compiled in: "cpu", "vulkan", "metal"
    std::vector<BuildDependency> dependencies;  // versions built against
};

// The version string, e.g. "1.0.0".
PRISM_API std::string Version();
PRISM_API BuildDescription BuildInfo();

// One line: "PrismRT 1.0.0 (abc1234, 2026-12-02) RelWithDebInfo, MSVC 19.44.35219, x64 | devices: cpu, vulkan".
PRISM_API std::string VersionHeader();
// One line of the main dependencies: "OpenUSD 26.08, MaterialX 1.39.5, ...".
PRISM_API std::string DependencyLine();
// Every field, one per line (what `PrismRT --version` prints).
PRISM_API std::string FormatBuildInfo();

// The MDL SDK library this process compiles materials with, found the way
// material compilation finds it (the library search path first, then
// MDL_SDK_ROOT). Looked up once per process; the library stays loaded.
struct MdlSdkDescription {
    bool found = false;
    std::string path;     // the library file the system loaded
    std::string version;  // "2026.0.2, build 391700.2276"
    std::string error;    // why no library was found
    // The fixes its install lists, by name. Known for an SDK install, not for
    // a library copied on its own.
    bool fixesKnown = false;
    std::vector<std::string> fixes;
    // What keys the caches of code the SDK generates: the version, the fixes
    // and a digest of the library file (its size and its first and last MiB),
    // so two libraries never share entries.
    std::string identity;
    // A PRISM_MDL_SDK_ROOT that names another SDK than this build was
    // configured with, or fixes that differ from that SDK's.
    std::vector<std::string> warnings;
};
PRISM_API MdlSdkDescription MdlSdk();
// One line: "MDL SDK 2026.0.2, build 391700.2276: /path/libmdl_sdk.so | fixes: a, b".
PRISM_API std::string MdlSdkLine();

} // namespace prism
