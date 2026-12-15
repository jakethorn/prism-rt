// The argument layout the MDL class compile emits (mdl::CompiledProgram::arguments)
// against the native argument block: one class parameter per value kind, each
// field's offset, size and kind as the SDK's layout reports them, the default
// values read back at the field offsets, and a bound override written through
// the SDK read back at its field.

#include "material/mdl/backend_compiler.h"
#include "material/mdl/context.h"
#include "material/mdl/material_compiler.h"
#include "material/materialx/mdl_generator.h"
#include "material/program/argument_layout.h"

#include <mi/mdl_sdk.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {

using prism::material::ArgumentField;
using prism::material::ArgumentKind;
using prism::material::ArgumentLayout;

int gFailures = 0;

void check(bool condition, std::string const& message)
{
    if (condition) return;
    ++gFailures;
    std::cerr << "FAIL: " << message << "\n";
}

void require(bool condition, std::string const& message)
{
    if (!condition) throw std::runtime_error(message);
}

struct ScratchDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("prism-mdl-arguments-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ScratchDirectory() { std::filesystem::create_directories(path); }
    ~ScratchDirectory() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};

// Every value kind a class parameter can have (strings are folded by the
// class compile, so a string argument is not expected).
GeneratedMDL fixture()
{
    GeneratedMDL generated;
    generated.module_name = "::argument_layout_fixture";
    generated.texture_paths = {"/tile.ppm"};
    generated.success = true;
    generated.mdl_source = R"(mdl 1.7;
import ::df::*;
import ::tex::*;
import ::state::*;

export enum layout_mode { mode_a = 0, mode_b = 1, mode_c = 7 };
export struct layout_pair { color a; float w; int n; bool on; };

export material main(
    bool flag = true,
    int count = 3,
    layout_mode choice = mode_c,
    float scale = 0.25,
    double precise = 0.5d,
    float2 offset2 = float2(0.125, 0.375),
    float3 dir = float3(0.5, 0.25, 0.75),
    float4 quad = float4(0.1, 0.2, 0.3, 0.4),
    color base = color(0.2, 0.4, 0.6),
    float3x3 basis = float3x3(0.11, 0.12, 0.13, 0.21, 0.22, 0.23, 0.31, 0.32, 0.33),
    float[3] weights = float[](0.05, 0.15, 0.35),
    layout_pair pair = layout_pair(color(0.3, 0.5, 0.7), 0.6, 5, true),
    uniform texture_2d image = texture_2d("/tile.ppm")
) = let {
    float3 turned = basis * dir;
    float k = (flag ? 1.0 : 0.5) * float(count) * scale * float(precise) + offset2.x + offset2.y + dir.z +
              quad.x + quad.w + turned.x + (choice == mode_c ? 0.1 : 0.2) + weights[0] + weights[2] + pair.w +
              float(pair.n) + (pair.on ? 0.3 : 0.0);
    color texel = tex::lookup_color(image, float2(state::texture_coordinate(0).x, state::texture_coordinate(0).y));
} in material(
    surface: material_surface(scattering: df::diffuse_reflection_bsdf(tint: base * pair.a * texel * k)));
)";
    return generated;
}

void writeTexture(std::filesystem::path const& path)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    require(bool(file), "cannot create texture fixture");
    file << "P6\n2 2\n255\n";
    const unsigned char rgb[3]{200, 100, 50};
    for (int i = 0; i != 4; ++i) file.write(reinterpret_cast<char const*>(rgb), 3);
}

mi::neuraylib::IValue::Kind NativeKind(ArgumentKind kind)
{
    using V = mi::neuraylib::IValue;
    switch (kind) {
    case ArgumentKind::Bool: return V::VK_BOOL;
    case ArgumentKind::Int: return V::VK_INT;
    case ArgumentKind::Enum: return V::VK_ENUM;
    case ArgumentKind::Float: return V::VK_FLOAT;
    case ArgumentKind::Double: return V::VK_DOUBLE;
    case ArgumentKind::String: return V::VK_STRING;
    case ArgumentKind::Vector: return V::VK_VECTOR;
    case ArgumentKind::Matrix: return V::VK_MATRIX;
    case ArgumentKind::Color: return V::VK_COLOR;
    case ArgumentKind::Array: return V::VK_ARRAY;
    case ArgumentKind::Struct: return V::VK_STRUCT;
    case ArgumentKind::Texture: return V::VK_TEXTURE;
    case ArgumentKind::LightProfile: return V::VK_LIGHT_PROFILE;
    case ArgumentKind::BsdfMeasurement: return V::VK_BSDF_MEASUREMENT;
    default: return V::VK_INVALID_DF;
    }
}

// The native layout state of a field path ("name" or "name.i.j"), walked
// independently of the emitted layout.
bool NativeState(mi::neuraylib::ITarget_value_layout const* layout, mdl::CompiledProgram const& program,
                 std::string const& path, mi::neuraylib::Target_value_layout_state* state)
{
    const size_t dot = path.find('.');
    const std::string name = path.substr(0, dot);
    size_t p = 0;
    while (p < program.parameters.size() && program.parameters[p].name != name) ++p;
    if (p == program.parameters.size()) return false;
    *state = layout->get_nested_state(p);
    size_t at = dot;
    while (at != std::string::npos) {
        const size_t next = path.find('.', at + 1);
        const size_t index = std::stoul(path.substr(at + 1, next == std::string::npos ? std::string::npos
                                                                                       : next - at - 1));
        *state = layout->get_nested_state(index, *state);
        at = next;
    }
    return true;
}

template <class T>
T Read(char const* block, ArgumentField const& field)
{
    T value{};
    std::memcpy(&value, block + field.offset, sizeof(T));
    return value;
}

bool Near(double a, double b) { return std::abs(a - b) < 1e-6; }

void checkLayout(mdl::CompiledProgram const& program, char const* block, size_t blockSize)
{
    require(bool(program.arguments), "the class compile emitted no argument layout");
    ArgumentLayout const& layout = *program.arguments;
    mi::base::Handle<mi::neuraylib::ITarget_value_layout const> native(
        program.target_code->get_argument_block_layout(0));
    require(bool(native), "no native argument layout");

    check(layout.blockSize == native->get_size(), "block size differs from the native layout");
    check(layout.blockSize == blockSize, "block size differs from the argument block");
    check(layout.parameterCount() == program.parameters.size(), "one top-level field per class parameter");
    check(layout.digest == prism::material::ComputeDigest(layout), "digest is the layout's");
    auto again = mdl::MakeArgumentLayout(native.get(), program.parameters);
    check(again && again->digest == layout.digest, "the emission is deterministic");

    // Every field, against the native layout at the same path.
    std::map<ArgumentKind, int> kinds;
    for (auto const& field : layout.fields) {
        ++kinds[field.kind];
        mi::neuraylib::Target_value_layout_state state;
        if (!NativeState(native.get(), program, field.path, &state)) {
            check(false, "no native state for " + field.path);
            continue;
        }
        mi::neuraylib::IValue::Kind kind;
        mi::Size size = 0;
        const mi::Size offset = native->get_layout(kind, size, state);
        check(offset == field.offset, field.path + ": offset " + std::to_string(field.offset) + " native " +
                                          std::to_string(offset));
        check(size == field.size, field.path + ": size " + std::to_string(field.size) + " native " +
                                      std::to_string(size));
        check(kind == NativeKind(field.kind),
              field.path + ": kind " + prism::material::ArgumentKindName(field.kind));
        check(field.offset + field.size <= layout.blockSize, field.path + ": outside the block");
        if (prism::material::IsCompound(field.kind))
            check(field.elements == native->get_num_elements(state), field.path + ": element count");
        check(layout.find(field.path) == &field, field.path + ": find");
    }
    for (ArgumentKind kind : {ArgumentKind::Bool, ArgumentKind::Int, ArgumentKind::Enum, ArgumentKind::Float,
                              ArgumentKind::Double, ArgumentKind::Vector, ArgumentKind::Matrix, ArgumentKind::Color,
                              ArgumentKind::Array, ArgumentKind::Struct, ArgumentKind::Texture})
        check(kinds[kind] > 0, std::string("no field of kind ") + prism::material::ArgumentKindName(kind));

    // The defaults at the emitted offsets, one per kind.
    auto field = [&](std::string const& path) -> ArgumentField const& {
        ArgumentField const* found = layout.find(path);
        require(found != nullptr, "no field " + path);
        return *found;
    };
    auto expect = [&](std::string const& path, ArgumentKind kind, uint32_t size) {
        ArgumentField const& f = field(path);
        check(f.kind == kind && f.size == size,
              path + ": expected " + prism::material::ArgumentKindName(kind) + " of " + std::to_string(size));
    };
    expect("flag", ArgumentKind::Bool, 1);
    check(Read<bool>(block, field("flag")) == true, "flag value");
    expect("count", ArgumentKind::Int, 4);
    check(Read<int32_t>(block, field("count")) == 3, "count value");
    expect("choice", ArgumentKind::Enum, 4);
    check(Read<int32_t>(block, field("choice")) == 7, "choice value");
    expect("scale", ArgumentKind::Float, 4);
    check(Read<float>(block, field("scale")) == 0.25f, "scale value");
    expect("precise", ArgumentKind::Double, 8);
    check(Read<double>(block, field("precise")) == 0.5, "precise value");
    expect("offset2", ArgumentKind::Vector, 8);
    check(Read<float>(block, field("offset2.1")) == 0.375f, "offset2.y value");
    expect("dir", ArgumentKind::Vector, 12);
    check(Read<float>(block, field("dir.2")) == 0.75f, "dir.z value");
    expect("quad", ArgumentKind::Vector, 16);
    check(Near(Read<float>(block, field("quad.3")), 0.4f), "quad.w value");
    expect("base", ArgumentKind::Color, 12);
    check(Near(Read<float>(block, field("base.1")), 0.4f), "base.g value");
    // Matrix columns are float3 vectors aligned to 16 bytes.
    expect("basis", ArgumentKind::Matrix, 48);
    expect("basis.1", ArgumentKind::Vector, 12);
    check(Near(Read<float>(block, field("basis.1.2")), 0.23f), "basis column 1 row 2 value");
    check(Near(Read<float>(block, field("basis.2.0")), 0.31f), "basis column 2 row 0 value");
    expect("weights", ArgumentKind::Array, 12);
    check(Near(Read<float>(block, field("weights.2")), 0.35f), "weights[2] value");
    check(field("pair").kind == ArgumentKind::Struct && field("pair").elements == 4, "pair struct");
    expect("pair.0", ArgumentKind::Color, 12);
    check(Near(Read<float>(block, field("pair.0.2")), 0.7f), "pair.a.b value");
    check(Near(Read<float>(block, field("pair.1")), 0.6f), "pair.w value");
    check(Read<int32_t>(block, field("pair.2")) == 5, "pair.n value");
    check(Read<bool>(block, field("pair.3")) == true, "pair.on value");
    expect("image", ArgumentKind::Texture, 4);
    check(Read<uint32_t>(block, field("image")) != 0, "image holds a valid texture index");

    // The layout's own operations.
    check(prism::material::ElementPath("basis", 1) == "basis.1", "element path");
    check(layout.find("missing") == nullptr, "find of a missing path");
    ArgumentLayout moved = layout;
    moved.fields[1].offset += 4;
    check(prism::material::ComputeDigest(moved) != layout.digest, "digest follows offsets");
}

} // namespace

int main()
{
    try {
        ScratchDirectory scratch;
        writeTexture(scratch.path / "tile.ppm");
        mdl::Context context;
        require(context.is_valid(), "cannot initialize MDL SDK: " + context.get_error());
        std::string mdlLibraries;
        if (const char* configured = std::getenv("PRISM_MATERIALX_MDL"); configured && *configured)
            mdlLibraries = configured;
        else if (const char* libraries = std::getenv("PRISM_MATERIALX_LIBRARY_PATH"); libraries && *libraries)
            mdlLibraries = (std::filesystem::path(libraries) / "mdl").string();
        {
            mdl::MaterialCompiler compiler(context, mdlLibraries);
            mdl::CompiledMaterial compiled = compiler.compile(fixture(), (scratch.path / "fixture.mtlx").string(), {});
            require(compiled.success, "material compile failed: " + compiled.error_message);
            mdl::BackendCompiler backend(context);
            mdl::TargetCode target = backend.generate_target_code(compiled);
            require(target.success, "native target failed: " + target.error_message);
            compiled.release();
            require(target.argument_data() != nullptr, "no argument block");
            checkLayout(*target.program, target.argument_data()->get_data(), target.argument_data()->get_size());

            // An override written by the SDK lands at the emitted offset.
            {
                mi::base::Handle<mi::neuraylib::IScope> scope(context.get_database()->get_global_scope());
                mi::base::Handle<mi::neuraylib::ITransaction> transaction(scope->create_transaction());
                mi::base::Handle<mi::neuraylib::IValue_factory> factory(
                    context.get_factory()->create_value_factory(transaction.get()));
                mi::base::Handle<mi::neuraylib::IValue_list> overrides(factory->create_value_list());
                mi::base::Handle<mi::neuraylib::IValue_float> scale(factory->create_float(0.875f));
                mi::base::Handle<mi::neuraylib::IValue_int> count(factory->create_int(-11));
                require(overrides->add_value("scale", scale.get()) == 0 &&
                            overrides->add_value("count", count.get()) == 0,
                        "cannot create argument overrides");
                mdl::TargetCode bound = backend.bind_arguments(target, overrides.get(), transaction.get());
                transaction->commit();
                require(bound.success, "binding failed: " + bound.error_message);
                check(bound.program == target.program, "a binding shares its program and layout");
                char const* data = bound.argument_data()->get_data();
                ArgumentLayout const& layout = *bound.program->arguments;
                check(Read<float>(data, *layout.find("scale")) == 0.875f, "bound scale at its offset");
                check(Read<int32_t>(data, *layout.find("count")) == -11, "bound count at its offset");
                check(Read<float>(data, *layout.find("dir.2")) == 0.75f, "unbound dir.z kept");
            }
        }
        mdl::ClearTargetCodeCache(&context);
    } catch (std::exception const& error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
    if (gFailures) {
        std::cerr << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "mdl argument layout: ok\n";
    return 0;
}
