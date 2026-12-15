#pragma once

// Motion blur's time helpers (docs/motion_blur.md), std-only and header-only
// so the core, the Hydra delegate and the tests share them:
// - the shutter and when it is open;
// - the sample of a Sampled<> nearest to a time, and the two samples that
//   bracket a time (held before the first and after the last, as USD holds
//   values);
// - transforms interpolated through a decomposition (translation, rotation
//   quaternion, upper-triangular scale and shear: Embree's
//   RTC_FORMAT_QUATERNION_DECOMPOSITION), so rotations do not shrink;
// - the uniform steps of a shutter (at most kMaxSteps) that authored
//   samples are resampled onto;
// - points moved by velocities and accelerations, as
//   UsdGeomPointBased::ComputePointsAtTime does.
//
// Times are offsets from the frame time in time codes;
// velocities are per second (SceneOptions::timeCodesPerSecond).

#include <prism/types.h>

#include "prism/math/matrix4d.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace prism::motion {

// At most this many time steps (docs/motion_blur.md).
constexpr unsigned kMaxSteps = 8;

// A shutter blurs when it is open: finite, with close after open.
inline bool Open(Shutter const& shutter)
{
    return std::isfinite(shutter.open) && std::isfinite(shutter.close) && shutter.close > shutter.open;
}

// The time of shutter fraction u in [0, 1].
inline double TimeAt(Shutter const& shutter, double u) { return shutter.open + (shutter.close - shutter.open) * u; }

// The index of the sample nearest `time` (the first of equally near ones);
// 0 for no samples.
template <class T>
size_t NearestIndex(Sampled<T> const& samples, double time = 0.0)
{
    size_t best = 0;
    for (size_t i = 1; i < samples.size(); ++i)
        if (std::abs(samples[i].time - time) < std::abs(samples[best].time - time)) best = i;
    return best;
}

// Whether the samples hold more than one distinct time.
template <class T>
bool Animated(Sampled<T> const& samples)
{
    for (size_t i = 1; i < samples.size(); ++i)
        if (samples[i].time != samples[0].time) return true;
    return false;
}

// The samples around `time`: value = lerp(samples[lower], samples[upper],
// weight). Samples are sorted by time; outside them the first or last holds
// (lower == upper).
struct Bracket {
    size_t lower = 0, upper = 0;
    double weight = 0.0;
};

template <class T>
Bracket BracketOf(Sampled<T> const& samples, double time)
{
    Bracket b;
    if (samples.empty()) return b;
    if (time <= samples.front().time) return b;
    if (time >= samples.back().time) {
        b.lower = b.upper = samples.size() - 1;
        return b;
    }
    size_t upper = 1;
    while (upper < samples.size() && samples[upper].time < time) ++upper;
    if (upper >= samples.size()) upper = samples.size() - 1;
    b.lower = upper - 1;
    b.upper = upper;
    const double span = samples[upper].time - samples[b.lower].time;
    b.weight = span > 0.0 ? (time - samples[b.lower].time) / span : 0.0;
    if (b.weight >= 1.0) b.lower = b.upper, b.weight = 0.0;
    return b;
}

// ── Transforms

// A transform as Embree's quaternion decomposition reads it (column
// vectors): p' = T * R * (S * p + shift), with S upper triangular (scale,
// skew) and the shift a pivot applied before the rotation.
struct Decomposition {
    double scale[3] = {1.0, 1.0, 1.0};
    double skew[3] = {0.0, 0.0, 0.0};      // xy, xz, yz
    double shift[3] = {0.0, 0.0, 0.0};
    double quaternion[4] = {1.0, 0.0, 0.0, 0.0};  // r, i, j, k
    double translation[3] = {0.0, 0.0, 0.0};
    bool valid = false;  // false: singular (interpolated as matrices)
};

// Matrix4d is row-vector (p' = p * M): the linear part's columns for column
// vectors are its rows.
inline Decomposition Decompose(Matrix4d const& m)
{
    Decomposition d;
    for (int i = 0; i < 3; ++i) d.translation[i] = m[3][i];
    Vec3d c0(m[0][0], m[0][1], m[0][2]), c1(m[1][0], m[1][1], m[1][2]), c2(m[2][0], m[2][1], m[2][2]);
    const double s00 = c0.length();
    if (!(s00 > 1e-300)) return d;
    const Vec3d q0 = c0 / s00;
    const double s01 = q0.dot(c1);
    Vec3d u1 = c1 - q0 * s01;
    const double s11 = u1.length();
    if (!(s11 > 1e-300)) return d;
    const Vec3d q1 = u1 / s11;
    const double s02 = q0.dot(c2), s12 = q1.dot(c2);
    Vec3d u2 = c2 - q0 * s02 - q1 * s12;
    double s22 = u2.length();
    if (!(s22 > 1e-300)) return d;
    Vec3d q2 = u2 / s22;
    // A mirror: a proper rotation and a negative z scale.
    if (cross(q0, q1).dot(q2) < 0.0) {
        q2 = -q2;
        s22 = -s22;
    }
    d.scale[0] = s00;
    d.scale[1] = s11;
    d.scale[2] = s22;
    d.skew[0] = s01;
    d.skew[1] = s02;
    d.skew[2] = s12;
    // The rotation's columns are q0, q1, q2: R[r][c] = q_c[r].
    const double r00 = q0[0], r10 = q0[1], r20 = q0[2];
    const double r01 = q1[0], r11 = q1[1], r21 = q1[2];
    const double r02 = q2[0], r12 = q2[1], r22 = q2[2];
    const double trace = r00 + r11 + r22;
    double w, x, y, z;
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        w = 0.25 * s;
        x = (r21 - r12) / s;
        y = (r02 - r20) / s;
        z = (r10 - r01) / s;
    } else if (r00 > r11 && r00 > r22) {
        const double s = std::sqrt(1.0 + r00 - r11 - r22) * 2.0;
        w = (r21 - r12) / s;
        x = 0.25 * s;
        y = (r01 + r10) / s;
        z = (r02 + r20) / s;
    } else if (r11 > r22) {
        const double s = std::sqrt(1.0 + r11 - r00 - r22) * 2.0;
        w = (r02 - r20) / s;
        x = (r01 + r10) / s;
        y = 0.25 * s;
        z = (r12 + r21) / s;
    } else {
        const double s = std::sqrt(1.0 + r22 - r00 - r11) * 2.0;
        w = (r10 - r01) / s;
        x = (r02 + r20) / s;
        y = (r12 + r21) / s;
        z = 0.25 * s;
    }
    const double n = std::sqrt(w * w + x * x + y * y + z * z);
    d.quaternion[0] = w / n;
    d.quaternion[1] = x / n;
    d.quaternion[2] = y / n;
    d.quaternion[3] = z / n;
    d.valid = std::isfinite(n) && n > 0.0;
    return d;
}

inline Matrix4d Compose(Decomposition const& d)
{
    const double w = d.quaternion[0], x = d.quaternion[1], y = d.quaternion[2], z = d.quaternion[3];
    // R for column vectors.
    const double R[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                            {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                            {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    const double S[3][3] = {{d.scale[0], d.skew[0], d.skew[1]}, {0.0, d.scale[1], d.skew[2]}, {0.0, 0.0, d.scale[2]}};
    Matrix4d m;
    // L = R * S (column vectors); the row-vector matrix holds L transposed.
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            double v = 0.0;
            for (int k = 0; k < 3; ++k) v += R[r][k] * S[k][c];
            m[size_t(c)][r] = v;
        }
    // The translation: R * shift + T.
    for (int i = 0; i < 3; ++i) {
        m[size_t(i)][3] = 0.0;
        m[3][i] = d.translation[i] + R[i][0] * d.shift[0] + R[i][1] * d.shift[1] + R[i][2] * d.shift[2];
    }
    m[3][3] = 1.0;
    return m;
}

// The Hamilton product a * b (the rotation a after b, column vectors).
inline void QuaternionProduct(double const a[4], double const b[4], double out[4])
{
    out[0] = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
    out[1] = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
    out[2] = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
    out[3] = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
}

// The decomposition of `pivot` then `world` (row vectors: p * pivot * world)
// that keeps the rotation of `world` and puts `pivot` in the scale, skew and
// shift: interpolating it between two worlds interpolates the worlds as
// their own decompositions do (a rotation keeps its pivot), for geometry
// that is in `pivot`'s input space (a mesh baked into world space with the
// inverse of its frame-time transform as the pivot). Exact while the scale
// and skew of `world` do not change; otherwise close to it.
inline Decomposition DecomposeAbout(Matrix4d const& world, Matrix4d const& pivot)
{
    const Decomposition w = Decompose(world);
    if (!w.valid) return Decompose(pivot * world);
    // S (upper triangular, column vectors) of `world`, and pivot's linear
    // part Lb and translation tb (column vectors: Lb[r][c] = pivot[c][r]).
    const double S[3][3] = {{w.scale[0], w.skew[0], w.skew[1]}, {0.0, w.scale[1], w.skew[2]}, {0.0, 0.0, w.scale[2]}};
    double C[3][3];  // S * Lb
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            double v = 0.0;
            for (int k = 0; k < 3; ++k) v += S[r][k] * pivot[size_t(c)][k];
            C[r][c] = v;
        }
    double Stb[3];
    for (int r = 0; r < 3; ++r) Stb[r] = S[r][0] * pivot[3][0] + S[r][1] * pivot[3][1] + S[r][2] * pivot[3][2];
    // C = Q * U: the decomposition of C as a linear map.
    Matrix4d linear;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) linear[size_t(c)][r] = C[r][c];
    const Decomposition q = Decompose(linear);
    if (!q.valid) return Decompose(pivot * world);
    Decomposition d;
    for (int i = 0; i < 3; ++i) {
        d.scale[i] = q.scale[i];
        d.skew[i] = q.skew[i];
        d.translation[i] = w.translation[i];
    }
    QuaternionProduct(w.quaternion, q.quaternion, d.quaternion);
    // shift = Q^T * (S * tb).
    const double x = q.quaternion[1], y = q.quaternion[2], z = q.quaternion[3], s = q.quaternion[0];
    const double Q[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * s), 2 * (x * z + y * s)},
                            {2 * (x * y + z * s), 1 - 2 * (x * x + z * z), 2 * (y * z - x * s)},
                            {2 * (x * z - y * s), 2 * (y * z + x * s), 1 - 2 * (x * x + y * y)}};
    for (int i = 0; i < 3; ++i) d.shift[i] = Q[0][i] * Stb[0] + Q[1][i] * Stb[1] + Q[2][i] * Stb[2];
    d.valid = true;
    return d;
}

// Spherical interpolation along the shorter arc.
inline void Slerp(double const a[4], double const b[4], double t, double out[4])
{
    double bb[4] = {b[0], b[1], b[2], b[3]};
    double cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (cosine < 0.0) {
        cosine = -cosine;
        for (double& v : bb) v = -v;
    }
    double wa, wb;
    if (cosine > 0.9999995) {
        wa = 1.0 - t;
        wb = t;
    } else {
        const double angle = std::acos(std::min(1.0, cosine));
        const double s = std::sin(angle);
        wa = std::sin((1.0 - t) * angle) / s;
        wb = std::sin(t * angle) / s;
    }
    double n = 0.0;
    for (int i = 0; i < 4; ++i) {
        out[i] = wa * a[i] + wb * bb[i];
        n += out[i] * out[i];
    }
    n = std::sqrt(n);
    if (n > 0.0)
        for (int i = 0; i < 4; ++i) out[i] /= n;
}

inline Decomposition Interpolate(Decomposition const& a, Decomposition const& b, double t)
{
    Decomposition d;
    d.valid = a.valid && b.valid;
    for (int i = 0; i < 3; ++i) {
        d.scale[i] = a.scale[i] + (b.scale[i] - a.scale[i]) * t;
        d.skew[i] = a.skew[i] + (b.skew[i] - a.skew[i]) * t;
        d.shift[i] = a.shift[i] + (b.shift[i] - a.shift[i]) * t;
        d.translation[i] = a.translation[i] + (b.translation[i] - a.translation[i]) * t;
    }
    Slerp(a.quaternion, b.quaternion, t, d.quaternion);
    return d;
}

inline Matrix4d Lerp(Matrix4d const& a, Matrix4d const& b, double t)
{
    Matrix4d m;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) m[size_t(r)][c] = a[size_t(r)][c] + (b[size_t(r)][c] - a[size_t(r)][c]) * t;
    return m;
}

// Whether two transforms differ in rotation (quaternion decomposition needed
// for their interpolation not to shrink).
inline bool Rotates(Decomposition const& a, Decomposition const& b)
{
    if (!a.valid || !b.valid) return false;
    const double cosine = std::abs(a.quaternion[0] * b.quaternion[0] + a.quaternion[1] * b.quaternion[1] +
                                   a.quaternion[2] * b.quaternion[2] + a.quaternion[3] * b.quaternion[3]);
    return cosine < 1.0 - 1e-12;
}

// a and b at fraction t: by decomposition when they rotate apart, otherwise
// entry by entry (which is exact for translations and scales).
inline Matrix4d InterpolateTransform(Matrix4d const& a, Matrix4d const& b, double t)
{
    if (t <= 0.0) return a;
    if (t >= 1.0) return b;
    const Decomposition da = Decompose(a), db = Decompose(b);
    if (!Rotates(da, db)) return Lerp(a, b, t);
    return Compose(Interpolate(da, db, t));
}

// A sampled transform at `time` (bracketing; held outside the samples).
inline Matrix4d TransformAt(Sampled<Matrix4d> const& samples, double time)
{
    if (samples.empty()) return Matrix4d();
    const Bracket b = BracketOf(samples, time);
    if (b.lower == b.upper || b.weight == 0.0) return samples[b.lower].value;
    return InterpolateTransform(samples[b.lower].value, samples[b.upper].value, b.weight);
}

// ── Steps

// The time of step k of `count` uniform steps over the shutter.
inline double StepTime(Shutter const& shutter, unsigned k, unsigned count)
{
    if (count <= 1) return shutter.open;
    if (k + 1 == count) return shutter.close;
    return TimeAt(shutter, double(k) / double(count - 1));
}

// How many uniform steps over the shutter resample authored sample times:
// enough for the closest pair of distinct times inside the shutter (and its
// ends) to fall on different steps, between 2 and kMaxSteps. `minimum`
// raises it (accelerated velocities).
inline unsigned StepCount(Shutter const& shutter, std::vector<double> times, unsigned minimum = 2)
{
    const double span = shutter.close - shutter.open;
    if (!(span > 0.0)) return 1;
    times.push_back(shutter.open);
    times.push_back(shutter.close);
    for (double& t : times) t = std::clamp(t, shutter.open, shutter.close);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    double gap = span;
    for (size_t i = 1; i < times.size(); ++i) gap = std::min(gap, times[i] - times[i - 1]);
    double count = std::ceil(span / std::max(gap, span * 1e-6) - 1e-9) + 1.0;
    count = std::max(count, double(minimum));
    return unsigned(std::clamp(count, 2.0, double(kMaxSteps)));
}

// A transform over `count` uniform steps of a shutter, as Embree
// interpolates time-stepped instances over ray times [0, 1]: entry by entry
// between matrices, or, when it rotates, by its decompositions
// (RTC_FORMAT_QUATERNION_DECOMPOSITION).
struct TransformSteps {
    std::vector<Matrix4d> matrices;
    std::vector<Decomposition> decompositions;  // per step when `quaternion`
    bool quaternion = false;

    size_t size() const { return matrices.size(); }
    bool empty() const { return matrices.empty(); }
    size_t bytes() const
    {
        return matrices.size() * sizeof(Matrix4d) + decompositions.size() * sizeof(Decomposition);
    }
    // The transform at Embree time `time` in [0, 1].
    Matrix4d at(float time) const
    {
        if (matrices.empty()) return Matrix4d();
        if (matrices.size() == 1) return matrices.front();
        const float scaled = std::clamp(time, 0.0f, 1.0f) * float(matrices.size() - 1);
        const size_t k = std::min(size_t(scaled), matrices.size() - 2);
        const double f = double(scaled - float(k));
        if (!quaternion) return Lerp(matrices[k], matrices[k + 1], f);
        return Compose(Interpolate(decompositions[k], decompositions[k + 1], f));
    }
};

// `pivot` then `transform` at `count` uniform steps of the shutter (see
// DecomposeAbout; the identity pivot for geometry in the transform's own
// space). Decompositions when the transform rotates between steps.
inline TransformSteps MakeTransformSteps(Sampled<Matrix4d> const& transform, Matrix4d const& pivot,
                                         Shutter const& shutter, unsigned count)
{
    TransformSteps steps;
    count = std::max(count, 1u);
    std::vector<Matrix4d> worlds(count);
    std::vector<Decomposition> own(count);
    for (unsigned k = 0; k < count; ++k) {
        worlds[k] = TransformAt(transform, StepTime(shutter, k, count));
        own[k] = Decompose(worlds[k]);
    }
    for (unsigned k = 0; k + 1 < count && !steps.quaternion; ++k)
        steps.quaternion = Rotates(own[k], own[k + 1]);
    const bool identity = pivot == Matrix4d();
    steps.matrices.resize(count);
    for (unsigned k = 0; k < count; ++k) steps.matrices[k] = identity ? worlds[k] : pivot * worlds[k];
    if (steps.quaternion) {
        steps.decompositions.resize(count);
        for (unsigned k = 0; k < count; ++k)
            steps.decompositions[k] = identity ? own[k] : DecomposeAbout(worlds[k], pivot);
    }
    return steps;
}

// An axis-aligned box (lower, upper corners); empty when lower > upper.
struct Box {
    double lower[3] = {1e300, 1e300, 1e300};
    double upper[3] = {-1e300, -1e300, -1e300};
    bool empty() const { return lower[0] > upper[0]; }
    void add(double x, double y, double z)
    {
        const double p[3] = {x, y, z};
        for (int i = 0; i < 3; ++i) {
            lower[i] = std::min(lower[i], p[i]);
            upper[i] = std::max(upper[i], p[i]);
        }
    }
    Vec3d corner(int i) const
    {
        return Vec3d((i & 1) ? upper[0] : lower[0], (i & 2) ? upper[1] : lower[1], (i & 4) ? upper[2] : lower[2]);
    }
};

// How far steps may stray from the motion they resample: this fraction of
// the moving object's size (docs/motion_blur.md).
constexpr double kStepTolerance = 1e-3;

// The fewest uniform steps (2 to kMaxSteps) over which `pivot` then
// `transform`, interpolated as Embree does, stays within kStepTolerance of
// the box's diagonal (in world space) of the motion at the corners of `box`
// (in pivot's input space): at many times over the shutter and at the
// authored sample times inside it. Linear motion takes 2; rotations by
// decomposition too; curved paths, more.
inline unsigned TransformStepCount(Sampled<Matrix4d> const& transform, Matrix4d const& pivot,
                                   Shutter const& shutter, Box const& box)
{
    if (!Open(shutter) || box.empty() || !Animated(transform)) return 2;
    const Matrix4d frame = pivot * TransformAt(transform, shutter.open);
    Box world;
    for (int c = 0; c < 8; ++c) {
        const Vec3d p = frame.transform(box.corner(c));
        world.add(p[0], p[1], p[2]);
    }
    const double size = std::sqrt((world.upper[0] - world.lower[0]) * (world.upper[0] - world.lower[0]) +
                                  (world.upper[1] - world.lower[1]) * (world.upper[1] - world.lower[1]) +
                                  (world.upper[2] - world.lower[2]) * (world.upper[2] - world.lower[2]));
    const double tolerance = std::max(kStepTolerance * size, 1e-9);
    std::vector<double> times;
    constexpr int kChecks = 64;
    for (int i = 0; i <= kChecks; ++i) times.push_back(TimeAt(shutter, double(i) / kChecks));
    for (auto const& sample : transform)
        if (sample.time > shutter.open && sample.time < shutter.close) times.push_back(sample.time);
    const double span = shutter.close - shutter.open;
    for (unsigned count = 2; count < kMaxSteps; ++count) {
        const TransformSteps steps = MakeTransformSteps(transform, pivot, shutter, count);
        double error = 0.0;
        for (double t : times) {
            const Matrix4d exact = pivot * TransformAt(transform, t);
            const Matrix4d stepped = steps.at(float((t - shutter.open) / span));
            for (int c = 0; c < 8 && error <= tolerance; ++c) {
                const Vec3d a = exact.transform(box.corner(c)), b = stepped.transform(box.corner(c));
                error = std::max(error, (a - b).length());
            }
            if (error > tolerance) break;
        }
        if (error <= tolerance) return count;
    }
    return kMaxSteps;
}

// ── Velocities

// A point at `time` from its position at `sampleTime`, velocity and
// acceleration (per second), as UsdGeomPointBased::ComputePointsAtTime:
// timeScale = (time - sampleTime) / timeCodesPerSecond * blurScale;
// p + (v + a * (timeScale * 0.5)) * timeScale, in float.
inline std::array<float, 3> MovedPoint(std::array<float, 3> const& p, std::array<float, 3> const& v,
                                       std::array<float, 3> const* a, double time, double sampleTime,
                                       double timeCodesPerSecond, float blurScale = 1.0f)
{
    const float timeScale = float((time - sampleTime) / timeCodesPerSecond) * blurScale;
    std::array<float, 3> result;
    for (int i = 0; i < 3; ++i) {
        const float velocity = a ? v[size_t(i)] + (*a)[size_t(i)] * (timeScale * 0.5f) : v[size_t(i)];
        result[size_t(i)] = p[size_t(i)] + velocity * timeScale;
    }
    return result;
}

} // namespace prism::motion
