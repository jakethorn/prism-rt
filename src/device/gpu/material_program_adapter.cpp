#include "device/gpu/material_program_adapter.h"

#include "device/gpu/link_unit.h"

namespace prism::device::gpu {

namespace {

prism::material::ProgramTraits TraitsOf(MdlProgramCode const& program)
{
    prism::material::ProgramTraits traits;
    traits.medium = ProgramUsesMedium(program);
    traits.mediumScattering = ProgramUsesScattering(program);
    traits.images = ProgramUsesImages(program);
    traits.textureSpaces = program.textureSpaces;
    // As the compute-kernel threshold measures it: a link unit of this program alone.
    LinkUnitEstimate estimate;
    estimate.add(program);
    traits.kernelBytesEstimate = estimate.bytes();
    return traits;
}

} // namespace

std::shared_ptr<const prism::material::MaterialProgram> ToMaterialProgram(
    MdlProgramCode const& program, std::shared_ptr<const prism::material::ArgumentLayout> arguments)
{
    if (!program.success) return nullptr;
    auto result = std::make_shared<prism::material::MaterialProgram>();
    result->key = prism::material::ProgramKeyOf(program.digest);
    result->form = program.form;
    result->traits = TraitsOf(program);
    result->payload = prism::material::HlslPayload{program.code, program.targetCodeBytes};
    for (auto const& texture : program.textures) {
        prism::material::ProgramResources::Texture entry;
        entry.image = texture.image;
        entry.name = texture.name;
        if (!texture.image) {
            auto table = std::make_shared<prism::material::BsdfTable>();
            table->values = texture.values;
            table->width = texture.width;
            table->height = texture.height;
            table->depth = texture.depth;
            table->components = texture.components;
            entry.table = std::move(table);
        }
        result->resources.textures.push_back(std::move(entry));
    }
    result->resources.roData.resize(program.roData.size());
    for (size_t i = 0; i < program.roData.size(); ++i) result->resources.roData[i] = std::byte(program.roData[i]);
    result->resources.stringConstants = program.stringConstants;
    result->arguments = std::move(arguments);
    result->classKey = program.classKey;
    result->fromDisk = program.fromDisk;
    return result;
}

} // namespace prism::device::gpu
