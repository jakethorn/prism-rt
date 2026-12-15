// Class parameters folded into the compiled material (PRISM_MDL_COMPILE_MODE),
// and the string parameters always folded for scene data lookups.

#include "material_compiler.h"
#include "material_compiler_internal.h"

#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

namespace mdl {

detail::FoldOverride detail::fold_override() {
    static const FoldOverride mode = [] {
        const char* value = std::getenv("PRISM_MDL_FOLD");
        const std::string_view name = value ? value : "";
        if (name == "class") return FoldOverride::Class;
        if (name == "f") return FoldOverride::ZeroOne;
        if (name == "fc") return FoldOverride::ZeroOneColor;
        if (name == "i") return FoldOverride::All;
        if (!name.empty() && name != "off")
            std::cerr << "[WARN] unknown PRISM_MDL_FOLD value '" << name << "' ignored\n";
        return FoldOverride::Off;
    }();
    return mode;
}

bool detail::ContainsResource(const mi::neuraylib::IValue* value) {
    if (!value) return false;
    mi::base::Handle<const mi::neuraylib::IValue_resource> resource(
        value->get_interface<mi::neuraylib::IValue_resource>());
    if (resource) return true;
    mi::base::Handle<const mi::neuraylib::IValue_compound> compound(
        value->get_interface<mi::neuraylib::IValue_compound>());
    for (mi::Size i = 0; compound && i < compound->get_size(); ++i) {
        mi::base::Handle<const mi::neuraylib::IValue> child(compound->get_value(i));
        if (ContainsResource(child.get())) return true;
    }
    return false;
}

std::string detail::ValueText(const mi::neuraylib::IValue* value, mi::neuraylib::IValue_factory* values) {
    mi::base::Handle<const mi::neuraylib::IValue_float> number(
        value->get_interface<mi::neuraylib::IValue_float>());
    if (number) return std::format("{}", number->get_value());
    mi::base::Handle<const mi::neuraylib::IValue_compound> compound(
        value->get_interface<mi::neuraylib::IValue_compound>());
    if (compound) {
        std::string text = "(";
        for (mi::Size i = 0; i < compound->get_size(); ++i) {
            mi::base::Handle<const mi::neuraylib::IValue> child(compound->get_value(i));
            text += (i ? "," : "") + (child ? ValueText(child.get(), values) : std::string());
        }
        return text + ")";
    }
    mi::base::Handle<const mi::IString> dump(values ? values->dump(value, "", 0) : nullptr);
    return dump ? dump->get_c_str() : "";
}

using namespace detail;

namespace {

bool contains_string(const mi::neuraylib::IValue* value) {
    if (!value) return false;
    if (value->get_kind() == mi::neuraylib::IValue::VK_STRING) return true;
    mi::base::Handle<const mi::neuraylib::IValue_compound> compound(
        value->get_interface<mi::neuraylib::IValue_compound>());
    for (mi::Size i = 0; compound && i < compound->get_size(); ++i) {
        mi::base::Handle<const mi::neuraylib::IValue> child(compound->get_value(i));
        if (contains_string(child.get())) return true;
    }
    return false;
}

} // namespace

void MaterialCompiler::fold_class_parameters(
    mi::neuraylib::ITransaction* transaction,
    const std::string& instance_name,
    const CompileSpecification& specification,
    mi::neuraylib::IMdl_execution_context* context,
    CompiledMaterial& result)
{
    const auto& unfolded = result.compiled_material;
    mi::base::Handle<mi::IDynamic_array> names(
        transaction->create<mi::IDynamic_array>("String[]"));
    if (!unfolded || !names) return;
    std::vector<std::string> folded;
    // "fold_parameters" takes the names the unfolded class compile reports.
    for (mi::Size i = 0; i < unfolded->get_parameter_count(); ++i) {
        const char* name = unfolded->get_parameter_name(i);
        mi::base::Handle<const mi::neuraylib::IValue> value(unfolded->get_argument(i));
        if (!name || ContainsResource(value.get()) ||
            specification.keptUniforms.contains(name))
            continue;
        const FoldOverride mode = fold_override();
        if (mode == FoldOverride::ZeroOne || mode == FoldOverride::ZeroOneColor) {
            // Strings always fold: scene data lookups need their names as constants.
            bool foldable = contains_string(value.get());
            if (!foldable) switch (value ? int(value->get_kind()) : -1) {
            case mi::neuraylib::IValue::VK_BOOL:
            case mi::neuraylib::IValue::VK_ENUM: foldable = true; break;
            case mi::neuraylib::IValue::VK_FLOAT: {
                mi::base::Handle<const mi::neuraylib::IValue_float> f(value->get_interface<mi::neuraylib::IValue_float>());
                foldable = f && (f->get_value() == 0.0f || f->get_value() == 1.0f);
                break;
            }
            case mi::neuraylib::IValue::VK_COLOR: {
                if (mode != FoldOverride::ZeroOneColor) break;
                mi::base::Handle<const mi::neuraylib::IValue_color> c(value->get_interface<mi::neuraylib::IValue_color>());
                if (!c) break;
                float first = 0.0f;
                foldable = true;
                for (mi::Size k = 0; k < c->get_size() && foldable; ++k) {
                    mi::base::Handle<const mi::neuraylib::IValue_float> f(c->get_value(k));
                    const float v = f ? f->get_value() : 0.5f;
                    if (k == 0) first = v;
                    foldable = (v == 0.0f || v == 1.0f) && v == first;
                }
                break;
            }
            default: break;
            }
            if (!foldable) continue;
        }
        mi::base::Handle<mi::IString> entry(transaction->create<mi::IString>("String"));
        if (!entry) return;
        entry->set_c_str(name);
        names->push_back(entry.get());
        folded.push_back(name);
    }
    if (folded.empty()) return;

    context->clear_messages();
    if (context->set_option("fold_parameters", names.get()) != 0 ||
        context->set_option("fold_ternary_on_df", true) != 0 ||
        context->set_option("fold_transparent_layers", true) != 0) {
        std::cerr << "[WARN] Cannot set MDL parameter folding options; keeping class compilation\n";
        print_context_messages(context);
        return;
    }
    mi::base::Handle<const mi::neuraylib::ICompiled_material> compiled(
        compile_instance(transaction, instance_name, context, true));
    if (!compiled) {
        // The unfolded class result is still a correct program for this material.
        std::cerr << "[WARN] Folded class compilation failed; keeping class compilation\n";
        return;
    }
    if (verbose_mdl() || fold_override() != FoldOverride::Off)
        std::cerr << std::format("  Folded {} of {} class parameters; {} remain arguments\n",
            folded.size(), unfolded->get_parameter_count(), compiled->get_parameter_count());
    result.compiled_material = compiled;
    result.folded_parameters = std::move(folded);
}

void MaterialCompiler::fold_string_parameters(
    mi::neuraylib::ITransaction* transaction,
    const std::string& instance_name,
    mi::neuraylib::IMdl_execution_context* context,
    CompiledMaterial& result)
{
    const auto& unfolded = result.compiled_material;
    mi::base::Handle<mi::IDynamic_array> names(
        transaction->create<mi::IDynamic_array>("String[]"));
    if (!unfolded || !names) return;
    mi::Size count = 0;
    for (mi::Size i = 0; i < unfolded->get_parameter_count(); ++i) {
        const char* name = unfolded->get_parameter_name(i);
        mi::base::Handle<const mi::neuraylib::IValue> value(unfolded->get_argument(i));
        if (!name || ContainsResource(value.get()) || !contains_string(value.get()))
            continue;
        mi::base::Handle<mi::IString> entry(transaction->create<mi::IString>("String"));
        if (!entry) return;
        entry->set_c_str(name);
        names->push_back(entry.get());
        ++count;
    }
    if (count == 0) return;

    context->clear_messages();
    if (context->set_option("fold_parameters", names.get()) != 0) {
        std::cerr << "[WARN] Cannot fold MDL string parameters; scene data lookups by "
                     "argument name will return their defaults\n";
        print_context_messages(context);
        return;
    }
    mi::base::Handle<const mi::neuraylib::ICompiled_material> compiled(
        compile_instance(transaction, instance_name, context, true));
    if (!compiled) {
        std::cerr << "[WARN] Folding MDL string parameters failed; scene data lookups by "
                     "argument name will return their defaults\n";
        return;
    }
    if (verbose_mdl())
        std::cout << std::format("  Folded {} string class parameters\n", count);
    result.compiled_material = compiled;
}

} // namespace mdl
