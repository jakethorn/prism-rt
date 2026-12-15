// Materials that differ only in a MaterialX texcoord index (set 0, 1, 2) must
// not share one compiled class: the index is a uniform class parameter, and
// the program's texture space count (num_texture_spaces) follows it. Each
// material compiles with its own class key and count, and equal indices share
// both.
#include "device/gpu/program_set_code.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <utility>
#include <vector>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Document(int index)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <texcoord name=\"Uv\" type=\"vector3\">\n"
           "    <input name=\"index\" type=\"integer\" value=\"" + std::to_string(index) + "\" />\n"
           "  </texcoord>\n"
           "  <convert name=\"Color\" type=\"color3\">\n"
           "    <input name=\"in\" type=\"vector3\" nodename=\"Uv\" />\n"
           "  </convert>\n"
           "  <standard_surface name=\"Surface\" type=\"surfaceshader\">\n"
           "    <input name=\"base_color\" type=\"color3\" nodename=\"Color\" />\n"
           "  </standard_surface>\n"
           "  <surfacematerial name=\"Material\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}

// A material reading the primvar `name` through geompropvalue.
std::string PrimvarDocument(std::string const& name)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <geompropvalue name=\"Uv\" type=\"vector3\">\n"
           "    <input name=\"geomprop\" type=\"string\" value=\"" + name + "\" />\n"
           "  </geompropvalue>\n"
           "  <convert name=\"Color\" type=\"color3\">\n"
           "    <input name=\"in\" type=\"vector3\" nodename=\"Uv\" />\n"
           "  </convert>\n"
           "  <standard_surface name=\"Surface\" type=\"surfaceshader\">\n"
           "    <input name=\"base_color\" type=\"color3\" nodename=\"Color\" />\n"
           "  </standard_surface>\n"
           "  <surfacematerial name=\"Material\" type=\"material\">\n"
           "    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"Surface\" />\n"
           "  </surfacematerial>\n</materialx>\n";
}
} // namespace

int main()
{
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) return 77;
    try {
        mdl::Context context;
        require(context.is_valid(), "MDL context initialization failed");
        const auto dir = std::filesystem::temp_directory_path() / "prism-texcoord-index-class";
        std::filesystem::create_directories(dir);
        prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                         prism::RendererOptions::FromEnvironment().CacheRoot()};
        auto compile = [&](int index, char tag) {
            const auto path = dir / (std::string("index_") + std::to_string(index) + tag + ".mtlx");
            { std::ofstream out(path); out << Document(index); }
            auto material = std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, settings);
            require(material->is_valid(), "compile failed: " + path.string());
            return material;
        };
        auto zero = compile(0, 'a');
        auto one = compile(1, 'a');
        auto two = compile(2, 'a');
        auto oneAgain = compile(1, 'b');
        auto program = [](MDLMaterial const& m) {
            require(m.get_target_code().program != nullptr, "no program");
            return m.get_target_code().program;
        };
        int failures = 0;
        auto check = [&](bool ok, const char* what) {
            if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
        };
        check(program(*zero)->texture_spaces == 1, "index 0 reads one set");
        check(program(*one)->texture_spaces == 2, "index 1 reads two sets");
        check(program(*two)->texture_spaces == 3, "index 2 reads three sets");
        check(program(*zero)->class_key != program(*one)->class_key, "index 0 and 1 have one class key");
        check(program(*one)->class_key != program(*two)->class_key, "index 1 and 2 have one class key");
        check(program(*zero)->class_key != program(*two)->class_key, "index 0 and 2 have one class key");
        check(program(*one)->class_key == program(*oneAgain)->class_key, "equal indices have different class keys");
        check(program(*one)->texture_spaces == program(*oneAgain)->texture_spaces, "equal indices differ in count");

        // Materials reading different primvars by name are different GPU
        // programs: the code names the primvar by a string index, the same for
        // both, so the GPU's merge of equal programs must keep them apart.
        std::vector<std::unique_ptr<MDLMaterial>> named;
        for (auto const& [name, tag] : {std::pair{"st1", 'a'}, std::pair{"st_2", 'a'}, std::pair{"st1", 'b'}}) {
            const auto path = dir / (std::string("primvar_") + name + tag + ".mtlx");
            { std::ofstream out(path); out << PrimvarDocument(name); }
            named.push_back(std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, settings));
            require(named.back()->is_valid(), "compile failed: " + path.string());
        }
        std::vector<Material const*> list;
        for (auto const& m : named) list.push_back(m.get());
        const auto programs = prism::device::gpu::ProgramCodes(list);
        require(programs.size() == 3 && programs[0] && programs[1] && programs[2] && programs[0]->success &&
                    programs[1]->success && programs[2]->success, "GPU programs");
        check(programs[0]->digest != programs[1]->digest, "primvars st1 and st_2 share one GPU program");
        check(programs[0]->digest == programs[2]->digest, "equal primvar names have different GPU programs");
        if (failures) return 1;
        std::cout << "texcoord index classes ok\n";
        return 0;
    } catch (std::exception const& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
