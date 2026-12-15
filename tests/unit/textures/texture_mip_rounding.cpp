// Mip chains of the GPU texture copies keep the mean of the image. Each level
// of an integer format is filtered from the unrounded level above it, and exact
// ties round to even; filtering from rounded levels, or rounding ties up, lifts
// the mean of the coarse levels. Every level of every component is the CPU's
// prepared level (texture_writer::BuildMipChain) rounded to the component,
// also for odd and non-square sizes, so both devices filter the same levels.

#include "texture/gpu_file.h"
#include "texture/texture_writer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string const &message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// splitmix64, so the image does not depend on the standard library.
uint64_t next(uint64_t &state)
{
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

void run(uint32_t size, uint32_t channels)
{
    using prism::gpu_texture::Component;
    const std::string name = std::to_string(size) + "x" + std::to_string(size) + " x" + std::to_string(channels);
    std::vector<uint8_t> texels(size_t(size) * size * channels);
    uint64_t state = 12345 + channels;
    for (auto &t : texels) t = uint8_t(next(state) >> 56);

    const auto payload = prism::gpu_texture::BuildMipChain(texels.data(), size, size, channels, Component::Unorm8);
    const auto header = prism::gpu_texture::MakeHeader(size, size, channels, Component::Unorm8, 0, 0.0f, 0);
    check(payload.size() == header.payloadBytes, name + ": payload size");

    // The reference chain stays in float: a 2 x 2 box per level.
    std::vector<float> previous(texels.begin(), texels.end());
    double baseMean = 0;
    for (float v : previous) baseMean += v;
    baseMean /= double(previous.size());
    double worstMean = 0, worstTexel = 0;
    uint32_t width = size;
    for (uint32_t l = 1; l < header.levelCount; ++l) {
        const uint32_t half = std::max(1u, width / 2);
        std::vector<float> current(size_t(half) * half * channels);
        for (uint32_t y = 0; y < half; ++y)
            for (uint32_t x = 0; x < half; ++x)
                for (uint32_t c = 0; c < channels; ++c) {
                    auto at = [&](uint32_t px, uint32_t py) { return previous[(size_t(py) * width + px) * channels + c]; };
                    current[(size_t(y) * half + x) * channels + c] =
                        (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1)) *
                        0.25f;
                }
        uint8_t const *stored = payload.data() + header.levels[l].offset;
        double mean = 0;
        for (size_t i = 0; i < current.size(); ++i) {
            mean += stored[i];
            worstTexel = std::max(worstTexel, double(std::abs(float(stored[i]) - current[i])));
        }
        mean /= double(current.size());
        worstMean = std::max(worstMean, std::abs(mean - baseMean));
        // Over the coarsest levels a mean of few texels cannot sit closer than
        // the rounding of each.
        if (current.size() >= 256 * channels)
            check(std::abs(mean - baseMean) <= 0.05, name + ": level " + std::to_string(l) + " mean " +
                  std::to_string(mean) + " against " + std::to_string(baseMean));
        previous.swap(current);
        width = half;
    }
    check(worstTexel <= 0.5 + 1e-3, name + ": a texel is " + std::to_string(worstTexel) + " from the float chain");
    std::cout << name << ": largest mean drift " << worstMean << ", largest texel error " << worstTexel << '\n';
}

// The GPU copy's levels against the CPU's float levels of the same level 0:
// at most half a step of the component apart (Float32: equal).
void againstCpu(uint32_t width, uint32_t height, uint32_t channels, prism::gpu_texture::Component component)
{
    using prism::gpu_texture::Component;
    const std::string name = std::to_string(width) + "x" + std::to_string(height) + " x" + std::to_string(channels) +
                             " component " + std::to_string(int(component));
    const size_t count = size_t(width) * height * channels;
    const uint32_t bytes = prism::gpu_texture::ComponentBytes(component);
    std::vector<uint8_t> level0(count * bytes);
    std::vector<prism::texture_writer::Level> cpu(1);
    cpu[0].width = int(width);
    cpu[0].height = int(height);
    cpu[0].pixels.resize(count);
    uint64_t state = 777 + width * 31 + uint64_t(component);
    for (size_t i = 0; i < count; ++i) {
        const uint64_t r = next(state);
        float value = 0.0f;
        switch (component) {
        case Component::Unorm8: level0[i] = uint8_t(r >> 56); value = float(level0[i]) / 255.0f; break;
        case Component::Unorm16: {
            const uint16_t v = uint16_t(r >> 48);
            std::memcpy(&level0[2 * i], &v, 2);
            value = float(v) / 65535.0f;
            break;
        }
        case Component::Float16: {
            const uint16_t h = prism::gpu_texture::FloatToHalf(float(r >> 40) / float(1u << 24) * 4.0f);
            std::memcpy(&level0[2 * i], &h, 2);
            value = prism::gpu_texture::HalfToFloat(h);
            break;
        }
        default:
            value = float(r >> 40) / float(1u << 24) * 4.0f;
            std::memcpy(&level0[4 * i], &value, 4);
        }
        cpu[0].pixels[i] = value;
    }
    prism::texture_writer::BuildMipChain(cpu, int(channels));
    const auto payload = prism::gpu_texture::BuildMipChain(level0.data(), width, height, channels, component);
    const auto header = prism::gpu_texture::MakeHeader(width, height, channels, component, 0, 0.0f, 0);
    check(header.levelCount == cpu.size(), name + ": level count");
    double worst = 0.0;
    for (uint32_t l = 1; l < std::min<size_t>(header.levelCount, cpu.size()); ++l) {
        check(header.levels[l].width == uint32_t(cpu[l].width) && header.levels[l].height == uint32_t(cpu[l].height),
              name + ": level " + std::to_string(l) + " size");
        uint8_t const *stored = payload.data() + header.levels[l].offset;
        for (size_t i = 0; i < cpu[l].pixels.size(); ++i) {
            const float expected = cpu[l].pixels[i];
            double error = 0.0;
            switch (component) {
            case Component::Unorm8: error = std::abs(double(stored[i]) - double(expected) * 255.0); break;
            case Component::Unorm16: {
                uint16_t v;
                std::memcpy(&v, stored + 2 * i, 2);
                error = std::abs(double(v) - double(expected) * 65535.0);
                break;
            }
            case Component::Float16: {
                uint16_t h;
                std::memcpy(&h, stored + 2 * i, 2);
                // In units of the half step at the expected value.
                const double step = std::ldexp(1.0, std::ilogb(std::max(expected, 6.1e-5f)) - 10);
                error = std::abs(double(prism::gpu_texture::HalfToFloat(h)) - double(expected)) / step;
                break;
            }
            default: {
                float v;
                std::memcpy(&v, stored + 4 * i, 4);
                error = v == expected ? 0.0 : 1.0;
            }
            }
            worst = std::max(worst, error);
        }
    }
    // Integer levels are filtered in their integer domain, whose float spacing
    // near 65535 is 1/256: a few operations from each side leave 16-bit
    // texels within 1/64 of a step beyond the rounding itself.
    const double limit = component == Component::Float32   ? 0.0
                         : component == Component::Unorm16 ? 0.5 + 1.0 / 64.0
                                                           : 0.5 + 1e-3;
    check(worst <= limit, name + ": a texel is " + std::to_string(worst) + " steps from the CPU's level");
    std::cout << name << ": largest difference from the CPU's levels " << worst << " steps\n";
}

} // namespace

int main()
{
    run(512, 1);
    run(512, 4);
    using prism::gpu_texture::Component;
    for (Component component : {Component::Unorm8, Component::Unorm16, Component::Float16, Component::Float32}) {
        againstCpu(64, 64, 4, component);
        againstCpu(37, 23, 3, component);
        againstCpu(100, 7, 1, component);
    }
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "texture mip rounding: ok\n";
    return 0;
}
