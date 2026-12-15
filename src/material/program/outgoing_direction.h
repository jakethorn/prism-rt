#pragma once

// The outgoing direction of the vertex being shaded (k1 of the MDL BSDF
// functions, unit length, pointing away from the surface towards where the
// path came from), as scene data under this name. The layer-split repair
// (repairs/layer_split.cpp) reads it to choose between a layer and its base
// with a probability that follows the layer's Fresnel curve at k1. Every
// query of one vertex (init, sample, evaluate, pdf) sees the same value. The
// renderers answer it from the ray of the shading state: the CPU's thread
// shading (MDLMaterial), the GPU's generated scene data (gpu_build_mdl_state).
// Outside a path (no ray) the lookup returns its default, zero.
//
// No renderer or MDL includes: the MaterialX repairs include it.

namespace prism {

inline constexpr const char* kOutgoingDirectionName = "prism:outgoing_direction";

} // namespace prism
