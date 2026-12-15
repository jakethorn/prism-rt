// Compile probe for material outputs as AOVs: an output-only MaterialX
// document goes through the unchanged MDLGenerator::generate(OutputPtr),
// mdl::MaterialCompiler and mdl::BackendCompiler, and its
// surface.emission.intensity, with MaterialX's "* math::PI" removed from the
// generated source, is the output's value at a hand-made hit.
//   prism_material_outputs_probe <tests/hydra/fixtures directory> [cache dir]
#include "material/mdl/context.h"
#include "material/mdl/material_compiler.h"
#include "material/mdl/backend_compiler.h"
#include "material/mdl/texture_runtime.h"
#include "material/materialx/mdl_generator.h"
#include "color/color_management.h"
#include "material/mdl/mdl_material.h"

#include <MaterialXFormat/XmlIo.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

struct State {
    mi::neuraylib::Shading_state_material_with_derivs state{};
    mi::neuraylib::tct_deriv_float3 uv{};
    mi::Float32_3 tu{1, 0, 0}, tv{0, 1, 0};
    MdlStateMatrixRow identity[4];
    alignas(16) MdlStateFloat4 results[128];
};

bool Evaluate(mdl::TargetCode const& target, float u, float v, mi::Float32_3& out)
{
    State s;
    s.uv.val = mi::Float32_3(u, v, 0.0f);
    s.identity[0] = {1, 0, 0, 0}; s.identity[1] = {0, 1, 0, 0};
    s.identity[2] = {0, 0, 1, 0}; s.identity[3] = {0, 0, 0, 1};
    s.state.position.val = mi::Float32_3(u, v, 0.0f);
    s.state.normal = mi::Float32_3(0, 0, 1);
    s.state.geom_normal = mi::Float32_3(0, 0, 1);
    s.state.tangent_u = &s.tu;
    s.state.tangent_v = &s.tv;
    s.state.text_coords = &s.uv;
    s.state.text_results = s.results;
    s.state.ro_data_segment = target.program->ro_data_segment;
    s.state.world_to_object = s.identity;
    s.state.object_to_world = s.identity;
    s.state.meters_per_scene_unit = 1.0f;
    auto& shading = mdl::NativeTextureRuntime::Thread();
    shading.viewOrigin[0] = u; shading.viewOrigin[1] = v; shading.viewOrigin[2] = 1.0f;
    shading.primvarContext = {};
    auto& base = reinterpret_cast<mi::neuraylib::Shading_state_material&>(s.state);
    auto const& f = target.program->functions;
    if (target.program->target_code->execute_init(f.init_function_index, base, target.texture_handler(),
                                                  target.argument_data()) != 0)
        return false;
    return target.program->target_code->execute(f.surface_emission_intensity_function_index, base,
                                                target.texture_handler(), target.argument_data(), &out) == 0;
}

int failures = 0;
void Check(bool ok, std::string const& what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
    if (!ok) ++failures;
}

} // namespace

int main(int argc, char** argv)
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath || argc < 2) return 77;
    // Found through the search path the compiler registers for mtlxPath's folder.
    const std::string texture = "pixel_centers_texels.ppm";
    const std::string mtlxPath = (std::filesystem::absolute(argv[1]) / "probe.mtlx").string();
    try {
        mdl::Context context;
        if (!context.is_valid()) { std::fprintf(stderr, "no MDL context\n"); return 1; }
        prism::ColorOptions colorOptions;
        colorOptions.workingSpace = "lin_rec709";
        auto color = prism::color::ColorManagement::Create(colorOptions, false);
        auto generator = MDLGenerator::shared(libraries);
        const std::string xml = R"(<?xml version="1.0"?>
<materialx version="1.39" colorspace="lin_rec709">
  <constant name="c_const" type="float"><input name="value" type="float" value="0.3" /></constant>
  <output name="o_const" type="float" nodename="c_const" />
  <image name="img" type="float"><input name="file" type="filename" value=")" + texture + R"(" /></image>
  <output name="o_img" type="float" nodename="img" />
  <ramplr name="ramp" type="color3">
    <input name="valuel" type="color3" value="0, 0, 0" />
    <input name="valuer" type="color3" value="1, 0.5, 0.25" />
  </ramplr>
  <multiply name="mul" type="color3">
    <input name="in1" type="color3" nodename="ramp" />
    <input name="in2" type="color3" value="0.5, 0.5, 0.5" />
  </multiply>
  <output name="o_proc" type="color3" nodename="mul" />
  <normalmap name="nm" type="vector3"><input name="in" type="vector3" value="1.0, 0.5, 1.0" /></normalmap>
  <output name="o_nm" type="vector3" nodename="nm" />
</materialx>)";
        MaterialX::DocumentPtr doc = MaterialX::createDocument();
        MaterialX::readFromXmlString(doc, xml);
        doc->setDataLibrary(generator->get_stdlib());
        std::string message;
        if (!doc->validate(&message)) std::printf("validate: %s\n", message.c_str());

        const std::string pi = "intensity : finalOutput__ * math::PI,";
        struct Case { const char* output; float u, v; float expected[3]; };
        // Texel (3, 5) from the top of the 8 x 8 file: R = 20 + 25 * 3 = 95.
        // MaterialX images put v = 0 at the bottom row: row 5 from the top is
        // v in [2/8, 3/8).
        const Case cases[] = {
            {"o_const", 0.3f, 0.7f, {0.3f, 0.3f, 0.3f}},
            {"o_img", 3.5f / 8.0f, 2.5f / 8.0f, {95.0f / 255.0f, 95.0f / 255.0f, 95.0f / 255.0f}},
            {"o_proc", 0.25f, 0.5f, {0.125f, 0.0625f, 0.03125f}},
            {"o_nm", 0.5f, 0.5f, {0.70710677f, 0.0f, 0.70710677f}},
        };
        for (int pass = 0; pass < 2; ++pass) {
            for (Case const& c : cases) {
                const auto start = std::chrono::steady_clock::now();
                GeneratedMDL gen = generator->generate(doc->getOutput(c.output), *color);
                if (!gen.success) { Check(false, std::string(c.output) + " generation: " + gen.error_message); continue; }
                const size_t at = gen.mdl_source.find(pi);
                if (pass == 0 && std::strcmp(c.output, "o_img") == 0) std::printf("--- generated %s ---\n%s\n---\n", c.output, gen.mdl_source.c_str());
                Check(at != std::string::npos && gen.mdl_source.find(pi, at + 1) == std::string::npos,
                      std::string(c.output) + ": the generated source has one '" + pi + "'");
                if (at != std::string::npos) gen.mdl_source.replace(at, pi.size(), "intensity : finalOutput__,");
                const auto generated = std::chrono::steady_clock::now();
                mdl::MaterialCompiler compiler(context, mdlPath);
                mdl::CompiledMaterial compiled = compiler.compile(gen, mtlxPath);
                const auto classDone = std::chrono::steady_clock::now();
                if (!compiled.success) { Check(false, std::string(c.output) + " compile: " + compiled.error_message); continue; }
                mdl::BackendCompiler backend(context, "auto", nullptr);
                mdl::TargetCode target = backend.generate_target_code(compiled);
                compiled.release();
                const auto end = std::chrono::steady_clock::now();
                if (!target.success) { Check(false, std::string(c.output) + " backend: " + target.error_message); continue; }
                auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
                std::printf("%s pass %d: generate %.1f ms, class %.1f ms, native %.1f ms (cache hit %d), total %.1f ms; "
                            "uniform_emission %d, intensity index %llu\n",
                            c.output, pass, ms(start, generated), ms(generated, classDone), ms(classDone, end),
                            int(target.cacheHit), ms(start, end), int(target.program->uniform_emission),
                            (unsigned long long)target.program->functions.surface_emission_intensity_function_index);
                mi::Float32_3 value(0.0f, 0.0f, 0.0f);
                const bool ran = Evaluate(target, c.u, c.v, value);
                char text[256];
                std::snprintf(text, sizeof text, "%s = (%.9g, %.9g, %.9g), expected (%.9g, %.9g, %.9g)", c.output,
                              value.x, value.y, value.z, c.expected[0], c.expected[1], c.expected[2]);
                const bool exact = value.x == c.expected[0] && value.y == c.expected[1] && value.z == c.expected[2];
                const bool close = std::abs(value.x - c.expected[0]) < 1e-6f &&
                                   std::abs(value.y - c.expected[1]) < 1e-6f &&
                                   std::abs(value.z - c.expected[2]) < 1e-6f;
                Check(ran && close, std::string(text) + (exact ? " [bit exact]" : " [not bit exact]"));
            }
        }
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    return failures ? 1 : 0;
}
