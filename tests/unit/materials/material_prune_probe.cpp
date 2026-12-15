// Developer tool: compiles MaterialX documents as the renderer does and prints
// per document the compile stage times, the class parameters and the size of
// the generated GPU code (the MDL HLSL translation only; no device opens).
//   prism_material_prune_probe <class|fold> <file.mtlx>...
// class: every class parameter is a runtime argument (the SDK path);
// fold: every non-resource parameter is folded (a USD material compiled alone).
// PRISM_MDL_DAG_STATS=1 adds the distribution functions of each compiled body.
#include "device/gpu/program_set_code.h"
#include "material/mdl/context.h"
#include "material/mdl/mdl_material.h"
#include "renderer/renderer_options.h"

#include <cstdlib>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "usage: prism_material_prune_probe <class|fold> <file.mtlx>...\n";
        return 2;
    }
    const std::string mode = argv[1];
    if (mode != "class" && mode != "fold") {
        std::cerr << "mode must be class or fold\n";
        return 2;
    }
    const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH");
    const char* mdlPath = std::getenv("PRISM_MATERIALX_MDL");
    if (!libraries || !*libraries || !mdlPath || !*mdlPath) {
        std::cerr << "PRISM_MATERIALX_LIBRARY_PATH and PRISM_MATERIALX_MDL must be set\n";
        return 2;
    }
    mdl::Context context;
    if (!context.is_valid()) return 1;
    const prism::MaterialSettings settings{prism::color::ColorManagement::Create({}),
                                           prism::RendererOptions::FromEnvironment().CacheRoot()};
    MDLMaterial::CompileSelector select;
    if (mode == "fold") select = [](const GeneratedMDL&) {
        mdl::CompileSpecification specification;
        specification.foldParameters = true;
        specification.shareProgram = false;
        return specification;
    };
    std::vector<std::unique_ptr<MDLMaterial>> materials;
    for (int i = 2; i < argc; ++i) {
        MDLMaterial::CompilationTimings timings;
        auto material = std::make_unique<MDLMaterial>(argv[i], context, libraries, mdlPath, settings, "", &timings,
                                                      select);
        if (!material->is_valid()) {
            std::cout << std::format("[Probe] {} invalid\n", argv[i]);
            continue;
        }
        std::vector<Material const*> list{material.get()};
        const auto programs = prism::device::gpu::ProgramCodes(list);
        const size_t hlsl = !programs.empty() && programs[0] && programs[0]->success ? programs[0]->targetCodeBytes : 0;
        std::cout << std::format("[Probe] {} mode={} uniforms={} load_ms={:.1f} generate_ms={:.1f} class_ms={:.1f} "
                                 "jit_ms={:.1f} hlsl_bytes={}\n",
                                 argv[i], mode, material->get_generated_uniforms().size(), timings.loadSeconds * 1e3,
                                 (timings.generationSeconds - timings.loadSeconds) * 1e3,
                                 timings.classCompilationSeconds * 1e3, timings.nativeJitSeconds * 1e3, hlsl);
        materials.push_back(std::move(material));
    }
    return 0;
}
