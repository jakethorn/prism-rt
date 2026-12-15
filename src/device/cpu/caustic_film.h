#pragma once

// The CPU device's film of the caustic pass (shaders/integrator/caustic.h):
// light paths splat into any pixel from any thread, so the sums are integers
// (fixed point, 2^-24) added atomically. Integer sums do not depend on the
// order of the additions, so a render is the same from run to run; values
// are rounded up or down at random in proportion, so the rounding adds no
// bias. Like the GPU devices' film (gpu_caustic_splat), it drops negative,
// non-finite and too large values (2^56 units: a hundred and twenty-eight of them
// still fit the sum).

#include "integrator/cpp/hlsl_math.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace prism::device {

class CausticFilm {
public:
    static constexpr double kScale = 16777216.0; // 2^24

    // `pixels`: the image's; `traced`: per pixel, whether it is traced this
    // round (null: every pixel).
    void reset(size_t pixels, uint8_t const* traced)
    {
        if (m_count != pixels) {
            m_sums = std::make_unique<std::atomic<int64_t>[]>(3 * pixels);
            m_count = pixels;
        }
        for (size_t i = 0; i < 3 * pixels; ++i) m_sums[i].store(0, std::memory_order_relaxed);
        m_traced = traced;
    }

    bool traced(uint pixel) const
    {
        return pixel < m_count && (!m_traced || m_traced[pixel] != 0);
    }

    // u: uniform in [0, 1), the rounding's.
    void add(uint pixel, float3 value, float u)
    {
        if (!traced(pixel)) return;
        const float c[3] = {value.x, value.y, value.z};
        for (int k = 0; k < 3; ++k) {
            if (!(c[k] > 0.0f) || !std::isfinite(c[k])) continue;
            const double scaled = double(c[k]) * kScale;
            if (!(scaled < 7.0e16)) continue;
            const double lower = std::floor(scaled);
            const int64_t q = int64_t(lower) + (double(u) < scaled - lower ? 1 : 0);
            if (q != 0) m_sums[3 * size_t(pixel) + k].fetch_add(q, std::memory_order_relaxed);
        }
    }

    float3 value(size_t pixel) const
    {
        return float3(float(double(m_sums[3 * pixel].load(std::memory_order_relaxed)) / kScale),
                      float(double(m_sums[3 * pixel + 1].load(std::memory_order_relaxed)) / kScale),
                      float(double(m_sums[3 * pixel + 2].load(std::memory_order_relaxed)) / kScale));
    }

private:
    std::unique_ptr<std::atomic<int64_t>[]> m_sums;
    size_t m_count = 0;
    uint8_t const* m_traced = nullptr;
};

} // namespace prism::device
