#pragma once

// The pixel-centre primary hit of a pixel on the host's scene (Embree): the
// hit every geometric output (depth, normals, positions, ids) is resolved
// from, in the one-shot render and in every device's passes. The GPU devices
// trace their colour on the GPU but take these hits from the host, so the
// geometric outputs are the same on every device and in every front end
// (a hardware intersector rounds hit distances differently).

#include "camera/camera_rays.h"
#include "scene/scene_manager.h"

namespace prism::device {

inline RayHit PixelCenterHit(SceneManager& scene, CameraRayParameters const& camera, unsigned x, unsigned y,
                             unsigned width, unsigned height, bool culling)
{
    return scene.castRayCulled(MakeCameraRayWithLens(camera, float(x) + 0.5f, float(y) + 0.5f, width, height, nullptr),
                               culling);
}

} // namespace prism::device
