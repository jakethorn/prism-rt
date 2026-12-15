// The GPU programs of scene materials as devices ask for them
// (material/program/program_producers.h): per material, its MDL program.

#include "material/program/program_producers.h"

#include "material/mdl/gpu/mdl_gpu_programs.h"
#include "material/mdl/mdl_material.h"

#include <tbb/parallel_for.h>

#include <unordered_map>

namespace prism::material {

std::vector<std::shared_ptr<const MdlProgramCode>> ProgramCodes(std::vector<Material const*> const& sceneMaterials)
{
    std::vector<MDLMaterial const*> materials(sceneMaterials.size());
    for (size_t i = 0; i < sceneMaterials.size(); ++i)
        materials[i] = dynamic_cast<MDLMaterial const*>(sceneMaterials[i]);
    std::vector<std::shared_ptr<const MdlProgramCode>> result(materials.size());
    std::vector<mdl::CompiledProgram const*> programs;
    std::unordered_map<mdl::CompiledProgram const*, size_t> index;
    std::vector<size_t> programOf(materials.size(), ~size_t(0));
    for (size_t i = 0; i < materials.size(); ++i) {
        MDLMaterial const* material = materials[i];
        if (!material || !material->is_valid()) continue;
        auto const* program = material->get_target_code().program.get();
        if (!program || program->compiled_material_name.empty() || program->builtin_resources) continue;
        auto [found, inserted] = index.emplace(program, programs.size());
        if (inserted) programs.push_back(program);
        programOf[i] = found->second;
    }
    std::vector<std::shared_ptr<const MdlProgramCode>> codes(programs.size());
    tbb::parallel_for(size_t(0), programs.size(), [&](size_t p) { codes[p] = mdl_gpu::ProgramCodeFor(*programs[p]); });
    for (size_t i = 0; i < materials.size(); ++i)
        if (programOf[i] != ~size_t(0)) result[i] = codes[programOf[i]];
    return result;
}

} // namespace prism::material
