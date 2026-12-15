// The start-up header's MDL SDK warning rows and the format lists.
#include "cli/startup_banner.h"

#include <algorithm>
#include <iostream>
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

bool has(std::string const& text, std::string const& part) { return text.find(part) != std::string::npos; }

} // namespace

int main()
{
    prism::MdlSdkDescription sdk;
    sdk.found = true;
    sdk.path = "some/dir/libmdl_sdk.so";
    sdk.version = "2026.0.2, build 391700.2276";
    sdk.fixesKnown = true;

    check(prism::cli::SdkWarningRows(sdk, "2026.0.2").empty(), "a stock SDK of the built version is silent");
    sdk.fixesKnown = false;
    check(prism::cli::SdkWarningRows(sdk, "2026.0.2").empty(), "a library alone (fixes unknown) is silent");

    sdk.fixesKnown = true;
    sdk.fixes = {"multiscatter-evaluate-pdf", "other"};
    const std::string fixes = prism::cli::SdkWarningRows(sdk, "2026.0.2");
    check(has(fixes, "  Warning        MDL SDK libmdl_sdk.so has fixes: multiscatter-evaluate-pdf, other"), "fixes: " + fixes);
    check(!has(fixes, "some/dir"), "no directory in the warning: " + fixes);

    sdk.fixes.clear();
    const std::string other = prism::cli::SdkWarningRows(sdk, "2025.1.0");
    check(has(other, "Warning") && has(other, "2026.0.2") && has(other, "2025.1.0"), "another version: " + other);

    sdk.found = false;
    sdk.error = "not found";
    check(has(prism::cli::SdkWarningRows(sdk, "2026.0.2"), "not loaded (not found)"), "no SDK");

    check(prism::cli::ShortColorName("ACES 2.0 - SDR 100 nits (Rec.709)") == "ACES 2.0 SDR 100 nits", "view name");
    check(prism::cli::ShortColorName("Linear Rec.709 (sRGB)") == "Linear Rec.709", "working name");
    check(prism::cli::ShortDisplayName("sRGB - Display") == "sRGB", "display name");
    check(prism::cli::ShortConfigName("studio-config-v5.0.0_aces-v2.1_ocio-v2.6") == "studio-config-v5.0.0 (ACES 2.1)",
          "config name");
    check(prism::cli::ShortConfigName("my config") == "my config", "other config names are unchanged");
    check(prism::cli::ShortColorName("sRGB") == "sRGB", "plain names are unchanged");

    auto contains = [](std::vector<std::string> const& list, std::string const& item) {
        return std::find(list.begin(), list.end(), item) != list.end();
    };
    check(contains(prism::cli::SceneFormats(), "usd") && contains(prism::cli::SceneFormats(), "gltf") &&
              contains(prism::cli::SceneFormats(), "mtl"), "scene formats");
    check(contains(prism::cli::ImageInputFormats(), "exr") && contains(prism::cli::ImageInputFormats(), "png"), "image inputs");
    check(contains(prism::cli::ImageOutputFormats(), "exr") && contains(prism::cli::ImageOutputFormats(), "png"), "image outputs");
    return failures ? 1 : 0;
}
