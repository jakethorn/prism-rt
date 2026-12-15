// Conformance of the renderer's native texture runtime (the custom resource
// handler, src/material/mdl/texture_runtime_vtable.cpp) with the MDL SDK's
// builtin resource handler: the same MDL lookups compiled in both resource
// modes must return the same values. Covers the wrap modes (clamp, repeat,
// mirrored repeat, clip) inside and outside [0, 1], crop windows, texel
// fetches, and the channel expansion of grey, RGB and RGBA images into
// float, float3, float4 and color results, where the two filters agree.
// Textures are tex::gamma_linear: the decode of encoded images is the
// renderer's own choice (decoded before filtering) and is checked elsewhere.
#include "material/mdl/backend_compiler.h"
#include "material/mdl/context.h"
#include "material/mdl/material_compiler.h"
#include "material/mdl/mdl_material.h"
#include "material/materialx/mdl_generator.h"

#include <OpenImageIO/imageio.h>
#include <mi/mdl_sdk.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

struct ScratchDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("prism-texture-conformance-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ScratchDirectory() { std::filesystem::create_directories(path); }
    ~ScratchDirectory()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

// A 4 x 4 image of distinct texels with `channels` channels.
void WriteImage(std::filesystem::path const& path, int channels)
{
    const int size = 4;
    std::vector<unsigned char> pixels(size_t(size) * size * channels);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            for (int c = 0; c < channels; ++c)
                pixels[(size_t(y) * size + x) * channels + c] =
                    static_cast<unsigned char>((x * 53 + y * 17 + c * 71 + 9) % 256);
    auto out = OIIO::ImageOutput::create(path.string());
    require(bool(out), "cannot create " + path.string());
    OIIO::ImageSpec spec(size, size, channels, OIIO::TypeDesc::UINT8);
    require(out->open(path.string(), spec) && out->write_image(OIIO::TypeDesc::UINT8, pixels.data()) && out->close(),
            "cannot write " + path.string());
}

std::string MdlLibraries()
{
    if (const char* configured = std::getenv("PRISM_MATERIALX_MDL"); configured && *configured) return configured;
    if (const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH"); libraries && *libraries)
        return (std::filesystem::path(libraries) / "mdl").string();
    return {};
}

struct Target {
    mdl::CompiledMaterial compiled;
    mdl::TargetCode target;
    Target() = default;
    Target(Target&&) = default;
    ~Target()
    {
        target.binding.reset();
        target.program.reset();
        target = {};
        compiled.release();
    }
};

Target Compile(mdl::Context& context, std::filesystem::path const& root, std::string const& module,
               std::string const& resource, std::string const& tint, std::string const& mode)
{
    GeneratedMDL generated;
    generated.module_name = "::" + module;
    generated.texture_paths = {resource};
    generated.success = true;
    generated.mdl_source =
        "mdl 1.7;\n"
        "import ::df::*;\n"
        "import ::tex::*;\n"
        "import ::state::*;\n"
        "export material main(uniform texture_2d image = texture_2d(\"" + resource + "\", tex::gamma_linear)) =\n"
        "  let { float2 uv = float2(state::texture_coordinate(0).x, state::texture_coordinate(0).y); } in\n"
        "  material(surface: material_surface(scattering: df::diffuse_reflection_bsdf(tint: " + tint + ")));\n";
    mdl::MaterialCompiler compiler(context, MdlLibraries());
    Target result;
    result.compiled = compiler.compile(generated, (root / "fixture.mtlx").string());
    require(result.compiled.success, module + ": compile failed: " + result.compiled.error_message);
    mdl::BackendCompiler backend(context, mode);
    result.target = backend.generate_target_code(result.compiled);
    require(result.target.success, module + " (" + mode + "): native target failed: " + result.target.error_message);
    result.compiled.release();
    return result;
}

struct State {
    mi::neuraylib::Shading_state_material_with_derivs derivative{};
    mi::neuraylib::tct_deriv_float3 uv{};
    mi::Float32_3 tangentU{1, 0, 0}, tangentV{0, 1, 0};
    MdlStateMatrixRow identity[4]{};
    alignas(16) MdlStateFloat4 results[128]{};

    State(mdl::TargetCode const& target, float u, float v)
    {
        identity[0] = {1, 0, 0, 0}; identity[1] = {0, 1, 0, 0};
        identity[2] = {0, 0, 1, 0}; identity[3] = {0, 0, 0, 1};
        uv.val = mi::Float32_3(u, v, 0);
        auto& s = derivative;
        s.normal = s.geom_normal = mi::Float32_3(0, 0, 1);
        s.tangent_u = &tangentU; s.tangent_v = &tangentV;
        s.text_coords = &uv; s.text_results = results;
        s.world_to_object = identity; s.object_to_world = identity;
        s.ro_data_segment = target.program->ro_data_segment;
        s.meters_per_scene_unit = 1.0f;
    }
    mi::neuraylib::Shading_state_material& base() { return reinterpret_cast<mi::neuraylib::Shading_state_material&>(derivative); }
};

// The diffuse tint at (u, v): the BSDF toward the normal times pi.
std::array<float, 3> Tint(mdl::TargetCode const& target, float u, float v)
{
    State state(target, u, v);
    require(target.program->target_code->execute_init(target.program->functions.init_function_index, state.base(),
                                                     target.texture_handler(), target.argument_data()) == 0,
            "target init failed");
    mi::neuraylib::Bsdf_evaluate_data<mi::neuraylib::DF_HSM_NONE> data{};
    data.k1 = data.k2 = mi::Float32_3(0, 0, 1);
    data.ior1 = mi::Float32_3(1.0f);
    data.ior2 = mi::Float32_3(MI_NEURAYLIB_BSDF_USE_MATERIAL_IOR);
    require(target.program->target_code->execute_bsdf_evaluate(
                target.program->functions.surface_bsdf_function_index + mdl::MaterialFunctions::DF_EVALUATE, &data,
                state.base(), target.texture_handler(), target.argument_data()) == 0,
            "BSDF evaluation failed");
    const float pi = 3.14159265f;
    return {data.bsdf_diffuse.x * pi, data.bsdf_diffuse.y * pi, data.bsdf_diffuse.z * pi};
}

struct Case {
    const char* name;
    const char* resource;
    std::string tint;
    // The coordinates compared on each axis.
    std::vector<float> u, v;
};

// Points a ten-thousandth of a texel past the texel centres: the filters
// weigh the neighbouring texel by at most that much there. (Exactly at a
// centre left of zero the SDK's remap picks the previous texel: it pads
// truncated negative coordinates by one texel, which is off by one where the
// coordinate is a whole number of texels.)
constexpr float kPastCentre = 1e-4f / 4.0f;
constexpr float kTolerance = 2e-4f;

// The texel centres of the 4 x 4 images, shifted by whole periods.
std::vector<float> Centres(std::vector<float> const& shifts = {0.0f})
{
    std::vector<float> result;
    for (float shift : shifts)
        for (float c : {0.125f, 0.375f, 0.625f, 0.875f}) result.push_back(c + shift + kPastCentre);
    return result;
}

// The texel centres of a crop window [c0, c1] in its own coordinates.
std::vector<float> CropCentres(float c0, float c1, std::vector<float> const& shifts = {0.0f})
{
    std::vector<float> result;
    for (float shift : shifts)
        for (float c : {0.125f, 0.375f, 0.625f, 0.875f})
            if (c > c0 && c < c1) result.push_back((c - c0) / (c1 - c0) + shift + kPastCentre);
    return result;
}

std::vector<float> Join(std::vector<float> a, std::vector<float> const& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

} // namespace

int main()
{
    if (MdlLibraries().empty()) return 77;
    int failures = 0, compared = 0;
    try {
        ScratchDirectory scratch;
        WriteImage(scratch.path / "grey.png", 1);
        WriteImage(scratch.path / "rgb.png", 3);
        WriteImage(scratch.path / "rgba.png", 4);
        mdl::Context context;
        require(context.is_valid(), "cannot initialize MDL SDK: " + context.get_error());

        auto lookup = [](const char* wrapU, const char* wrapV, std::string const& crop = "") {
            return "color(tex::lookup_float3(image, uv, tex::" + std::string(wrapU) + ", tex::" + wrapV + crop + "))";
        };
        // Lookups are compared where the filters agree: at texel centres,
        // which the SDK's smooth (biquintic) interpolation and the runtime's
        // bilinear one both return exactly, after any wrap or crop, and at
        // clamped edges and clipped points outside the image. Between texel
        // centres the filter is each implementation's own.
        const std::vector<float> periods = Centres({-2.0f, -1.0f, 0.0f, 1.0f});
        const std::vector<float> outside = {-1.3f, -0.6f, 1.6f, 2.375f};
        const std::vector<float> edges = Join(outside, {0.0f, 1.0f});
        const std::vector<Case> cases = {
            {"wrap_repeat", "/rgb.png", lookup("wrap_repeat", "wrap_repeat"), periods, periods},
            {"wrap_clamp", "/rgb.png", lookup("wrap_clamp", "wrap_clamp"), Join(Centres(), edges),
             Join(Centres(), edges)},
            {"wrap_mirrored", "/rgb.png", lookup("wrap_mirrored_repeat", "wrap_mirrored_repeat"), periods, periods},
            {"wrap_clip", "/rgb.png", lookup("wrap_clip", "wrap_clip"), Join(Centres(), outside),
             Join(Centres(), outside)},
            {"wrap_mixed", "/rgb.png", lookup("wrap_repeat", "wrap_mirrored_repeat"), periods, periods},
            {"crop_repeat", "/rgb.png",
             lookup("wrap_repeat", "wrap_repeat", ", float2(0.25, 0.75), float2(0.5, 1.0)"),
             CropCentres(0.25f, 0.75f, {-1.0f, 0.0f, 1.0f}), CropCentres(0.5f, 1.0f, {-1.0f, 0.0f, 1.0f})},
            {"crop_mirrored", "/rgb.png",
             lookup("wrap_mirrored_repeat", "wrap_clamp", ", float2(0.25, 1.0), float2(0.0, 0.5)"),
             CropCentres(0.25f, 1.0f, {-2.0f, 0.0f, 2.0f}), CropCentres(0.0f, 0.5f)},
            {"grey_color", "/grey.png", "tex::lookup_color(image, uv)", periods, periods},
            {"grey_float4", "/grey.png",
             "color(tex::lookup_float4(image, uv).x, tex::lookup_float4(image, uv).y, tex::lookup_float4(image, uv).w)",
             periods, periods},
            {"rgb_float", "/rgb.png", "color(tex::lookup_float(image, uv))", periods, periods},
            {"rgb_float2", "/rgb.png", "color(tex::lookup_float2(image, uv).x, tex::lookup_float2(image, uv).y, 0.0)",
             periods, periods},
            {"rgb_alpha", "/rgb.png", "color(tex::lookup_float4(image, uv).w)", periods, periods},
            {"rgba_color", "/rgba.png", "tex::lookup_color(image, uv)", periods, periods},
            {"rgba_alpha", "/rgba.png", "color(tex::lookup_float4(image, uv).w, tex::lookup_float4(image, uv).z, 0.0)",
             periods, periods},
            {"texel", "/rgba.png",
             "color(tex::texel_float4(image, int2(int(uv.x * 4.0), int(uv.y * 4.0))).x, "
             "tex::texel_float4(image, int2(int(uv.x * 4.0), int(uv.y * 4.0))).w, "
             "tex::texel_float4(image, int2(int(uv.x * 4.0), int(uv.y * 4.0))).y)",
             Join(Centres(), {-0.3f, 1.2f}), Join(Centres(), {-0.3f, 1.2f})},
        };
        for (Case const& c : cases) {
            Target custom = Compile(context, scratch.path, std::string("conformance_") + c.name, c.resource, c.tint,
                                    "custom");
            require(bool(custom.target.binding->texture_runtime), std::string(c.name) +
                                                                      ": the custom runtime was not installed: " +
                                                                      custom.target.textureFallbackReason);
            Target builtin = Compile(context, scratch.path, std::string("conformance_") + c.name, c.resource, c.tint,
                                     "builtin");
            int caseFailures = 0;
            for (float u : c.u)
                for (float v : c.v) {
                    const auto a = Tint(custom.target, u, v), b = Tint(builtin.target, u, v);
                    ++compared;
                    for (int k = 0; k < 3; ++k)
                        if (!(std::abs(a[k] - b[k]) <= kTolerance * std::max(1.0f, std::abs(b[k])))) {
                            if (caseFailures++ < 4)
                                std::printf("FAILED %s at (%g, %g) channel %d: custom %.7g, SDK builtin %.7g\n", c.name,
                                            u, v, k, a[k], b[k]);
                            break;
                        }
                }
            failures += caseFailures;
            std::printf("%s: %s\n", caseFailures ? "FAILED" : "ok", c.name);
        }
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("%d lookups compared, %d differ\n", compared, failures);
    return failures ? 1 : 0;
}
