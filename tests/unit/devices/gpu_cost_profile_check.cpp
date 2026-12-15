// Checks a GPU cost profile (PRISM_GPU_COST_PROFILE): every pixel took the
// expected samples, the stages' ticks add up to the total (the "other"
// channel is the remainder, never negative beyond rounding), and the stages
// every path goes through (trace, material sample, light) took time.
//
// Usage: prism_gpu_cost_profile_check <profile.exr> <samples per pixel>
// Exits with 77 (skipped) when there is no profile: a device without the
// device-scope shader clock renders without one.

#include <OpenImageIO/imageio.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <profile.exr> <samples per pixel>\n", argv[0]);
        return 2;
    }
    const double expectedSamples = std::atof(argv[2]);
    if (!std::filesystem::exists(argv[1])) {
        std::printf("no profile %s: skipped\n", argv[1]);
        return 77;
    }
    auto input = OIIO::ImageInput::open(argv[1]);
    if (!input) {
        std::fprintf(stderr, "cannot open %s: %s\n", argv[1], OIIO::geterror().c_str());
        return 1;
    }
    const OIIO::ImageSpec spec = input->spec();
    std::vector<float> pixels(size_t(spec.width) * spec.height * spec.nchannels);
    if (!input->read_image(0, 0, 0, spec.nchannels, OIIO::TypeDesc::FLOAT, pixels.data())) {
        std::fprintf(stderr, "cannot read %s: %s\n", argv[1], input->geterror().c_str());
        return 1;
    }
    std::map<std::string, int> channel;
    for (int c = 0; c < spec.nchannels; ++c) channel[spec.channelnames[c]] = c;
    const char* stages[] = {"trace", "cutout_trace", "shadow_trace", "prepare", "sample", "evaluate",
                            "cutout_material", "cutout_opacity", "light", "environment", "medium", "warp_wait", "reorder", "other"};
    const char* required[] = {"ticks.total", "count.samples", "count.traces"};
    for (const char* name : required)
        if (!channel.count(name)) {
            std::fprintf(stderr, "missing channel %s\n", name);
            return 1;
        }
    for (const char* stage : stages)
        if (!channel.count(std::string("ticks.") + stage)) {
            std::fprintf(stderr, "missing channel ticks.%s\n", stage);
            return 1;
        }
    std::map<std::string, double> sums;
    double total = 0.0, parts = 0.0, otherNegative = 0.0;
    size_t wrongSamples = 0;
    const size_t count = size_t(spec.width) * spec.height;
    for (size_t p = 0; p < count; ++p) {
        float const* px = pixels.data() + p * spec.nchannels;
        if (px[channel["count.samples"]] != float(expectedSamples)) ++wrongSamples;
        total += px[channel["ticks.total"]];
        for (const char* stage : stages) {
            const double value = px[channel[std::string("ticks.") + stage]];
            sums[stage] += value;
            parts += value;
        }
        otherNegative = std::min(otherNegative, double(px[channel["ticks.other"]]));
    }
    int failures = 0;
    auto fail = [&](std::string const& what) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures;
    };
    if (wrongSamples) fail(std::to_string(wrongSamples) + " pixels without " + argv[2] + " samples");
    if (!(total > 0.0)) fail("no total ticks");
    if (std::abs(parts - total) > 1e-4 * total) fail("the stages do not add up to the total");
    // The remainder per pixel: float rounding of a difference of large sums.
    if (otherNegative < -1e-3 * total / double(count) - 1.0) fail("a pixel's stages exceed its total");
    for (const char* stage : {"trace", "sample", "light", "other"})
        if (!(sums[stage] > 0.0)) fail(std::string("no ticks in ") + stage);
    for (const char* stage : stages)
        if (sums[stage] < 0.0 && std::string(stage) != "other") fail(std::string("negative ticks in ") + stage);
    std::printf("total %.6g ticks per pixel-sample\n", total / double(count));
    for (const char* stage : stages) std::printf("  %-16s %6.2f%%\n", stage, 100.0 * sums[stage] / total);
    return failures ? 1 : 0;
}
