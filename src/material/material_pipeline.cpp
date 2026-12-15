// The material pipeline (material_pipeline.h).

#include "material/material_pipeline.h"

namespace prism::material {

std::shared_ptr<MDLMaterial> CompileMaterial(const std::string& mtlxPath, mdl::Context& context,
                                             const std::string& librariesPath, const std::string& mdlPath,
                                             const prism::MaterialSettings& settings, const std::string& materialName,
                                             MDLMaterial::CompilationTimings* timings,
                                             const MDLMaterial::CompileSelector& select, const std::string& logLabel,
                                             const std::vector<prism::MaterialOutputDesc>& outputs,
                                             const std::vector<prism::MaterialOutputDesc>& sceneOutputs)
{
    return std::make_shared<MDLMaterial>(mtlxPath, context, librariesPath, mdlPath, settings, materialName, timings,
                                         select, logLabel, outputs, sceneOutputs);
}

} // namespace prism::material
