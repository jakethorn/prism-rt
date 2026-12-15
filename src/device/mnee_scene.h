#pragma once

// Whether a scene renders with manifold next-event estimation
// (prism:paths:mnee; shaders/integrator/mnee.h): the CPU device's switch and
// the GPU kernels' PRISM_FEATURE_MNEE.

#include "core/internal_export.h"

#include <array>
#include <vector>

class SceneManager;

namespace prism::device {

struct LightTable;

// Some light of the table MNEE connects to (PathTracer::mneeEligible): a
// sphere, disk or rect light or an emissive triangle, of constant emission
// or of varying emission through a diffuse EDF, untextured and unlinked.
PRISM_INTERNAL_API bool MneeLightsEligible(LightTable const& lights);

// Some enabled placement's material is smooth solid glass
// (Material::smoothGlassIor).
PRISM_INTERNAL_API bool MneeSceneHasGlass(SceneManager const& scene);

// The scene's setting is not off, it has no light or shadow linking, and it
// has smooth glass and a light MNEE connects to. auto and on decide alike.
PRISM_INTERNAL_API bool MneeSceneEnabled(SceneManager const& scene, LightTable const* lights);

// World-space boxes around the triangle placements that have a smooth glass
// material, padded for rounding. MNEE's path starts with a glass triangle
// that the straight segment from x to the light point hits first, so a
// segment that meets none of the boxes has no path (PathTracer::mneeSolve).
// `complete` false: no boxes (more placements than kMaxBoxes), every segment
// may meet glass.
struct MneeGlassBounds {
    static constexpr size_t kMaxBoxes = 64;
    std::vector<std::array<float, 6>> boxes; // min x, y, z, max x, y, z
    bool complete = false;
};

PRISM_INTERNAL_API MneeGlassBounds MneeGlassBoxes(SceneManager& scene);

} // namespace prism::device
