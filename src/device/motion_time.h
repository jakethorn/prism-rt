#pragma once

// The time of a blurring sample (docs/motion_blur.md): its
// shutter fraction comes from its own Owen-scrambled Sobol stream (the
// pixel's seed salted, first dimension), stratified over the pixel's sample
// indices. It leaves the path's sampler untouched, so a render without
// motion blur draws exactly the numbers it did before. C++ only (the CPU
// device; the GPU devices take one instant per pass: PassShutterFraction).

#include "integrator/cpp/hlsl_math.h"
#include "integrator/types.h"

namespace prism::device {

constexpr uint kShutterSalt = 0x6d6f7469u;  // "moti"

inline float ShutterFraction(unsigned sample, unsigned pixelSeed)
{
    Sampler time = {sample, hashCombine(pixelSeed, kShutterSalt), 0u, kSobolGroups};
    return time.next1();
}

// The shutter fraction of a whole pass (docs/motion_blur.md): the GPU devices trace every pixel of a sample index at
// one instant, the base-2 radical inverse of the index scrambled by the
// render's seed (random digit scrambling), so successive passes stratify the
// shutter. The CPU device's PRISM_MOTION_TIME=pass uses it too (the same
// estimator, for comparisons).
inline float PassShutterFraction(unsigned sample, unsigned seed)
{
    uint32_t bits = sample;
    bits = (bits << 16) | (bits >> 16);
    bits = ((bits & 0x00ff00ffu) << 8) | ((bits & 0xff00ff00u) >> 8);
    bits = ((bits & 0x0f0f0f0fu) << 4) | ((bits & 0xf0f0f0f0u) >> 4);
    bits = ((bits & 0x33333333u) << 2) | ((bits & 0xccccccccu) >> 2);
    bits = ((bits & 0x55555555u) << 1) | ((bits & 0xaaaaaaaau) >> 1);
    bits ^= hashCombine(seed, kShutterSalt);
    return (float(bits >> 8) + 0.5f) * (1.0f / 16777216.0f);
}

} // namespace prism::device
