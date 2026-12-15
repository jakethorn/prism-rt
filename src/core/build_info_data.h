#pragma once

// The build information cmake/PrismBuildInfoGenerate.cmake writes at build
// time (src/core/version.cpp turns it into prism::BuildDescription). Plain
// strings, so the generated file compiles in a moment.

namespace prism::detail {

struct GeneratedBuildInfo {
    const char* version;
    const char* gitHash;
    bool gitDirty;
    const char* commitDate;
    const char* buildTime;
    const char* buildType;
    const char* compiler;
    const char* platform;
    const char* architecture;
    const char* devices;       // "cpu,vulkan"
    const char* dependencies;  // "OpenUSD=26.08;MaterialX=1.39.5;..."
};

extern const GeneratedBuildInfo kGeneratedBuildInfo;

} // namespace prism::detail
