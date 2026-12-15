// Edits of a scene's materials with class sharing (material/class_sharing.h), on the CPU:
// - a loader's converted material (glTF, OBJ) shares its class's program in the mode auto, and a
//   material the SDK adds does not;
// - a converted material whose description updateMaterial replaces compiles as the SDK's do;
// - a material added or updated later whose values agree with what its group folds joins the
//   group's program, and one that disagrees gets another program, which changes neither the group
//   nor its materials.
#include "material/mdl/mdl_material.h"
#include "scene/scene_internal.h"

#include <prism/renderer.h>
#include <prism/scene.h>

#include <format>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}

prism::MaterialDesc Surface(double coat, double roughness, std::string const& name)
{
    prism::MaterialDesc desc;
    desc.kind = prism::MaterialDesc::Kind::MaterialXString;
    desc.name = name;
    desc.document = std::format(
        "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
        "  <open_pbr_surface name=\"Surface\" type=\"surfaceshader\">\n"
        "    <input name=\"base_color\" type=\"color3\" value=\"0.2, 0.4, 0.6\" />\n"
        "    <input name=\"coat_weight\" type=\"float\" value=\"{}\" />\n"
        "    <input name=\"specular_roughness\" type=\"float\" value=\"{}\" />\n"
        "  </open_pbr_surface>\n"
        "  <surfacematerial name=\"Material\" type=\"material\">\n"
        "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
        "  </surfacematerial>\n</materialx>\n",
        coat, roughness);
    return desc;
}

mdl::CompiledProgram const* Program(prism::Scene const& scene, prism::MaterialId id)
{
    auto* material = dynamic_cast<MDLMaterial*>(prism::detail::SceneAccess::committedMaterial(scene, id));
    if (!material || !material->is_valid() || !material->get_target_code().program)
        throw std::runtime_error("a material has no program");
    return material->get_target_code().program.get();
}

prism::RendererOptions Options(prism::MaterialOptions::CompileMode mode)
{
    prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
    options.materials.compileMode = mode;
    return options;
}

void Converted()
{
    using prism::detail::SceneAccess;
    prism::Renderer renderer(Options(prism::MaterialOptions::CompileMode::Auto));
    prism::Scene scene = renderer.createScene();
    const auto a = SceneAccess::addConvertedMaterial(scene, Surface(0, 0.1, "a"));
    const auto b = SceneAccess::addConvertedMaterial(scene, Surface(0, 0.2, "b"));
    const auto sdk = scene.addMaterial(Surface(0, 0.3, "sdk"));
    scene.commit();
    auto* const shared = Program(scene, a);
    check(Program(scene, b) == shared, "converted materials of one class have one program");
    check(shared->parameters.size() < Program(scene, sdk)->parameters.size(),
          "a converted material folds what its class agrees on, an SDK material nothing");

    const auto joins = SceneAccess::addConvertedMaterial(scene, Surface(0, 0.9, "joins"));
    const auto differs = SceneAccess::addConvertedMaterial(scene, Surface(0.5, 0.1, "differs"));
    scene.commit();
    check(Program(scene, joins) == shared, "a material added later that agrees joins the program");
    check(Program(scene, differs) != shared, "a folded value that differs needs another program");
    check(Program(scene, a) == shared && Program(scene, b) == shared, "the group keeps its program");

    scene.updateMaterial(b, Surface(0, 0.4, "b"));
    scene.commit();
    check(Program(scene, b) == Program(scene, sdk), "an updated converted material compiles as the SDK's do");
    check(Program(scene, a) == shared, "an update leaves the other materials' program");
}

void SharedEdits()
{
    prism::Renderer renderer(Options(prism::MaterialOptions::CompileMode::Shared));
    prism::Scene scene = renderer.createScene();
    const auto a = scene.addMaterial(Surface(0, 0.15, "a"));
    const auto b = scene.addMaterial(Surface(0, 0.25, "b"));
    scene.commit();
    auto* const shared = Program(scene, a);
    check(Program(scene, b) == shared, "SDK materials of one class share a program");
    const auto c = scene.addMaterial(Surface(0, 0.35, "c"));
    scene.updateMaterial(b, Surface(0, 0.75, "b"));
    scene.commit();
    check(Program(scene, b) == shared && Program(scene, c) == shared, "an agreeing edit joins the group's program");
    scene.updateMaterial(b, Surface(0.5, 0.75, "b"));
    scene.commit();
    check(Program(scene, b) != shared, "a disagreeing edit has another program");
    check(Program(scene, a) == shared && Program(scene, c) == shared, "a disagreeing edit leaves the group");
    scene.updateMaterial(b, Surface(0, 0.5, "b"));
    scene.commit();
    check(Program(scene, b) == shared, "an edit back joins the group again");
}

} // namespace

int main()
{
    try {
        Converted();
        SharedEdits();
    } catch (std::exception const& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
    if (!failures) std::cout << "PASSED\n";
    return failures ? 1 : 0;
}
