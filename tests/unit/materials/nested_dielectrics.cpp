// Nested dielectrics against an analytic answer: the fixtures tests/hydra/fixtures/nested_*.usda look head-on
// with an orthographic camera at boxes of smooth absorbing dielectrics under a
// white dome. Along the central rays every interface is met at normal
// incidence, so the radiance there is R + T of an incoherent stack of layers
// (dome radiance 1 on both sides; tests/unit/materials/nested_dielectrics.py derives it).
//
// prism_nested_dielectrics_test image.exr r g b [tolerance]
// compares the mean of the central 12x12 pixels of a 64x64 render with the
// expected linear Rec.709 colour, within a relative tolerance (default 1%).

#include <OpenImageIO/imagebuf.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv)
{
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s image.exr r g b [tolerance]\n", argv[0]);
        return 2;
    }
    const double expected[3] = {std::atof(argv[2]), std::atof(argv[3]), std::atof(argv[4])};
    const double tolerance = argc > 5 ? std::atof(argv[5]) : 0.01;
    OIIO::ImageBuf image(argv[1]);
    if (!image.read(0, 0, true, OIIO::TypeDesc::FLOAT)) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    const OIIO::ROI roi = image.roi();
    const int width = roi.width(), height = roi.height();
    const int x0 = width / 2 - 6, y0 = height / 2 - 6;
    double sum[3] = {0.0, 0.0, 0.0};
    std::vector<float> pixel(roi.nchannels());
    for (int y = y0; y < y0 + 12; ++y)
        for (int x = x0; x < x0 + 12; ++x) {
            image.getpixel(x, y, pixel.data(), int(pixel.size()));
            for (int c = 0; c < 3; ++c) sum[c] += pixel[c];
        }
    bool ok = true;
    for (int c = 0; c < 3; ++c) {
        const double mean = sum[c] / 144.0;
        const double error = std::abs(mean - expected[c]) / expected[c];
        std::printf("channel %d: %.5f, expected %.5f (relative error %.4f)\n", c, mean, expected[c], error);
        if (!(error <= tolerance)) ok = false;
    }
    std::printf(ok ? "nested dielectrics ok\n" : "nested dielectrics FAILED (tolerance %.4f)\n", tolerance);
    return ok ? 0 : 1;
}
