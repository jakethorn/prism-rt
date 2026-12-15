#pragma once

// How BackendCompiler hands resources to the MDL SDK: the resource
// requirements of a class's arguments, the resource callback that maps them
// to the native texture runtime, and an application-owned argument block.

#include "backend_compiler.h"
#include "texture_runtime.h"

#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <mi/base/interface_implement.h>

namespace mdl::detail {

struct ResourceRequirements {
    std::string signature, capabilities, unsupported;
    std::vector<mi::base::Handle<const mi::neuraylib::IValue_resource>> arguments;
};
// Appends the resources and string values of an argument (also inside
// compounds) to `result`: the binding signature, the program capabilities,
// and what the native runtime cannot serve.
void CaptureResources(const mi::neuraylib::IValue* value,
    mi::neuraylib::IValue_factory* factory, ResourceRequirements& result);

// A failure reason that is a limitation of the target layout, not of one binding's values.
bool IsProgramCapabilityFailure(std::string_view reason);

class KnownResourceCallback final : public mi::base::Interface_implement<
    mi::neuraylib::ITarget_resource_callback> {
public:
    KnownResourceCallback(const mi::neuraylib::ITarget_code* code,
                          mi::neuraylib::ITransaction* transaction,
                          std::shared_ptr<NativeTextureRuntime> runtime = {})
        : m_code(code), m_transaction(transaction), m_runtime(std::move(runtime)) {}

    mi::Uint32 get_resource_index(
        const mi::neuraylib::IValue_resource* resource) override {
        auto index=m_code->get_known_resource_index(m_transaction, resource);
        if(index) return index;
        if(!m_runtime) {
            if(resource && resource->get_value()) m_failed=true;
            return 0;
        }
        index=m_runtime->registerTexture(resource,m_transaction);
        if(!index && resource && resource->get_value()) m_failed=true;
        return index;
    }
    mi::Uint32 get_string_index(
        const mi::neuraylib::IValue_string* value) override {
        const char* wanted = value ? value->get_value() : nullptr;
        if (!wanted) return 0;
        for (mi::Size i = 1; i < m_code->get_string_constant_count(); ++i) {
            const char* candidate = m_code->get_string_constant(i);
            if (candidate && std::string_view(candidate) == wanted)
                return static_cast<mi::Uint32>(i);
        }
        if (*wanted) m_failed=true;
        return 0;
    }
    bool failed() const { return m_failed; }
private:
    const mi::neuraylib::ITarget_code* m_code;
    mi::neuraylib::ITransaction* m_transaction;
    std::shared_ptr<NativeTextureRuntime> m_runtime;
    bool m_failed=false;
};

// Keep the argument bytes in an application-owned interface, decoupled from
// the lifetime of the SDK interface returned while compiling this variant.
class OwnedArgumentBlock final : public mi::base::Interface_implement<
    mi::neuraylib::ITarget_argument_block> {
public:
    explicit OwnedArgumentBlock(
        mi::neuraylib::ITarget_argument_block const *source)
        : m_data(source ? source->get_size() : 0)
    {
        if (source && !m_data.empty())
            std::memcpy(m_data.data(), source->get_data(), m_data.size());
    }
    char const *get_data() const override { return m_data.data(); }
    char *get_data() override { return m_data.data(); }
    mi::Size get_size() const override { return m_data.size(); }
    mi::neuraylib::ITarget_argument_block *clone() const override {
        auto *copy = new OwnedArgumentBlock(nullptr);
        copy->m_data = m_data;
        return copy;
    }
private:
    std::vector<char> m_data;
};

} // namespace mdl::detail
