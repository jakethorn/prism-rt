#pragma once

// What a GPU device offers the material planner, filled once per device.

#include "material/program/material_program.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace prism::material {

// A set of program backends.
class BackendSet {
public:
    constexpr BackendSet() = default;
    constexpr BackendSet(std::initializer_list<Backend> backends)
    {
        for (Backend backend : backends) insert(backend);
    }
    constexpr bool contains(Backend backend) const { return (m_bits >> unsigned(backend)) & 1u; }
    constexpr void insert(Backend backend) { m_bits = uint8_t(m_bits | (1u << unsigned(backend))); }
    constexpr BackendSet& operator|=(BackendSet other)
    {
        m_bits = uint8_t(m_bits | other.m_bits);
        return *this;
    }
    constexpr bool operator==(BackendSet const&) const = default;

private:
    uint8_t m_bits = 0;
};

struct DeviceMaterialCaps {
    std::string device;               // "vulkan", "metal"
    bool computeKernel = true;        // one kernel with every program of a set
    bool callables = false;           // callable shaders, one per program (ray tracing pipelines)
    BackendSet backends{Backend::Mdl};// the program backends the device compiles
    size_t kernelThresholdBytes = 0;  // compute kernels above this size take callables
    // The device regroups threads by program before callables run (shader
    // execution reordering in hardware); false keeps sets in the compute
    // kernel below a larger bound (layout_rules.h, CallablesBySize).
    bool reordersCallables = true;
};

} // namespace prism::material
