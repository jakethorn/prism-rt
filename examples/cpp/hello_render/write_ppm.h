// Writes a float RGB(A) image as a binary PPM (the examples' only image output).
#pragma once

#include <prism/renderer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

// A float image holds linear values in the working space. A viewer wants
// display values: here the plain sRGB curve (the SDK's prism_io library
// applies the renderer's configured display and view instead).
inline void WritePpm(std::string const& path, prism::Image const& image)
{
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) throw std::runtime_error("cannot write " + path);
    std::fprintf(file, "P6\n%u %u\n255\n", image.width(), image.height());
    const float* pixels = image.floats();
    std::vector<unsigned char> row(size_t(image.width()) * 3);
    for (unsigned y = 0; y < image.height(); ++y) {
        for (unsigned x = 0; x < image.width(); ++x) {
            const float* pixel = pixels + (size_t(y) * image.width() + x) * image.channels();
            for (int c = 0; c < 3; ++c) {
                const float v = std::clamp(pixel[c], 0.0f, 1.0f);
                const float srgb = v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
                row[size_t(x) * 3 + c] = static_cast<unsigned char>(srgb * 255.0f + 0.5f);
            }
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
}
