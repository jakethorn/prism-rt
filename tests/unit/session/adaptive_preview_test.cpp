// Adaptive preview sizing (session/progressive_target.h): the next preview's
// long edge from the last one's tracing and publication times. Publication
// copies a preview to the full-size buffers, so a cost that does not scale
// with the preview must not shrink it away, and a measurement taken on the
// CPU preview that covers a GPU's preparation must not size the GPU's.
//   prism_adaptive_preview_test
#include "session/progressive_target.h"

#include <iostream>

namespace {

int failures = 0;
void check(bool condition, char const *message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

prism::session::PreviewMeasurement Measured(bool gpu, double trace, double publication, unsigned width)
{
    return {true, gpu, trace, publication, width, width * 9 / 16};
}

} // namespace

int main()
{
    using namespace prism::session;
    constexpr int target = 33;

    check(AdaptivePreviewDimension({}, target, 96, false) == 96, "unmeasured CPU preview starts at 96");
    check(AdaptivePreviewDimension({}, target, 512, true) == 256, "unmeasured GPU preview starts at 256");
    check(AdaptivePreviewDimension({}, target, 64, true) == 64, "the start respects a lower maximum");

    // A publication floor above the target (a large viewport) must not shrink
    // the preview: the tracing alone is well inside the budget.
    {
        PreviewMeasurement last = Measured(false, 2.0, 40.0, 96);
        int edge = 96;
        for (int move = 0; move < 12; ++move) {
            last = Measured(false, 2.0 * edge * edge / (96.0 * 96.0), 40.0, unsigned(edge));
            edge = AdaptivePreviewDimension(last, target, 96, false);
        }
        check(edge >= 48, "a publication floor over the target does not shrink the preview to nothing");
    }

    // Tracing over budget shrinks it, and cheap tracing grows it back.
    check(AdaptivePreviewDimension(Measured(false, 132.0, 1.0, 96), target, 96, false) == 48,
          "tracing far over budget halves the preview");
    check(AdaptivePreviewDimension(Measured(true, 1.0, 1.0, 128), target, 512, true) == 160,
          "cheap tracing grows the preview by a quarter");
    check(AdaptivePreviewDimension(Measured(true, 1.0, 1.0, 480), target, 512, true) == 512,
          "growth stops at the maximum");
    check(AdaptivePreviewDimension(Measured(true, 20.0, 10.0, 640), target, 2560, true) == 640,
          "a preview near the budget keeps its size");
    check(AdaptivePreviewDimension(Measured(true, 40.0, 10.0, 640), target, 2560, true) == 480,
          "a preview over the budget shrinks at once");
    {
        // A fast device reaches the full resolution: the preview is then a
        // one-sample first pass. The cost here is mostly fixed.
        int edge = 256;
        for (int move = 0; move < 40; ++move) {
            const double pixels = double(edge) * edge * 9 / 16;
            edge = AdaptivePreviewDimension(Measured(true, 4.0 + pixels * 2e-6, 12.0, unsigned(edge)), target,
                                            2536, true);
        }
        check(edge == 2536, "cheap tracing grows the preview to the full resolution");
    }
    {
        // A slow device settles below it and stays there.
        int edge = 256, previous = 0, changes = 0;
        for (int move = 0; move < 60; ++move) {
            const double pixels = double(edge) * edge * 9 / 16;
            previous = edge;
            edge = AdaptivePreviewDimension(Measured(true, 2.0 + pixels * 2e-5, 12.0, unsigned(edge)), target,
                                            2536, true);
            if (move >= 40 && edge != previous) ++changes;
        }
        check(edge < 2536 && edge > 256, "a slower device settles between the start and the full resolution");
        check(changes == 0, "the settled size holds");
    }
    check(AdaptivePreviewDimension(Measured(false, 1e6, 1.0, 20), target, 96, false) == 16,
          "the preview never goes below 16");

    // A CPU measurement does not size a GPU preview, nor the reverse.
    check(AdaptivePreviewDimension(Measured(false, 500.0, 30.0, 96), target, 512, true) == 256,
          "a CPU measurement is ignored by the GPU");
    check(AdaptivePreviewDimension(Measured(true, 1.0, 1.0, 512), target, 96, false) == 96,
          "a GPU measurement is ignored by the CPU");

    if (failures == 0) std::cout << "adaptive preview sizing: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
