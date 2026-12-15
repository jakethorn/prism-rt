// The studio backdrop from the subject's bounds (backdrop_geometry.h).
#include "backdrop_geometry.h"

#include <algorithm>
#include <cmath>

namespace prism::backdrop {

namespace {

constexpr double kPi = 3.14159265358979323846;
double Radians(double degrees) { return degrees * kPi / 180.0; }

double Dot(Vec3d const& a, Vec3d const& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3d Cross(Vec3d const& a, Vec3d const& b)
{
    return Vec3d(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
Vec3d Normalized(Vec3d const& v)
{
    const double length = std::sqrt(Dot(v, v));
    return length > 0 ? v / length : v;
}

// Backdrop coordinates: u along `right`, v along `up`, w along `front` (from
// the wall towards the viewer); (right, up, front) is right-handed.
struct Frame {
    Vec3d origin, right, up, front;
    Vec3d world(double u, double v, double w) const { return origin + right * u + up * v + front * w; }
    Vec3d local(Vec3d const& p) const
    {
        const Vec3d d = p - origin;
        return Vec3d(Dot(d, right), Dot(d, up), Dot(d, front));
    }
};

// The bounds in the backdrop's frame: origin under their centre on the
// floor, which is kFloorOffset S below their bottom.
struct Placed {
    Frame frame;
    double u0 = 0, u1 = 0, height = 0, w0 = 0, w1 = 0;
    double size = 0;
    Vec3d target;  // the aim point: the centre of the bounds' footprint at half their height
};

Placed Place(Bounds const& bounds, UpAxis upAxis, double azimuth)
{
    Placed p;
    Frame& f = p.frame;
    if (upAxis == UpAxis::Z) {
        f.up = Vec3d(0, 0, 1);
        f.front = Vec3d(0, -1, 0);
    } else {
        f.up = Vec3d(0, 1, 0);
        f.front = Vec3d(0, 0, 1);
    }
    f.right = Normalized(Cross(f.up, f.front));
    if (azimuth != 0.0) {
        // Turned about the up axis (counter-clockwise seen from above). The
        // bounds' corners are measured in the turned frame below.
        const double a = Radians(azimuth);
        f.front = Normalized(f.front * std::cos(a) + f.right * std::sin(a));
        f.right = Normalized(Cross(f.up, f.front));
    }
    const Vec3d lo(bounds.min[0], bounds.min[1], bounds.min[2]);
    const Vec3d hi(bounds.max[0], bounds.max[1], bounds.max[2]);
    const Vec3d center = (lo + hi) * 0.5;
    f.origin = center;
    double v0 = 1e300, v1 = -1e300;
    p.u0 = p.w0 = 1e300;
    p.u1 = p.w1 = -1e300;
    for (int i = 0; i < 8; ++i) {
        const Vec3d corner((i & 1) ? hi[0] : lo[0], (i & 2) ? hi[1] : lo[1], (i & 4) ? hi[2] : lo[2]);
        const Vec3d l = f.local(corner);
        p.u0 = std::min(p.u0, l[0]);
        p.u1 = std::max(p.u1, l[0]);
        v0 = std::min(v0, l[1]);
        v1 = std::max(v1, l[1]);
        p.w0 = std::min(p.w0, l[2]);
        p.w1 = std::max(p.w1, l[2]);
    }
    p.size = std::max({p.u1 - p.u0, v1 - v0, p.w1 - p.w0});
    f.origin = center + f.up * (v0 - kFloorOffset * p.size);
    p.height = v1 - v0 + kFloorOffset * p.size;
    p.target = f.world(0.5 * (p.u0 + p.u1), 0.5 * p.height, 0.5 * (p.w0 + p.w1));
    return p;
}

// The transform (row vectors) whose -Z looks from eye at target.
Matrix4d LookAt(Vec3d const& eye, Vec3d const& target, Vec3d const& up)
{
    const Vec3d forward = Normalized(target - eye);
    Vec3d right = Cross(forward, up);
    if (Dot(right, right) < 1e-18) right = Cross(forward, Vec3d(1, 0, 0));
    right = Normalized(right);
    const Vec3d cameraUp = Normalized(Cross(right, forward));
    return Matrix4d(right[0], right[1], right[2], 0, cameraUp[0], cameraUp[1], cameraUp[2], 0, -forward[0],
                    -forward[1], -forward[2], 0, eye[0], eye[1], eye[2], 1);
}

// A direction at an azimuth from the front (positive towards `right`) and an
// elevation above the floor.
Vec3d Direction(Frame const& f, double azimuth, double elevation)
{
    const double a = Radians(azimuth), e = Radians(elevation);
    return Normalized(f.right * (std::sin(a) * std::cos(e)) + f.up * std::sin(e) +
                      f.front * (std::cos(a) * std::cos(e)));
}

// The framing camera: 25 degrees from the front towards `right`, 12 degrees
// above the floor, a 50 mm lens on a 36 mm wide back, the bounds' corners
// within 80 % of the image.
constexpr double kCameraAzimuth = 25.0, kCameraElevation = 12.0;
constexpr double kFocalLength = 50.0, kApertureWidth = 36.0, kFill = 0.8;

} // namespace

Look LookOf(BackdropStyle style)
{
    if (style == BackdropStyle::Dark)
        return {Color3(0.05f, 0.055f, 0.06f), Color3(0.06f, 0.055f, 0.05f), Color3(1.0f, 0.88f, 0.75f), 55.0, 35.0, 4.0};
    return {Color3(0.55f), Color3(0.3f), Color3(0.9f, 0.95f, 1.0f), -40.0, 45.0, 6.0};
}

bool Usable(Bounds const& bounds)
{
    if (bounds.empty()) return false;
    double size = 0;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(bounds.min[i]) || !std::isfinite(bounds.max[i])) return false;
        size = std::max(size, bounds.max[i] - bounds.min[i]);
    }
    return size > 0;
}

static void CheckAzimuth(double azimuth)
{
    if (!std::isfinite(azimuth))
        throw Error(ErrorCode::InvalidArgument, "backdrop: the azimuth must be a finite number of degrees");
}

Geometry Make(Bounds const& bounds, BackdropStyle style, UpAxis upAxis, double azimuth, BackdropShape shape)
{
    CheckAzimuth(azimuth);
    if (!Usable(bounds))
        throw Error(ErrorCode::InvalidArgument, "backdrop: the bounds are empty, not finite or a single point");
    if (style == BackdropStyle::None) throw Error(ErrorCode::InvalidArgument, "backdrop: no style");
    const Placed p = Place(bounds, upAxis, azimuth);
    const double s = p.size;
    const Look look = LookOf(style);
    Geometry g;
    g.size = s;
    g.surface = look.surface;
    g.dome = look.dome;

    // The profile from the front of the floor to the top of the wall, as
    // (w, v, normal w, normal v): floor, a quarter circle, wall.
    const double uMin = p.u0 - kSideMargin * s, uMax = p.u1 + kSideMargin * s;
    const double wall = p.w0 - kBackMargin * s;
    const double front = p.w1 + kFrontMargin * s;
    const double top = p.height + kWallHeight * s;
    const double radius = std::max(0.0, std::min({kFillet * s, p.w0 - wall, 0.95 * top}));
    struct Point { double w, v, nw, nv; };
    std::vector<Point> profile{{front, 0, 0, 1}};
    if (shape == BackdropShape::Wall) {
        // The floor runs to where the curve would start, then a flat wall.
        profile.push_back({wall + radius, 0, 0, 1});
        profile.push_back({wall + radius, 0, 1, 0});
        profile.push_back({wall + radius, top, 1, 0});
    } else {
        for (int i = 0; i <= kFilletSegments; ++i) {
            const double a = 0.5 * kPi * i / kFilletSegments;  // 0 on the floor, pi/2 on the wall
            profile.push_back({wall + radius - radius * std::sin(a), radius - radius * std::cos(a), std::sin(a), std::cos(a)});
        }
        profile.push_back({wall, top, 1, 0});
    }
    for (Point const& point : profile)
        for (double u : {uMin, uMax}) {
            const Vec3d position = p.frame.world(u, point.v, point.w);
            const Vec3d normal = Normalized(p.frame.front * point.nw + p.frame.up * point.nv);
            for (int c = 0; c < 3; ++c) {
                g.points.push_back(float(position[size_t(c)]));
                g.normals.push_back(float(normal[size_t(c)]));
            }
        }
    for (int i = 0; i + 1 < int(profile.size()); ++i) {
        // The wall's corner repeats a point with a new normal: no area.
        if (profile[size_t(i)].w == profile[size_t(i + 1)].w && profile[size_t(i)].v == profile[size_t(i + 1)].v) continue;
        const int a = 2 * i, b = 2 * i + 1, c = 2 * (i + 1) + 1, d = 2 * (i + 1);
        // Counter-clockwise seen from the front and above: towards the subject.
        g.indices.insert(g.indices.end(), {a, b, c, a, c, d});
    }

    // The key light: 2 S from the aim point, 0.75 S square, normalized
    // (radiance intensity / area), so the irradiance at the aim point is
    // about intensity / distance^2 whatever the scene's scale.
    const double distance = 2.0 * s;
    const Vec3d position = p.target + Direction(p.frame, look.keyAzimuth, look.keyElevation) * distance;
    g.key.transform = LookAt(position, p.target, p.frame.up);
    g.key.width = g.key.height = float(0.75 * s);
    g.key.intensity = float(look.keyIrradiance * distance * distance);
    g.key.color = look.keyColor;
    return g;
}

double FacingTurn(Bounds const& bounds, UpAxis upAxis, std::array<double, 3> const& viewpoint)
{
    for (double c : viewpoint)
        if (!std::isfinite(c))
            throw Error(ErrorCode::InvalidArgument, "backdrop: the facing viewpoint must be finite");
    if (!Usable(bounds))
        throw Error(ErrorCode::InvalidArgument, "backdrop: the bounds are empty, not finite or a single point");
    const Frame f = Place(bounds, upAxis, 0.0).frame;
    const Vec3d center = (Vec3d(bounds.min[0], bounds.min[1], bounds.min[2]) +
                          Vec3d(bounds.max[0], bounds.max[1], bounds.max[2])) * 0.5;
    const Vec3d d = Vec3d(viewpoint[0], viewpoint[1], viewpoint[2]) - center;
    // A turn of a moves the front to front cos a + right sin a: 90 faces
    // `right`, 180 the back, 270 the left.
    const double w = Dot(d, f.front), u = Dot(d, f.right);
    const double reach[4] = {w, u, -w, -u};
    int best = 0;
    for (int k = 1; k < 4; ++k)
        if (reach[k] > reach[best]) best = k;
    return 90.0 * best;
}

CameraDesc Camera(Bounds const& bounds, UpAxis upAxis, double aspectRatio, double azimuth)
{
    CheckAzimuth(azimuth);
    if (!Usable(bounds))
        throw Error(ErrorCode::InvalidArgument, "backdrop: the bounds are empty, not finite or a single point");
    if (!(aspectRatio > 0) || !std::isfinite(aspectRatio))
        throw Error(ErrorCode::InvalidArgument, "backdrop: the aspect ratio must be positive");
    const Placed p = Place(bounds, upAxis, azimuth);
    const Vec3d toCamera = Direction(p.frame, kCameraAzimuth, kCameraElevation);
    const Vec3d forward = -toCamera;
    const Vec3d right = Normalized(Cross(forward, p.frame.up));
    const Vec3d cameraUp = Normalized(Cross(right, forward));
    const double apertureHeight = kApertureWidth / aspectRatio;
    const double tanH = 0.5 * kApertureWidth / kFocalLength * kFill;
    const double tanV = 0.5 * apertureHeight / kFocalLength * kFill;
    double distance = 0.1 * p.size;
    for (int i = 0; i < 8; ++i) {
        const double u = (i & 1) ? p.u1 : p.u0, v = (i & 2) ? p.height : 0.0, w = (i & 4) ? p.w1 : p.w0;
        const Vec3d d = p.frame.world(u, v, w) - p.target;
        const double x = Dot(d, right), y = Dot(d, cameraUp), z = Dot(d, forward);
        distance = std::max({distance, std::abs(x) / tanH - z, std::abs(y) / tanV - z});
    }
    CameraDesc camera;
    camera.cameraToWorld = Constant(LookAt(p.target + toCamera * distance, p.target, p.frame.up));
    camera.projection = CameraDesc::Projection::Perspective;
    camera.focalLength = float(kFocalLength);
    camera.horizontalAperture = float(kApertureWidth);
    camera.verticalAperture = float(apertureHeight);
    camera.nearClip = float(0.01 * distance);
    camera.farClip = float(100.0 * (distance + (kSideMargin + kFrontMargin + kWallHeight + 2.0) * p.size));
    camera.fStop = 0;
    camera.focusDistance = float(distance);
    return camera;
}

} // namespace prism::backdrop
