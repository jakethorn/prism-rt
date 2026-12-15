// USD cameras as public CameraDescs (include/prism/usd.h).

#include <prism/usd.h>

#include "gf_convert.h"

#include "motion/motion.h"

#include <pxr/base/gf/interval.h>
#include <pxr/usd/usdGeom/camera.h>
#include <pxr/usd/usdGeom/xformCache.h>

#include <algorithm>
#include <cmath>

namespace prism::usd {

CameraDesc CameraFromGf(pxr::GfCamera const& camera)
{
    CameraDesc desc;
    desc.cameraToWorld = Constant(ToMatrix4d(camera.GetTransform()));
    desc.projection = camera.GetProjection() == pxr::GfCamera::Orthographic ? CameraDesc::Projection::Orthographic
                                                                            : CameraDesc::Projection::Perspective;
    desc.focalLength = camera.GetFocalLength();
    desc.horizontalAperture = camera.GetHorizontalAperture();
    desc.verticalAperture = camera.GetVerticalAperture();
    desc.horizontalApertureOffset = camera.GetHorizontalApertureOffset();
    desc.verticalApertureOffset = camera.GetVerticalApertureOffset();
    // The clipping range as the Hydra delegate repairs it (src/hydra/pass_camera.h):
    // a negative or NaN near plane is 0, and an infinite far plane, or one not
    // beyond the near plane, is the largest far plane the rays support.
    const pxr::GfRange1f clipping = camera.GetClippingRange();
    desc.nearClip = std::max(0.0f, clipping.GetMin());
    desc.farClip = clipping.GetMax();
    if (!(std::isfinite(desc.farClip) && desc.farClip > desc.nearClip)) desc.farClip = 1.0e30f;
    desc.fStop = camera.GetFStop();
    desc.focusDistance = camera.GetFocusDistance();
    return desc;
}

CameraDesc LoadCamera(pxr::UsdStageRefPtr const& stage, pxr::SdfPath const& path, pxr::UsdTimeCode time,
                      Shutter const& motion)
{
    const pxr::UsdGeomCamera authored(stage ? stage->GetPrimAtPath(path) : pxr::UsdPrim());
    if (!authored) throw Error(ErrorCode::NotFound, "Not a USD camera: " + path.GetString());
    CameraDesc desc = CameraFromGf(authored.GetCamera(time));
    const float scale = authored.ComputeLinearExposureScale(time);
    desc.exposureScale = std::isfinite(scale) ? scale : 1.0f;
    if (authored.GetShutterOpenAttr().HasAuthoredValue() || authored.GetShutterCloseAttr().HasAuthoredValue()) {
        double open = 0.0, close = 0.0;
        authored.GetShutterOpenAttr().Get(&open, time);
        authored.GetShutterCloseAttr().Get(&close, time);
        desc.shutter = Shutter{open, close};
    }
    if (motion::Open(motion) && time.IsNumeric()) {
        // The camera's world transform at uniform times over the shutter:
        // enough steps for the authored samples of its transforms (and its
        // ancestors') inside it.
        const double frame = time.GetValue();
        const pxr::GfInterval interval(frame + motion.open, frame + motion.close);
        std::vector<double> inner;
        for (pxr::UsdPrim prim = authored.GetPrim(); prim && !prim.IsPseudoRoot(); prim = prim.GetParent()) {
            pxr::UsdGeomXformable xformable(prim);
            if (!xformable) continue;
            bool resets = false;
            for (auto const& op : xformable.GetOrderedXformOps(&resets)) {
                std::vector<double> times;
                op.GetAttr().GetTimeSamplesInInterval(interval, &times);
                for (double t : times) inner.push_back(t - frame);
            }
            if (resets) break;
        }
        const unsigned steps = motion::StepCount(motion, inner);
        Sampled<Matrix4d> samples;
        bool moves = false;
        for (unsigned k = 0; k < steps; ++k) {
            const double offset = motion::StepTime(motion, k, steps);
            pxr::UsdGeomXformCache transforms(pxr::UsdTimeCode(time.GetValue() + offset));
            const Matrix4d world = ToMatrix4d(transforms.GetLocalToWorldTransform(authored.GetPrim()));
            if (!samples.empty() && !(world == samples.front().value)) moves = true;
            samples.push_back({offset, world});
        }
        if (moves) desc.cameraToWorld = std::move(samples);
    }
    return desc;
}

} // namespace prism::usd
