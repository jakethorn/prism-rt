// The layout of the GPU cost profile (PRISM_GPU_COST_PROFILE), shared by the
// Vulkan host code (C++, after shaders/integrator/cpp/hlsl_math.h) and the profiling
// kernel (shaders/gpu/vulkan/cost_profile.hlsl). Per pixel, summed over its
// samples: the shader clock ticks of each stage of the path (64-bit sums, a
// low and a high word each), then counts of the path's events (32-bit sums).
// Stages do not overlap; the time of a sample outside all of them is the
// total minus their sum.

#pragma once

// The profile's storage buffer: the binding after the images and samplers.
static const uint kCostProfileSlot = 34u;

// The clock placeholder's value (gpu::PatchShaderClock): a literal, so DXC
// passes it to the atomic add as a constant.
#define PRISM_COST_CLOCK_TOKEN 0x5c1c0c4bu

// Stages (ticks).
static const uint kCostTotal = 0u;            // the whole sample (PathTracer::renderSample)
static const uint kCostTrace = 1u;            // closest-hit traces of path segments, hit data included
static const uint kCostCutoutTrace = 2u;      // ... of the segments that continue through a cutout
static const uint kCostShadowTrace = 3u;      // shadow-ray queries (opaque any hit, non-opaque walk)
static const uint kCostPrepare = 4u;          // shading point set-up (with inlined materials: the MDL init)
static const uint kCostSample = 5u;           // material sample calls (a whole callable: sample and evaluate)
static const uint kCostEvaluate = 6u;         // material evaluate calls (split callables, inlined evaluation)
static const uint kCostCutoutMaterial = 7u;   // set-up and material calls of hits that turn out cutout crossings
static const uint kCostCutoutOpacity = 8u;    // cutout opacity of shadow-ray crossings
static const uint kCostLight = 9u;            // light choice and light samples (next-event estimation)
static const uint kCostEnvironment = 10u;     // dome radiance of escaped paths
static const uint kCostMedium = 11u;          // segments inside media, the trace excluded (random walks)
static const uint kCostWarpWait = 12u;        // from the end of the thread's path to the end of the sample:
                                              // waiting for the other threads of its warp
static const uint kCostReorder = 13u;         // shader execution reordering before material calls
static const uint kCostStages = 14u;

// Counts.
static const uint kCountSamples = 0u;
static const uint kCountTraces = 1u;          // closest-hit traces of path segments (cutout re-traces included)
static const uint kCountCutoutCrossings = 2u; // surface hits the path crosses as a cutout
static const uint kCountShadowRays = 3u;      // shadow rays (visibility tests)
static const uint kCountShadowTraces = 4u;    // their ray queries
static const uint kCountMaterialCalls = 5u;   // material shade calls (sample, evaluate-only)
static const uint kCountCutoutCalls = 6u;     // cutout opacity queries of shadow rays
static const uint kCountSurfaceHits = 7u;     // surface hits shaded (bounces and cutout crossings)
static const uint kCountClockSkips = 8u;      // intervals dropped because the clock went backwards
static const uint kCostCounts = 9u;

// Words per pixel.
static const uint kCostEntries = 2u * kCostStages + kCostCounts;
