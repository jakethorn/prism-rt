// The GPU cost profile (PRISM_GPU_COST_PROFILE): a variant of the Vulkan
// kernel or raygen shader that reads the shader clock (SPV_KHR_shader_clock,
// device scope) around the stages of each sample and adds, per pixel, the
// ticks of each stage and counts of the path's events to a storage buffer
// (layout: shaders/shared/cost_profile.h). Image renders only (kModeImage).
//
// Only this variant includes the file. Every line of the shared sources that
// belongs to the profile contains the token PRISM_COST, and the host leaves
// those lines out of every other kernel (gpu::AssembleShader): those kernels,
// and their cached SPIR-V, stay those of a build without the profile.
//
// The clock is read by the calling thread: a material callable's time is the
// time the raygen shader waits for it. Ticks are one thread's latencies: they
// include the time its warp spends on other threads' work (divergence) and
// the time the multiprocessor spends on other warps. The clock reads, the
// sums and the larger state across the material calls change the code they
// time, so the shares are estimates.

#pragma once

#include "shared/cost_profile.h"

[[vk::binding(kCostProfileSlot, 0)]] RWStructuredBuffer<uint> g_costProfile;

// The device clock's low word (one clock for the GPU: shader execution
// reordering moves threads between multiprocessors, whose own clocks differ). Intervals are differences of low words:
// exact below 2^31 ticks. DXC compiles a placeholder, an atomic add of
// PRISM_COST_CLOCK_TOKEN that returns a value the compiler cannot predict
// or move across other memory accesses; the host replaces each one with
// OpReadClockKHR at device scope (gpu::PatchShaderClock), since DXC 1.8
// does not legalize modules that declare SPV_KHR_shader_clock.
uint prism_cost_clock()
{
    uint clock;
    InterlockedAdd(g_costProfile[0], PRISM_COST_CLOCK_TOKEN, clock);
    return clock;
}

// This thread's sums over the current sample.
static uint g_costTicks[kCostStages];
static uint g_costCounts[kCostCounts];
// The path's last surface was a cutout crossing: its next trace continues
// through the cutout.
static bool g_costAfterCrossing;
// The material stages' sums before the current surface (prism_cost_surface_begin).
static uint g_costSurfacePrepare;
static uint g_costSurfaceSample;
static uint g_costSurfaceEvaluate;
// The clock when this thread's path ended (prism_cost_path_end_if), and whether it did.
static uint g_costPathEnd;
static bool g_costPathEnded;

// Ticks since `start`; an interval that seems to run backwards (the low word
// cannot tell) counts as a skip and adds nothing.
uint prism_cost_elapsed(uint start)
{
    const uint ticks = prism_cost_clock() - start;
    if (ticks >= 0x80000000u) {
        g_costCounts[kCountClockSkips] += 1u;
        return 0u;
    }
    return ticks;
}

void prism_cost_add(uint stage, uint start) { g_costTicks[stage] += prism_cost_elapsed(start); }

void prism_cost_count(uint counter) { g_costCounts[counter] += 1u; }

void prism_cost_begin_sample()
{
    [unroll] for (uint s = 0u; s < kCostStages; ++s) g_costTicks[s] = 0u;
    [unroll] for (uint c = 0u; c < kCostCounts; ++c) g_costCounts[c] = 0u;
    g_costAfterCrossing = false;
    g_costSurfacePrepare = 0u;
    g_costSurfaceSample = 0u;
    g_costSurfaceEvaluate = 0u;
    g_costPathEnd = 0u;
    g_costPathEnded = false;
}

// Before each exit of the path loop: the thread's path ends here when ended.
void prism_cost_path_end_if(bool ended)
{
    if (!ended) return;
    g_costPathEnd = prism_cost_clock();
    g_costPathEnded = true;
}

// The sample's end: its total, and the time since the thread's path ended,
// which it spent waiting for the other threads of its warp.
void prism_cost_end_sample(uint start)
{
    const uint end = prism_cost_clock();
    const uint total = end - start;
    const uint wait = g_costPathEnded ? end - g_costPathEnd : 0u;
    if (total >= 0x80000000u || wait > total) {
        g_costCounts[kCountClockSkips] += 1u;
    } else {
        g_costTicks[kCostTotal] += total;
        g_costTicks[kCostWarpWait] += wait;
    }
    prism_cost_count(kCountSamples);
}

// A closest-hit trace of a path segment, started at `start`.
void prism_cost_trace(uint start)
{
    prism_cost_add(g_costAfterCrossing ? kCostCutoutTrace : kCostTrace, start);
    prism_cost_count(kCountTraces);
}

// A material call (part 0: the sample or whole callable, 1: the evaluate part).
void prism_cost_material_part(uint part, uint start)
{
    prism_cost_add(part == 0u ? kCostSample : kCostEvaluate, start);
}

void prism_cost_surface_begin()
{
    prism_cost_count(kCountSurfaceHits);
    g_costSurfacePrepare = g_costTicks[kCostPrepare];
    g_costSurfaceSample = g_costTicks[kCostSample];
    g_costSurfaceEvaluate = g_costTicks[kCostEvaluate];
}

// After a surface's first material call: when the path crosses it as a
// cutout, its set-up and call so far move from the material stages to
// kCostCutoutMaterial.
void prism_cost_surface_shaded(bool nullEvent)
{
    g_costAfterCrossing = nullEvent;
    if (!nullEvent) return;
    prism_cost_count(kCountCutoutCrossings);
    g_costTicks[kCostCutoutMaterial] += (g_costTicks[kCostPrepare] - g_costSurfacePrepare) +
        (g_costTicks[kCostSample] - g_costSurfaceSample) + (g_costTicks[kCostEvaluate] - g_costSurfaceEvaluate);
    g_costTicks[kCostPrepare] = g_costSurfacePrepare;
    g_costTicks[kCostSample] = g_costSurfaceSample;
    g_costTicks[kCostEvaluate] = g_costSurfaceEvaluate;
}

// The stages a path segment's extension times itself.
uint prism_cost_extend_parts()
{
    return g_costTicks[kCostTrace] + g_costTicks[kCostCutoutTrace] + g_costTicks[kCostEnvironment];
}

// The start of a segment's extension: the clock and its own stages' sums.
uint2 prism_cost_extend_begin() { return uint2(prism_cost_clock(), prism_cost_extend_parts()); }

// The end of a segment's extension: inside a medium, the rest of its time
// (the free-flight sampling, transmittance and scattering) is the medium's.
void prism_cost_extend_end(uint2 start, bool inMedium)
{
    const uint elapsed = prism_cost_elapsed(start.x);
    const uint parts = prism_cost_extend_parts() - start.y;
    if (inMedium && elapsed > parts) g_costTicks[kCostMedium] += elapsed - parts;
}

// Adds the sample's sums to the pixel's (64-bit tick sums: the low word,
// then a carry into the high word).
void prism_cost_store(bool record, uint pixel)
{
    if (!record) return;
    uint size, stride;
    g_costProfile.GetDimensions(size, stride);
    const uint base = pixel * kCostEntries;
    if (base + kCostEntries > size) return;
    [unroll] for (uint s = 0u; s < kCostStages; ++s) {
        uint before;
        InterlockedAdd(g_costProfile[base + 2u * s], g_costTicks[s], before);
        if (before + g_costTicks[s] < before) InterlockedAdd(g_costProfile[base + 2u * s + 1u], 1u);
    }
    [unroll] for (uint c = 0u; c < kCostCounts; ++c)
        InterlockedAdd(g_costProfile[base + 2u * kCostStages + c], g_costCounts[c]);
}

// The statements the shared sources use (on lines of their own).
#define PRISM_COST_START(name) const uint name = prism_cost_clock()
#define PRISM_COST_ADD(stage, name) prism_cost_add(stage, name)
#define PRISM_COST_COUNT(counter) prism_cost_count(counter)
#define PRISM_COST_TRACE(name) prism_cost_trace(name)
#define PRISM_COST_MATERIAL_PART(part, name) prism_cost_material_part(part, name)
#define PRISM_COST_SURFACE_BEGIN() prism_cost_surface_begin()
#define PRISM_COST_SURFACE_SHADED(nullEvent) prism_cost_surface_shaded(nullEvent)
#define PRISM_COST_EXTEND_BEGIN(name) const uint2 name = prism_cost_extend_begin()
#define PRISM_COST_EXTEND_END(name, inMedium) prism_cost_extend_end(name, inMedium)
#define PRISM_COST_PATH_END_IF(ended) prism_cost_path_end_if(ended)
#define PRISM_COST_BEGIN_SAMPLE(name) prism_cost_begin_sample(); const uint name = prism_cost_clock()
#define PRISM_COST_END_SAMPLE(name) prism_cost_end_sample(name)
#define PRISM_COST_STORE(record, pixel) prism_cost_store(record, pixel)
