#pragma once

// Functions the material compiler's source files share (material_compiler.cpp,
// module_names.cpp, parameter_folding.cpp).

#include <mi/mdl_sdk.h>

#include <string>

namespace mdl::detail {

// The calling thread's logger shows "mdl" debug output (PRISM_MDL_VERBOSE).
bool verbose_mdl();

// PRISM_MDL_FOLD (a diagnostic switch): the class parameters every class compile
// folds. Off (the default): what the material's specification asks for. Class:
// none. ZeroOne ("f"): bools, enums and floats that are 0 or 1. ZeroOneColor
// ("fc"): those and colours black or white in every component. All ("i"): every
// parameter but textures. String parameters fold in every mode.
enum class FoldOverride { Off, Class, ZeroOne, ZeroOneColor, All };
FoldOverride fold_override();

// Textures, light profiles and BSDF measurements, also inside compounds.
bool ContainsResource(const mi::neuraylib::IValue* value);
// A value as text, to compare values of one type (floats and colours exactly).
std::string ValueText(const mi::neuraylib::IValue* value, mi::neuraylib::IValue_factory* values);

// A generated module's name made unique per document, material and source.
std::string make_unique_module_name(const std::string& module_name,
                                    const std::string& mtlx_path,
                                    const std::string& mdl_source);

// The module source with its top-level parameter defaults replaced (empty: none found).
std::string canonical_parameter_key(const std::string& source);

// The shared module that resource-free variants of one structural key load.
std::string canonical_module_name(const std::string& structuralKey);

} // namespace mdl::detail
