// --media-units and prism:materials:mediaUnits: precedence in the standalone CLI.
// flag > RenderSettings prim > PRISM_MEDIA_UNITS > scene. Run with the variable unset and set
// (CTest); the renderer's own options (RendererOptions::FromEnvironment) read the same variable.
// --meters-per-unit and prism:materials:metersPerUnit: flag > RenderSettings prim > 0 (the scene's).
// Numeric settings of any numeric type, and values their type cannot hold (ignored).
// --texture-streaming and prism:materials:textureStreaming: flag > RenderSettings prim >
// PRISM_GPU_TEXTURE_STREAMING > on.
#include "cli/cli_options.h"
#include "renderer/render_setting_table.h"
#include "renderer/renderer_options.h"

#include <prism/environment_defaults.h>
#include <prism/session.h>

#include <pxr/base/vt/dictionary.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

cli::Options Parse(std::vector<std::string> const& flags)
{
    std::vector<std::string> storage{"PrismRT", "--scene", "scene.usda", "--camera", "/Camera"};
    storage.insert(storage.end(), flags.begin(), flags.end());
    std::vector<char*> argv;
    for (auto& argument : storage) argv.push_back(argument.data());
    return cli::parse(int(argv.size()), argv.data());
}

PXR_NS::VtDictionary Settings(const char* key, PXR_NS::VtValue const& value)
{
    PXR_NS::VtDictionary settings;
    settings[key] = value;
    return settings;
}

bool Throws(std::vector<std::string> const& flags, PXR_NS::VtDictionary const* settings)
{
    try {
        cli::Options options = Parse(flags);
        if (settings) cli::applyRenderSettings(*settings, options);
        cli::validate(options);
    } catch (std::runtime_error const&) {
        return true;
    }
    return false;
}

using prism::materials::MediaUnits;
namespace key = prism::settings::key;

} // namespace

int main()
{
    MediaUnits fromEnvironment = MediaUnits::Scene;
    if (const char* value = std::getenv("PRISM_MEDIA_UNITS")) prism::materials::ParseMediaUnits(value, &fromEnvironment);
    const std::string environmentName(prism::materials::MediaUnitsName(fromEnvironment));

    // The built-in default is scene units.
    check(std::string(prism::defaults::kMediaUnits) == "scene", "the built-in default is scene");
    check(prism::RendererOptions().materials.mediaUnits == "scene", "RendererOptions() is scene");

    // The environment is the default of the CLI and of the renderer's options.
    check(Parse({}).mediaUnits == fromEnvironment, "the default is the environment's");
    check(prism::RendererOptions::FromEnvironment().materials.mediaUnits == environmentName,
          "RendererOptions::FromEnvironment reads the environment");
    {
        cli::Options options = Parse({});
        PXR_NS::VtDictionary none;
        cli::applyRenderSettings(none, options);
        check(options.mediaUnits == fromEnvironment, "no setting keeps the environment's value");
        check(options.metersPerUnit == 0.0f, "the metres per unit defaults to 0 (the scene's)");
    }

    // The RenderSettings prim comes next, as a string or a token.
    for (auto [text, units] : {std::pair{"scene", MediaUnits::Scene}, std::pair{"auto", MediaUnits::Auto}}) {
        cli::Options options = Parse({});
        cli::applyRenderSettings(Settings(key::mediaUnits, PXR_NS::VtValue(std::string(text))), options);
        check(options.mediaUnits == units, std::string("the setting ") + text + " takes precedence over the environment");
        options = Parse({});
        cli::applyRenderSettings(Settings(key::mediaUnits, PXR_NS::VtValue(PXR_NS::TfToken(text))), options);
        check(options.mediaUnits == units, std::string("the token ") + text + " is read");
    }

    // The flag wins over the setting and the environment.
    for (auto [text, units] : {std::pair{"scene", MediaUnits::Scene}, std::pair{"auto", MediaUnits::Auto}}) {
        cli::Options options = Parse({"--media-units", text});
        check(options.mediaUnits == units, std::string("the flag ") + text + " is parsed");
        const char* other = units == MediaUnits::Auto ? "scene" : "auto";
        cli::applyRenderSettings(Settings(key::mediaUnits, PXR_NS::VtValue(std::string(other))), options);
        check(options.mediaUnits == units, std::string("the flag ") + text + " wins over the setting");
    }

    // Unusable values are errors.
    check(Throws({"--media-units", "metres"}, nullptr), "an unknown flag value is an error");
    const auto bad = Settings(key::mediaUnits, PXR_NS::VtValue(std::string("metres")));
    check(Throws({}, &bad), "an unknown setting value is an error");
    check(!Throws({"--media-units", "auto"}, &bad), "the flag makes the setting unread");

    // The metres per unit: flag > setting (a double, as USD's own metersPerUnit is) > 0.
    {
        cli::Options options = Parse({});
        cli::applyRenderSettings(Settings(key::metersPerUnit, PXR_NS::VtValue(0.01)), options);
        check(options.metersPerUnit == 0.01f, "the authored metres per unit is read");
        options = Parse({"--meters-per-unit", "1"});
        cli::applyRenderSettings(Settings(key::metersPerUnit, PXR_NS::VtValue(0.01)), options);
        check(options.metersPerUnit == 1.0f, "the flag wins over the authored metres per unit");
        check(Throws({"--meters-per-unit", "-1"}, nullptr), "a negative metres per unit is an error");
    }

    // Numbers of another numeric type are read; values an integer setting cannot hold (out of
    // range, NaN) keep the previous value instead of reading an empty cast.
    {
        cli::Options options = Parse({});
        cli::applyRenderSettings(Settings(key::samples, PXR_NS::VtValue(64.0f)), options);
        check(options.samples == 64, "a float sample count is read");
        cli::applyRenderSettings(Settings(key::indirectClamp, PXR_NS::VtValue(10.0)), options);
        check(options.indirectClamp == 10.0f, "a double indirect clamp is read");
        cli::applyRenderSettings(Settings(key::samples, PXR_NS::VtValue(1e300)), options);
        check(options.samples == 64, "a sample count out of int range is ignored");
        cli::applyRenderSettings(Settings(key::maxDepth, PXR_NS::VtValue(std::nan(""))), options);
        check(options.depth == Parse({}).depth, "a NaN depth is ignored");
    }

    // --texture-streaming and prism:materials:textureStreaming: flag > RenderSettings prim >
    // PRISM_GPU_TEXTURE_STREAMING (0: off) > on. The SDK's RenderSettings stream unless assigned
    // (GPU devices do not read the variable); EnvironmentDefaults() reads it.
    {
        const char* variable = std::getenv("PRISM_GPU_TEXTURE_STREAMING");
        const bool environmentStreaming = !(variable && *variable && std::string_view(variable) == "0");
        check(Parse({}).textureStreaming == environmentStreaming, "texture streaming defaults to the environment");
        check(prism::EnvironmentDefaults().textureStreaming == environmentStreaming,
              "the SDK's environment default reads the variable");
        check(prism::RenderSettings{}.textureStreaming == environmentStreaming,
              "SDK texture streaming defaults to the environment");
        check(prism::RenderSettings::BuiltIn().textureStreaming, "built-in SDK texture streaming is on");
        for (bool setting : {false, true}) {
            cli::Options options = Parse({});
            cli::applyRenderSettings(Settings(key::textureStreaming, PXR_NS::VtValue(setting)), options);
            check(options.textureStreaming == setting, "the render setting beats the environment");
            for (bool flag : {false, true}) {
                cli::Options flagged = Parse({"--texture-streaming", flag ? "true" : "false"});
                cli::applyRenderSettings(Settings(key::textureStreaming, PXR_NS::VtValue(setting)), flagged);
                check(flagged.textureStreaming == flag, "the flag beats the render setting");
            }
        }
    }

    // The settings are known ones: no unknown-setting warning.
    check(prism::settings::UnknownSettingMessage(key::mediaUnits).empty(), "mediaUnits is in the settings table");
    check(prism::settings::UnknownSettingMessage(key::metersPerUnit).empty(),
          "metersPerUnit is in the settings table");

    if (failures) return 1;
    std::cout << "media units settings: ok (environment " << environmentName << ")\n";
    return 0;
}
