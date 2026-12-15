// What the phase function of two components (mdl::PhaseFunction) cannot follow
// is reported at load: a mix of more than two VDFs, a df::fog_vdf mixed with
// another VDF, colour weights and a df::tint around a VDF (tint and anisotropy
// dropped); single VDFs, mixes of two, mixes of equal anisotropies and volumes
// that scatter nothing stay quiet (mdl::VolumePhaseWarnings). Coefficients that
// change with the position, which the random walk freezes at the entry point,
// are reported per material (MDLMaterial::volumeNotes); constant and
// UV-textured ones are not.
#include "material/materialx/mdl_generator.h"
#include "material/mdl/backend_compiler.h"
#include "material/mdl/context.h"
#include "material/mdl/material_compiler.h"
#include "material/mdl/mdl_material.h"
#include "material/mdl/gpu/program_traits.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, std::string const& what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
    if (!ok) ++failures;
}

std::string Module(std::string const& volume, std::string const& scattering)
{
    return "mdl 1.8;\n"
           "import ::df::*;\n"
           "export material probe() = material(\n"
           "    surface: material_surface(scattering: df::specular_bsdf(mode: df::scatter_transmit)),\n"
           "    volume: material_volume(scattering: " + volume + ",\n"
           "        absorption_coefficient: color(0.1),\n"
           "        scattering_coefficient: " + scattering + "));\n";
}

std::vector<std::string> Warnings(mdl::MaterialCompiler& compiler, std::string const& name, std::string const& source)
{
    GeneratedMDL generated;
    generated.module_name = "::prism_phase_" + name;
    generated.mdl_source = source;
    generated.success = true;
    auto compiled = compiler.compile(generated);
    if (!compiled.compiled_material) throw std::runtime_error("the probe " + name + " does not compile");
    return mdl::VolumePhaseWarnings(compiled.compiled_material.get());
}

bool Mentions(std::vector<std::string> const& warnings, std::string const& text)
{
    for (auto const& warning : warnings)
        if (warning.find(text) != std::string::npos) return true;
    return false;
}

// The per-material notes of a probe compiled to native code: whether it has a
// medium, and its notes.
std::pair<bool, std::vector<std::string>> MaterialNotes(mdl::Context& context, mdl::MaterialCompiler& compiler,
                                                        std::string const& name, std::string const& source)
{
    GeneratedMDL generated;
    generated.module_name = "::prism_volume_" + name;
    generated.mdl_source = source;
    generated.success = true;
    auto compiled = compiler.compile(generated);
    if (!compiled.compiled_material) throw std::runtime_error("the probe " + name + " does not compile");
    mdl::BackendCompiler backend(context);
    mdl::TargetCode target = backend.generate_target_code(compiled);
    compiled.release();
    if (!target.success) throw std::runtime_error("the probe " + name + " has no native code: " + target.error_message);
    MDLMaterial material(std::move(target), nullptr);
    return {material.hasMedium(), material.volumeNotes()};
}

} // namespace

int main()
{
    // A GPU program with a 3D texture fails with a message that names it (and
    // keeps the prefix of a class capability failure).
    {
        using T = mi::neuraylib::ITarget_code;
        const std::string message =
            prism::material::mdl_gpu::UnsupportedTextureShape(T::Texture_shape_3d, "density.dds");
        Check(message.starts_with("unsupported texture shape") && message.find("texture_3d") != std::string::npos &&
                  message.find("density.dds") != std::string::npos && message.find("GPU") != std::string::npos,
              "a texture_3d on the GPU devices is named: " + message);
    }
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!mdlPath || !*mdlPath) return 77;
    try {
        mdl::Context context;
        if (!context.is_valid()) throw std::runtime_error("MDL context initialization failed");
        mdl::MaterialCompiler compiler(context, mdlPath);
        const std::string scattering = "color(0.5)";
        const std::string mixed =
            "df::normalized_mix(df::vdf_component[](df::vdf_component(0.5, df::anisotropic_vdf(0.3)), "
            "df::vdf_component(0.5, df::anisotropic_vdf(-0.5))))";
        const std::string equal =
            "df::normalized_mix(df::vdf_component[](df::vdf_component(0.5, df::anisotropic_vdf(0.3)), "
            "df::vdf_component(0.5, df::anisotropic_vdf(0.3))))";

        Check(Warnings(compiler, "fog", Module("df::fog_vdf(8.0)", scattering)).empty(), "a fog_vdf is followed");
        Check(Warnings(compiler, "mixed", Module(mixed, scattering)).empty(), "a mix of two anisotropies is followed");
        auto three = Warnings(compiler, "three", Module(
            "df::normalized_mix(df::vdf_component[](df::vdf_component(0.5, df::anisotropic_vdf(0.3)), "
            "df::vdf_component(0.3, df::anisotropic_vdf(-0.5)), df::vdf_component(0.2, df::anisotropic_vdf(0.8))))",
            scattering));
        Check(three.size() == 1 && Mentions(three, "mixes 3 VDFs"), "a mix of three VDFs is reported");
        auto fogMix = Warnings(compiler, "fog_mix", Module(
            "df::normalized_mix(df::vdf_component[](df::vdf_component(0.5, df::fog_vdf(8.0)), "
            "df::vdf_component(0.5, df::anisotropic_vdf(-0.5))))", scattering));
        Check(fogMix.size() == 1 && Mentions(fogMix, "mean cosine"), "a fog_vdf in a mix is reported");
        auto colors = Warnings(compiler, "colors", Module(
            "df::color_normalized_mix(df::color_vdf_component[](df::color_vdf_component(color(0.5, 0.2, 0.1), "
            "df::anisotropic_vdf(0.3)), df::color_vdf_component(color(0.5), df::anisotropic_vdf(-0.5))))", scattering));
        Check(colors.size() == 1 && Mentions(colors, "colour weights"), "colour weights are reported");
        Check(Warnings(compiler, "equal", Module(equal, scattering)).empty(), "a mix of equal anisotropies is not");
        Check(Warnings(compiler, "single", Module("df::anisotropic_vdf(0.7)", scattering)).empty(),
              "a single anisotropic_vdf is not");
        Check(Warnings(compiler, "absorbing", Module("df::fog_vdf(8.0)", "color(0.0)")).empty(),
              "a volume that scatters nothing is not");
        auto tinted = Warnings(compiler, "tinted", Module("df::tint(color(0.5, 0.2, 0.1), df::anisotropic_vdf(0.6))",
                                                          scattering));
        Check(tinted.size() == 1 && Mentions(tinted, "df::tint"), "a df::tint around a VDF is reported");

        const std::string importState = "import ::state::*;\nimport ::math::*;\n";
        auto constant = MaterialNotes(context, compiler, "constant", Module("df::anisotropic_vdf(0.3)", scattering));
        Check(constant.first && constant.second.empty(), "a constant medium is a medium without notes");
        const std::string positional = "color(0.5 + math::abs(state::position().x))";
        auto moving = MaterialNotes(context, compiler, "positional",
            std::string(Module("df::anisotropic_vdf(0.3)", positional)).insert(9, importState));
        Check(moving.first && Mentions(moving.second, "changes with the position"),
              "a coefficient that changes with the position is reported");
        const std::string textured = "color(0.5 + state::texture_coordinate(0).x)";
        auto uv = MaterialNotes(context, compiler, "textured",
            std::string(Module("df::anisotropic_vdf(0.3)", textured)).insert(9, importState));
        Check(uv.first && uv.second.empty(), "a coefficient from the texture coordinates is not");
        auto tintNote = MaterialNotes(context, compiler, "tint_note",
            Module("df::tint(color(0.5), df::anisotropic_vdf(0.6))", scattering));
        Check(tintNote.first && Mentions(tintNote.second, "df::tint"), "the tint is among the material's notes");
    } catch (std::exception const& e) {
        std::fprintf(stderr, "FAILED: %s\n", e.what());
        return 1;
    }
    return failures ? 1 : 0;
}
