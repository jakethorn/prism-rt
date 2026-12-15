#pragma once

// prism::BvhQuality (include/prism/bvh_quality.h) as Embree's build quality.

#include <prism/bvh_quality.h>

#include <embree4/rtcore.h>

namespace prism {

// Auto as a quality: `interactive` (the Hydra delegate: edits rebuild) and
// `deforming` (a mesh or scene rebuilt at every time) take Medium; the final
// render of static geometry takes High.
inline BvhQuality ResolveBvhQuality(BvhQuality setting, bool interactive, bool deforming)
{
    if (setting != BvhQuality::Auto) return setting;
    return interactive || deforming ? BvhQuality::Medium : BvhQuality::High;
}

inline RTCBuildQuality EmbreeBuildQuality(BvhQuality quality)
{
    return quality == BvhQuality::High ? RTC_BUILD_QUALITY_HIGH
         : quality == BvhQuality::Low  ? RTC_BUILD_QUALITY_LOW
                                       : RTC_BUILD_QUALITY_MEDIUM;
}

// Before the scene's first commit: the quality of the BVH over its geometries.
inline void SetSceneBvhQuality(RTCScene scene, BvhQuality quality)
{
    if (quality != BvhQuality::Medium) rtcSetSceneBuildQuality(scene, EmbreeBuildQuality(quality));
}

} // namespace prism
