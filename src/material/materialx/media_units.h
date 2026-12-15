#pragma once

// How the lengths and coefficients of media are read (MaterialOptions::
// mediaUnits; --media-units, prism:materials:mediaUnits, PRISM_MEDIA_UNITS;
// docs/site/media_units.md):
//
//   scene  every distance (subsurface radius, transmission depth, glTF
//          attenuation distance) and volume coefficient is in scene units:
//          no unit conversion and no metres-per-unit scale (the default)
//   auto   values are read in the unit of their specification and converted
//          to scene units: MaterialX's unit system converts tagged lengths to
//          metres (OpenPBR's lengths are tagged centimetres), volume
//          coefficients are per metre, and the integrator scales the medium
//          a path enters by the scene's metres per unit
//
// Standard library types only: the MaterialX loader (compiled stand-alone by
// its tests) and the front ends include it.

#include <string_view>

namespace prism::materials {

enum class MediaUnits { Scene, Auto };

inline constexpr MediaUnits kDefaultMediaUnits = MediaUnits::Scene;

// "scene" or "auto"; false for another name.
inline bool ParseMediaUnits(std::string_view text, MediaUnits* out)
{
    if (text == "scene") *out = MediaUnits::Scene;
    else if (text == "auto") *out = MediaUnits::Auto;
    else return false;
    return true;
}

inline constexpr std::string_view MediaUnitsName(MediaUnits units)
{
    return units == MediaUnits::Auto ? "auto" : "scene";
}

// The distance unit MaterialX converts tagged lengths to in auto mode (a
// unit of the standard library's distance unittypedef). Fixed for every
// scene so the generated code does not depend on the scene; the integrator
// applies the scene's metres per unit.
inline constexpr const char* kMediaTargetDistanceUnit = "meter";

// USD's metres per unit of a stage that authors none
// (UsdGeomGetStageMetersPerUnit's fallback, centimetres): the Hydra
// delegate's value when the host passes none.
inline constexpr double kUsdFallbackMetersPerUnit = 0.01;

} // namespace prism::materials
