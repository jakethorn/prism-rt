#pragma once

// prism:geometry:bvhQuality (docs/hydra_settings.md): the build quality of the
// CPU device's acceleration structures (Embree). High splits primitives
// spatially where boxes overlap: a faster trace on some geometry (long or
// diagonal triangles, dense overlapping meshes), a slower build, and a slower
// rebuild after every edit. Medium is Embree's
// default. Low builds fastest and traces slowest. A ray finds the same
// closest triangle at every quality; Low can still differ in the last bits of
// float arithmetic. Auto picks per use: High for the final-render front ends
// (the command line and the C++ and Python APIs), except for scenes with
// deforming meshes, which are rebuilt at every time; Medium in the Hydra
// delegate, whose edits rebuild the structures. The GPU devices build their
// own structures and ignore it.

#include <string_view>

namespace prism {

enum class BvhQuality { Auto, Low, Medium, High };

// "auto", "low", "medium" or "high"; false when the text is none of them.
inline bool ParseBvhQuality(std::string_view text, BvhQuality* out)
{
    if (text == "auto") *out = BvhQuality::Auto;
    else if (text == "low") *out = BvhQuality::Low;
    else if (text == "medium") *out = BvhQuality::Medium;
    else if (text == "high") *out = BvhQuality::High;
    else return false;
    return true;
}

inline const char* BvhQualityName(BvhQuality quality)
{
    return quality == BvhQuality::High ? "high" : quality == BvhQuality::Medium ? "medium"
         : quality == BvhQuality::Low ? "low" : "auto";
}

} // namespace prism
