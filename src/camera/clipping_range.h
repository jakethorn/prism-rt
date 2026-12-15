#pragma once

// The clipping range every front end applies to a camera before it traces:
// the Session (command line, SDK, Python) and the Hydra pass camera.

#include <cmath>

namespace prism::camera {

// The far plane that stands for "no far plane": the largest the rays support.
inline constexpr float kUnboundedFarClip = 1.0e30f;

// A far plane that is infinite, NaN or not beyond the near plane gives a
// projection with NaN or inverted depth entries. A host that derives its
// camera from a view and projection matrix (usdview's free camera) hands
// over a far of -inf when the matrix came from a huge far clip such as
// 1e30, whose depth terms do not determine the far plane. The far plane is
// then infinite for our purposes: it becomes kUnboundedFarClip. Returns true
// when the range was repaired.
//
// `projection` (optional, indexed [row][column], as GfMatrix4d and
// prism::Matrix4d): a matrix whose depth entries depend on the clipping
// range; they are rewritten for the repaired range. Only the depth terms
// change, so the image plane stays as given.
template <class Matrix>
bool RepairClippingRange(float& nearClip, float& farClip, bool orthographic, Matrix* projection = nullptr)
{
    if (std::isfinite(farClip) && farClip > nearClip) return false;
    farClip = kUnboundedFarClip;
    if (projection) {
        const double n = nearClip, f = kUnboundedFarClip;
        Matrix& m = *projection;
        if (orthographic) {
            m[2][2] = -2.0 / (f - n);
            m[3][2] = -(f + n) / (f - n);
        } else {
            m[2][2] = -(f + n) / (f - n);
            m[3][2] = -2.0 * f * n / (f - n);
        }
    }
    return true;
}

} // namespace prism::camera
