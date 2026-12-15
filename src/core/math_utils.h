#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

typedef unsigned int uint;

#define PI 3.1415926f
#define TWO_PI 6.2831852f
#define FOUR_PI 12.5663704f
#define HALF_PI 1.5707963f
#define INV_PI 0.3183099f
#define INV_TWOPI 0.15915494f

// std::isfinite, inline: with MSVC that one is a call into the C runtime
// (_fdclass), a measurable cost on per-hit paths.
inline bool isFinite(float v) { return (std::bit_cast<uint32_t>(v) & 0x7f800000u) != 0x7f800000u; }
inline bool isFinite(double v)
{
    return (std::bit_cast<uint64_t>(v) & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
}

// radians and degrees
inline float deg2rad(float deg) { return (PI / 180.f) * deg; }
inline float rad2deg(float rad) { return (180.f / PI) * rad; }
