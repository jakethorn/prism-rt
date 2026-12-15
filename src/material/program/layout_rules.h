#pragma once

// Which layout a material set takes on a GPU device: the compute kernel (one
// kernel with the integrator and every program of the set, keyed by the whole
// set) or callable shaders (one per program, keyed by the program, so its
// caches serve any later scene with that program). Pure functions, so the
// rules are tested without a device (tests/unit/materials/planner_test.cpp).

#include <cstddef>
#include <cstring>
#include <format>
#include <string>
#include <utility>

namespace prism::material {

// PRISM_VULKAN_CALLABLES:
//   unset or `auto` (Auto): callables where the size rule says so
//     (CallablesBySize: the kernel size threshold, CallableThresholdBytes,
//     weighed with the device and the set's programs) or when the compute
//     kernel was found too large; the compute kernel otherwise.
//   `0` (Never): the compute kernel.
//   `prefer` (Prefer, opt-in): as Auto above the threshold; below it,
//     callables unless a compute kernel of this material set was built before
//     (a marker in the shader cache), whose compiled code is then in the
//     caches. Callables prepare faster for a new small set and their caches
//     serve later scenes; opt-in because their render speed against the
//     compute kernel on small scenes is not established.
//   anything else, `1` included (Always): callables.
// Without ray tracing pipelines every mode is Never.
enum class CallableMode { Never, Always, Auto, Prefer };

inline CallableMode ParseCallableMode(char const* value)
{
    if (!value || std::strcmp(value, "auto") == 0) return CallableMode::Auto;
    if (std::strcmp(value, "0") == 0) return CallableMode::Never;
    if (std::strcmp(value, "prefer") == 0) return CallableMode::Prefer;
    return CallableMode::Always;
}

// What the size rule weighs besides the kernel's size.
//
// Callables are chosen where the device regroups threads by program before the
// material call (shader execution reordering in hardware): the regrouping
// keeps threads that run the same material code together, which divergent
// shading code in a single kernel cannot. Without it, callables add call
// overhead and no coherence, so the compute kernel stays the default. With one
// or two programs there is nothing to regroup, and where most programs mainly
// sample images (little shading code around texture fetches: textured OBJ
// materials, a UDIM-textured preview surface) there is little divergence to
// remove, so the compute kernel is kept whatever its size.
struct LayoutShape {
    bool reorders = true;        // the device reorders callables by program in hardware
    uint32_t programs = 0;       // distinct programs of the set (0: not known)
    uint32_t imagePrograms = 0;  // of them, programs that sample images
};
// Fewer programs keep the compute kernel on a device that reorders.
inline constexpr uint32_t kMinCallablePrograms = 3;
// On a device that does not reorder, kernels above this multiple of the
// threshold still take callables: the compute kernel's DXC and driver compile
// times and memory grow faster than linearly with its size, so a very large
// kernel is split into callables even without hardware reordering.
inline constexpr double kNoReorderLimitFactor = 4.0;

// Why a compute kernel of `bytes` takes callables by the size rule, or empty.
// `bound`: the threshold (or the threshold with the estimate margin), named
// by `what` ("kernel" or "kernel estimate") in the reason.
inline std::string CallablesBySize(LayoutShape const& shape, size_t bytes, double bound, size_t thresholdBytes,
                                   const char* what)
{
    if (!shape.reorders) {
        if (double(bytes) <= bound * kNoReorderLimitFactor) return {};
        return std::format("{} KB {} above {}x the {} KB threshold (the device does not reorder callables)",
                           bytes >> 10, what, kNoReorderLimitFactor, thresholdBytes >> 10);
    }
    if (double(bytes) <= bound) return {};
    if (shape.programs != 0 && shape.programs < kMinCallablePrograms) return {};
    if (shape.programs != 0 && shape.imagePrograms * 2 > shape.programs) return {};
    return std::format("{} KB {} above the {} KB threshold", bytes >> 10, what, thresholdBytes >> 10);
}

// Why a set above the size threshold keeps the compute kernel (for the log),
// or empty when the size rule gives callables or the kernel is not above it.
inline std::string KernelKeptBySize(LayoutShape const& shape, size_t bytes, size_t thresholdBytes)
{
    if (bytes <= thresholdBytes || !CallablesBySize(shape, bytes, double(thresholdBytes), thresholdBytes, "").empty())
        return {};
    if (!shape.reorders) return "the device does not reorder callables";
    if (shape.programs < kMinCallablePrograms) return std::format("{} programs", shape.programs);
    return std::format("{} of {} programs sample images", shape.imagePrograms, shape.programs);
}

// Material sets whose estimated compute kernel (the kernel without materials
// plus the link unit estimate) exceeds the callable threshold by this factor
// use callables without generating their link unit: the estimate can exceed
// the link unit's size where per-program code repeats specialized shared
// code. Closer to the threshold, the link unit decides (KernelTakesCallables).
inline constexpr double kEstimateMargin = 1.15;

// The modes that fall back to callables when the compute kernel is too
// large for the threshold, DXC or the driver.
inline bool CallableFallback(CallableMode mode) { return mode == CallableMode::Auto || mode == CallableMode::Prefer; }

// The choice made before a material set's link unit exists (from the
// programs translated alone): callables for certain, or the link unit, whose
// compute kernel the exact rule (KernelTakesCallables) decides on.
struct LayoutChoice {
    bool perProgram = false; // callables, with the per-program layout
    std::string reason;      // why callables (empty: the link unit)
};

// mode: the callable setting, Never without ray tracing pipelines.
// hasPrograms: the set has MDL programs (else nothing to estimate).
// estimateBytes: the estimated compute kernel; thresholdBytes the threshold;
// margin: how far above the threshold the estimate must be (kEstimateMargin).
// kernelBuiltBefore: a compute kernel of this set was built (Prefer only).
// shape: the device and the set's programs (CallablesBySize).
inline LayoutChoice ChooseLayout(CallableMode mode, bool hasPrograms, size_t estimateBytes, size_t thresholdBytes,
                                 double margin, bool kernelBuiltBefore, LayoutShape const& shape = {})
{
    LayoutChoice choice;
    switch (mode) {
    case CallableMode::Never:
        return choice;
    case CallableMode::Always:
        choice.perProgram = true;
        choice.reason = "PRISM_VULKAN_CALLABLES=1";
        return choice;
    case CallableMode::Auto:
    case CallableMode::Prefer:
        if (!hasPrograms) return choice;
        if (std::string reason = CallablesBySize(shape, estimateBytes, double(thresholdBytes) * margin,
                                                 thresholdBytes, "kernel estimate");
            !reason.empty()) {
            choice.perProgram = true;
            choice.reason = std::move(reason);
        } else if (mode == CallableMode::Prefer && !kernelBuiltBefore) {
            choice.perProgram = true;
            choice.reason = "PRISM_VULKAN_CALLABLES=prefer, no compute kernel of this material set built before";
        }
        return choice;
    }
    return choice;
}

// The exact rule once the link unit's compute kernel is assembled: why it
// takes callables instead, or empty. tooLargeBefore() (an earlier run found the kernel
// too large for DXC) is asked only when the size alone does not decide.
// kernelBytes is 0 when the kernel could not be assembled.
// shape: the device and the set's programs (CallablesBySize).
template <class TooLargeBefore>
std::string KernelTakesCallables(CallableMode mode, size_t kernelBytes, size_t thresholdBytes,
                                 TooLargeBefore&& tooLargeBefore, LayoutShape const& shape = {})
{
    if (mode == CallableMode::Always) return "PRISM_VULKAN_CALLABLES=1";
    if (!CallableFallback(mode) || kernelBytes == 0) return {};
    if (std::string reason = CallablesBySize(shape, kernelBytes, double(thresholdBytes), thresholdBytes, "kernel");
        !reason.empty())
        return reason;
    if (tooLargeBefore()) return "the kernel was too large for DXC in an earlier run";
    return {};
}

// Whether the speculative callables (compiled while the materials load) start
// with the programs seen so far: when callables are certain, or likely
// (Prefer: unless the set's kernel was built before, known only later).
// shape: the device and the programs so far (CallablesBySize).
inline bool SpeculateCallables(CallableMode mode, size_t estimateBytes, size_t thresholdBytes, double margin,
                               LayoutShape const& shape = {})
{
    if (mode == CallableMode::Never) return false;
    if (mode == CallableMode::Always || mode == CallableMode::Prefer) return true;
    return !CallablesBySize(shape, estimateBytes, double(thresholdBytes) * margin, thresholdBytes, "kernel estimate")
                .empty();
}

// The layout rule of a device whose callables are linked into the raygen
// kernel rather than compiled with it (Metal: visible functions; its
// setting is PRISM_METAL_CALLABLES, parsed by ParseCallableMode, Prefer as
// Auto). Why a material set of `programs` distinct programs takes callables,
// or empty for the compute kernel:
//   Never: the compute kernel. Always: callables.
//   Auto: callables for kMinCallablePrograms programs or more, whose
//     compute kernel grows with every program while each callable compiles
//     alone and is kept by its program; and once the scene's program set
//     changed after its first preparation (`programSetEdited`), so later
//     structural edits compile only their new programs. One or two programs
//     of an unedited scene keep the compute kernel.
// `setting` names the variable in the reason.
inline std::string CallablesByPrograms(CallableMode mode, uint32_t programs, bool programSetEdited,
                                       const char* setting)
{
    switch (mode) {
    case CallableMode::Never:
        return {};
    case CallableMode::Always:
        return std::format("{}=1", setting);
    case CallableMode::Auto:
    case CallableMode::Prefer:
        if (programs == 0) return {};
        if (programs >= kMinCallablePrograms) return std::format("{} programs", programs);
        if (programSetEdited) return "the scene's program set changed after its first preparation";
        return {};
    }
    return {};
}

} // namespace prism::material
