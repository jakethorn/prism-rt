#pragma once

// Camera rays of the shared path tracer (camera_rays.h), in single precision.
// Included by path_tracer.h.

#include "types.h"

struct CameraParams {
    float4 inverseProjection[4]; // rows, row-vector convention
    float4 cameraToWorld[4];
    float nearClip;
    float farClip;
    float apertureRadius;
    float focusDistance;
    bool orthographic;
};

inline float4 transformRows(float4 p, float4 r0, float4 r1, float4 r2, float4 r3)
{
    return r0 * p.x + r1 * p.y + r2 * p.z + r3 * p.w;
}

inline bool hasLens(CameraParams camera)
{
    return !camera.orthographic && camera.apertureRadius > 0.0f && camera.focusDistance > 0.0f;
}

// C++ defines it in shaders/integrator/cpp/hlsl_math.h.
#ifndef PRISM_FORCEINLINE
#define PRISM_FORCEINLINE inline
#endif

// MakeCameraRayWithLens; useLens false for the pinhole ray. Expanded in
// place: a sample makes three (the ray and its two differentials), which
// share half of their terms and need no clip range for the differentials.
PRISM_FORCEINLINE Ray cameraRay(CameraParams camera, float sx, float sy, uint width, uint height, bool useLens,
                     float2 lens)
{
    const float nx = 2.0f * sx / float(width) - 1.0f;
    const float ny = 1.0f - 2.0f * sy / float(height);
    float4 p = transformRows(float4(nx, ny, -1.0f, 1.0f), camera.inverseProjection[0],
                             camera.inverseProjection[1], camera.inverseProjection[2],
                             camera.inverseProjection[3]);
    if (abs(p.w) > 1e-12f) p = p / p.w;
    float3 originCamera = 0.0f;
    float3 directionCamera;
    if (camera.orthographic) {
        originCamera = float3(p.x, p.y, 0.0f);
        directionCamera = float3(0.0f, 0.0f, -1.0f);
    } else {
        directionCamera = normalize(float3(p.x, p.y, p.z));
    }
    if (useLens && hasLens(camera)) {
        const float focusT = camera.focusDistance / max(1e-8f, -directionCamera.z);
        const float3 focus = directionCamera * focusT;
        originCamera = float3(lens.x * camera.apertureRadius, lens.y * camera.apertureRadius, 0.0f);
        directionCamera = normalize(focus - originCamera);
    }
    const float4 o = transformRows(float4(originCamera, 1.0f), camera.cameraToWorld[0], camera.cameraToWorld[1],
                                   camera.cameraToWorld[2], camera.cameraToWorld[3]);
    const float4 d = transformRows(float4(directionCamera, 0.0f), camera.cameraToWorld[0], camera.cameraToWorld[1],
                                   camera.cameraToWorld[2], camera.cameraToWorld[3]);
    Ray ray = makeRay(float3(o.x, o.y, o.z), normalize(float3(d.x, d.y, d.z)));
    const float dz = max(1e-8f, -directionCamera.z);
    ray.tnear = max(0.0f, camera.nearClip) / dz;
    ray.tfar = camera.farClip / dz;
    return ray;
}
