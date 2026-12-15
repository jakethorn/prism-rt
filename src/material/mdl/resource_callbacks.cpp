// The resource requirements of a class's arguments (src/material/mdl/resource_callbacks.h).

#include "resource_callbacks.h"

namespace mdl {

namespace detail {

void CaptureResources(const mi::neuraylib::IValue* value,
    mi::neuraylib::IValue_factory* factory, ResourceRequirements& result)
{
    if (!value) return;
    mi::base::Handle<const mi::neuraylib::IValue_resource> resource(
        value->get_interface<mi::neuraylib::IValue_resource>());
    if (resource) {
        result.arguments.push_back(resource);
        mi::base::Handle<const mi::IString> text(factory->dump(value, nullptr));
        const std::string item = text ? text->get_c_str() : "";
        result.signature += std::to_string(item.size()) + ":" + item;
        mi::base::Handle<const mi::neuraylib::IValue_texture> texture(
            value->get_interface<mi::neuraylib::IValue_texture>());
        if (texture) {
            mi::base::Handle<const mi::neuraylib::IType_texture> type(texture->get_type());
            const char* selector = texture->get_selector();
            if (!type) {
                result.unsupported = "texture argument has no texture type";
                return;
            }
            result.capabilities += ":texture:" + std::to_string(type->get_shape());
            result.capabilities += selector && *selector ? ":selector" : ":plain";
            if (selector && *selector) result.unsupported = "texture selectors require SDK resource handler";
            if (type->get_shape() != mi::neuraylib::IType_texture::TS_2D)
                result.unsupported = "authored non-2D texture requires SDK resource handler";
        } else {
            result.capabilities += ":resource:" + std::to_string(value->get_kind());
            result.unsupported = "light profile or measured BSDF requires SDK resource handler";
        }
        return;
    }
    // String table indices are fixed by the program as well.
    if (value->get_kind() == mi::neuraylib::IValue::VK_STRING) {
        mi::base::Handle<const mi::IString> text(factory->dump(value, nullptr));
        const std::string item = text ? text->get_c_str() : "";
        result.signature += std::to_string(item.size()) + ":" + item;
        // Unlike texture arguments, native string constants cannot be
        // appended by the custom runtime. Make the ordered string table part
        // of the program interface so a changed value never reaches the
        // rejection path after a cache hit (which would also bypass the
        // singleflight owner for the replacement program).
        result.capabilities += ":string:" + std::to_string(item.size()) + ":" + item;
    }
    mi::base::Handle<const mi::neuraylib::IValue_compound> compound(
        value->get_interface<mi::neuraylib::IValue_compound>());
    if (compound) for (mi::Size i=0; i<compound->get_size(); ++i) {
        mi::base::Handle<const mi::neuraylib::IValue> child(compound->get_value(i));
        CaptureResources(child.get(), factory, result);
    }
}

// Only target-layout limitations are reusable across bindings. Failures while
// opening or preparing an argument resource are value-specific and must never
// force later bindings of the same class onto the SDK handler.
bool IsProgramCapabilityFailure(std::string_view reason)
{
    return reason.starts_with("unsupported texture shape") ||
        reason.starts_with("light-profile resource") ||
        reason.starts_with("measured-BSDF resource") ||
        reason.starts_with("BSDF data resource");
}

} // namespace detail

} // namespace mdl
