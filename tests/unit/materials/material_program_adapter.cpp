// MdlProgramCode as MaterialProgram: identity, backend and form, payload,
// resources and traits carried over.

#include "device/gpu/material_program_adapter.h"
#include "material/program/material_program.h"

#include <iostream>
#include <string>

namespace {

int gFailures = 0;

void check(bool condition, std::string const& message)
{
    if (condition) return;
    ++gFailures;
    std::cerr << "FAIL: " << message << "\n";
}

using prism::device::gpu::MdlProgramCode;
namespace material = prism::material;

MdlProgramCode MdlProgram()
{
    MdlProgramCode code;
    code.success = true;
    code.code = "float4 prism_p_init() { return 0; }\nvoid prism_mdl_dispatch() {}\n";
    code.targetCodeBytes = code.code.find('\n') + 1;
    code.digest = "0123456789abcdef0123456789abcdef42";
    code.roData = {char(1), char(2), char(0x80)};
    code.stringConstants = {"", "uv0"};
    MdlProgramCode::Texture image;
    image.image = true;
    image.name = "/tile.png";
    MdlProgramCode::Texture table;
    table.image = false;
    table.values = std::make_shared<const std::vector<float>>(std::vector<float>(2 * 3 * 4 * 1, 0.5f));
    table.width = 2;
    table.height = 3;
    table.depth = 4;
    table.components = 1;
    code.textures = {image, table};
    code.classKey = "class-key";
    code.fromDisk = true;
    code.mediumScattering = false;
    return code;
}

void testKeys()
{
    check(material::ProgramKeyOf("a") == material::ProgramKeyOf("a"), "equal texts give equal keys");
    check(material::ProgramKeyOf("a") != material::ProgramKeyOf("b"), "different texts give different keys");
    check(material::ProgramKeyOf("") != material::ProgramKeyOf(std::string(1, '\0')), "the length counts");
}

void testMdl()
{
    const MdlProgramCode code = MdlProgram();
    auto layout = std::make_shared<material::ArgumentLayout>();
    layout->fields.push_back({"scale", 0, 4, material::ArgumentKind::Float, 0, 0});
    layout->blockSize = 4;
    layout->digest = material::ComputeDigest(*layout);
    auto program = prism::device::gpu::ToMaterialProgram(code, layout);
    if (!program) {
        check(false, "an MDL program converts");
        return;
    }
    check(program->key == material::ProgramKeyOf(code.digest), "key from the digest");
    check(program->backend == material::Backend::Mdl, "MDL backend");
    check(program->form == material::ProgramForm::HlslSource, "HLSL source form");
    check(program->payload.code == code.code && program->payload.targetCodeBytes == code.targetCodeBytes,
          "HLSL payload");
    check(program->resources.roData.size() == 3 && program->resources.roData[2] == std::byte(0x80), "read-only data");
    check(program->resources.stringConstants == code.stringConstants, "string constants");
    check(program->resources.textures.size() == 2, "textures in order");
    if (program->resources.textures.size() == 2) {
        auto const& image = program->resources.textures[0];
        auto const& table = program->resources.textures[1];
        check(image.image && image.name == "/tile.png" && !image.table, "image texture");
        check(!table.image && table.table && table.table->values == code.textures[1].values &&
                  table.table->width == 2 && table.table->height == 3 && table.table->depth == 4 &&
                  table.table->components == 1,
              "BSDF table texture");
    }
    check(program->arguments == layout, "argument layout attached");
    check(program->classKey == "class-key" && program->fromDisk, "class key and origin");
    check(program->traits.images, "images trait");
    check(!program->traits.medium && !program->traits.mediumScattering, "no medium without volume entries");
    check(program->traits.kernelBytesEstimate > 0, "kernel size estimate");

    MdlProgramCode failed;
    check(prism::device::gpu::ToMaterialProgram(failed) == nullptr, "a failed program does not convert");
}

} // namespace

int main()
{
    testKeys();
    testMdl();
    if (gFailures) {
        std::cerr << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "material program adapter: ok\n";
    return 0;
}
