#pragma once

// The material pipeline: how a MaterialX document becomes a scene material.
// The stages (document loading and repair, MDL generation, class compile,
// GPU translation beside the native JIT) run in MDLMaterial's constructor.

#include "core/internal_export.h"
#include "material/mdl/mdl_material.h"

#include <memory>
#include <string>
#include <vector>

namespace prism::material {

// A material compiled from a document, with MDLMaterial's arguments.
PRISM_INTERNAL_API std::shared_ptr<MDLMaterial> CompileMaterial(
    const std::string& mtlxPath, mdl::Context& context, const std::string& librariesPath,
    const std::string& mdlPath, const prism::MaterialSettings& settings, const std::string& materialName = "",
    MDLMaterial::CompilationTimings* timings = nullptr, const MDLMaterial::CompileSelector& select = {},
    const std::string& logLabel = "", const std::vector<prism::MaterialOutputDesc>& outputs = {},
    const std::vector<prism::MaterialOutputDesc>& sceneOutputs = {});

} // namespace prism::material
