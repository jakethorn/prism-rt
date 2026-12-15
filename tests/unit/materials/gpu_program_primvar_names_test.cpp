// MDL materials that differ only in a string constant, here the name of the
// primvar a geompropvalue reads, generate identical code (the name is a string
// index). They must not share one GPU program: the program's string table
// names the primvar, so a merged program would read the first material's.
#include "device/gpu/program_set_code.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

// A material whose base colour is the float primvar `name`.
std::string Document(std::string const& name)
{
    return "<?xml version=\"1.0\"?>\n<materialx version=\"1.39\">\n"
           "  <geompropvalue name=\"Value\" type=\"float\">\n"
           "    <input name=\"geomprop\" type=\"string\" value=\"" + name + "\" />\n"
           "  </geompropvalue>\n"
           "  <convert name=\"Color\" type=\"color3\">\n"
           "    <input name=\"in\" type=\"float\" nodename=\"Value\" />\n"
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
        const auto dir = std::filesystem::temp_directory_path() / "prism-gpu-program-primvar-names";
        std::filesystem::create_directories(dir);
        prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                         prism::RendererOptions::FromEnvironment().CacheRoot()};
        std::vector<std::unique_ptr<MDLMaterial>> materials;
        for (auto const& [name, tag] : {std::pair{"amount", 'a'}, std::pair{"weight", 'a'}, std::pair{"amount", 'b'}}) {
            const auto path = dir / (std::string(name) + tag + ".mtlx");
            { std::ofstream out(path); out << Document(name); }
            materials.push_back(std::make_unique<MDLMaterial>(path.string(), context, libraries, mdlPath, settings));
            require(materials.back()->is_valid(), "compile failed: " + path.string());
        }
        std::vector<Material const*> list;
        for (auto const& m : materials) list.push_back(m.get());
        const auto programs = prism::device::gpu::ProgramCodes(list);
        require(programs.size() == 3 && programs[0] && programs[1] && programs[2] && programs[0]->success &&
                    programs[1]->success && programs[2]->success, "GPU programs");
        int failures = 0;
        if (programs[0]->digest == programs[1]->digest) {
            std::cerr << "FAIL: different primvar names share one GPU program\n";
            ++failures;
        }
        if (programs[0]->digest != programs[2]->digest) {
            std::cerr << "FAIL: equal primvar names have different GPU programs\n";
            ++failures;
        }
        return failures ? 1 : 0;
    } catch (std::exception const& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
