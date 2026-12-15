#pragma once

// Whether a captured material network can read the surface's tangent frame:
// the USD front ends' side of the check in tangent_rules.h (see there for the
// rules and why they read the network instead of the compiled code).

#include "captured_material.h"
#include "tangent_rules.h"

#include <pxr/base/gf/vec2d.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/vt/value.h>

#include <string>
#include <vector>

namespace prism::materialx {

namespace tangent_frame_detail {

inline tangent::Value ValueOf(PXR_NS::VtValue const& value)
{
    tangent::Value out;
    out.kind = tangent::Value::Kind::Other;
    if (value.IsHolding<float>()) out = {tangent::Value::Kind::Scalar, double(value.UncheckedGet<float>()), 0.0};
    else if (value.IsHolding<double>()) out = {tangent::Value::Kind::Scalar, value.UncheckedGet<double>(), 0.0};
    else if (value.IsHolding<int>()) out = {tangent::Value::Kind::Scalar, double(value.UncheckedGet<int>()), 0.0};
    else if (value.IsHolding<PXR_NS::GfVec2f>()) {
        auto const& v = value.UncheckedGet<PXR_NS::GfVec2f>();
        out = {tangent::Value::Kind::Vec2, double(v[0]), double(v[1])};
    } else if (value.IsHolding<PXR_NS::GfVec2d>()) {
        auto const& v = value.UncheckedGet<PXR_NS::GfVec2d>();
        out = {tangent::Value::Kind::Vec2, v[0], v[1]};
    }
    return out;
}

} // namespace tangent_frame_detail

// True when no material path of `graph` can read the tangent frame; `why`
// (optional) names the first thing that may.
inline bool TangentFrameFree(CapturedMaterialGraph const& graph, std::string* why = nullptr)
{
    std::vector<tangent::Node> nodes;
    nodes.reserve(graph.nodes.size());
    for (CapturedNode const& node : graph.nodes) {
        tangent::Node out;
        out.type = node.type.GetString();
        for (auto const& connection : node.connections) {
            if (connection.connections.empty()) continue;
            out.inputs.push_back({connection.input.GetString(), true, {}});
        }
        for (auto const& parameter : node.parameters)
            out.inputs.push_back({parameter.name.GetString(), false, tangent_frame_detail::ValueOf(parameter.data.value)});
        nodes.push_back(std::move(out));
    }
    return tangent::Free(nodes, why);
}

} // namespace prism::materialx
