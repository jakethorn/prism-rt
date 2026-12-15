// Motion blur's time helpers (src/motion/motion.h, docs/motion_blur.md):
// nearest and bracketing samples, transform interpolation through the
// quaternion decomposition, the uniform steps of a shutter, points moved by
// velocities and accelerations with timeCodesPerSecond, and the
// stratification of the per-sample shutter fraction
// (src/device/motion_time.h).
#include "device/motion_time.h"
#include "motion/motion.h"

#include <embree4/rtcore.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}
bool near(double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; }

prism::Matrix4d Translate(double x, double y, double z)
{
    prism::Matrix4d m;
    m[3][0] = x;
    m[3][1] = y;
    m[3][2] = z;
    return m;
}
// A rotation about z (row vectors), then a translation and a scale.
prism::Matrix4d RotateZ(double degrees, double scale = 1.0)
{
    const double a = degrees * 3.14159265358979323846 / 180.0;
    prism::Matrix4d m;
    m[0][0] = std::cos(a) * scale;
    m[0][1] = std::sin(a) * scale;
    m[1][0] = -std::sin(a) * scale;
    m[1][1] = std::cos(a) * scale;
    m[2][2] = scale;
    return m;
}
bool Same(prism::Matrix4d const& a, prism::Matrix4d const& b, double tolerance)
{
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (!near(a[size_t(r)][c], b[size_t(r)][c], tolerance)) return false;
    return true;
}

void Samples()
{
    using prism::motion::BracketOf;
    using prism::motion::NearestIndex;
    prism::Sampled<double> s{{-1.0, 10.0}, {0.5, 20.0}, {2.0, 40.0}};
    check(NearestIndex(s) == 1, "the sample nearest to the frame time");
    check(NearestIndex(s, 1.9) == 2, "the sample nearest to 1.9");
    check(NearestIndex(prism::Sampled<double>{{-0.5, 0.0}, {0.5, 1.0}}) == 0, "ties pick the first sample");
    auto b = BracketOf(s, -2.0);
    check(b.lower == 0 && b.upper == 0, "before the first sample: the first holds");
    b = BracketOf(s, 3.0);
    check(b.lower == 2 && b.upper == 2, "after the last sample: the last holds");
    b = BracketOf(s, 1.25);
    check(b.lower == 1 && b.upper == 2 && near(b.weight, 0.5), "bracketing between two samples");
    b = BracketOf(s, 0.5);
    check(b.lower == 1 && near(b.weight, 0.0), "a time on a sample is that sample");
    check(prism::motion::Animated(s) && !prism::motion::Animated(prism::Constant(1.0)), "Animated");
}

void Transforms()
{
    using namespace prism::motion;
    // Decomposition round trip, including a mirror and a shear.
    prism::Matrix4d m = RotateZ(37.0, 2.0) * Translate(1, 2, 3);
    m[1][0] += 0.3;  // shear
    check(Same(Compose(Decompose(m)), m, 1e-12), "decompose and compose a sheared, rotated transform");
    prism::Matrix4d mirror = RotateZ(20.0);
    mirror[2][2] = -1.0;
    check(Same(Compose(Decompose(mirror)), mirror, 1e-12), "decompose and compose a mirror");
    // Rotations interpolate by angle: no shrinking halfway.
    const prism::Matrix4d a = RotateZ(0.0), b = RotateZ(180.0);
    const prism::Matrix4d half = InterpolateTransform(a, b, 0.5);
    const double length = std::sqrt(half[0][0] * half[0][0] + half[0][1] * half[0][1]);
    check(near(length, 1.0, 1e-9), "a half turn keeps its scale halfway (quaternion interpolation)");
    check(Same(half, RotateZ(90.0), 1e-9), "halfway between 0 and 180 degrees is 90 degrees");
    check(Rotates(Decompose(a), Decompose(b)) && !Rotates(Decompose(Translate(0, 0, 0)), Decompose(Translate(1, 0, 0))),
          "rotation detection");
    // Translations interpolate entry by entry (exact).
    const prism::Matrix4d t = InterpolateTransform(Translate(0, 0, 0), Translate(2, 4, 6), 0.25);
    check(t == Translate(0.5, 1, 1.5), "translations interpolate exactly");
    prism::Sampled<prism::Matrix4d> samples{{0.0, Translate(0, 0, 0)}, {1.0, Translate(1, 0, 0)}, {3.0, Translate(1, 2, 0)}};
    check(TransformAt(samples, 2.0) == Translate(1, 1, 0), "a sampled transform between its samples");
    check(TransformAt(samples, -1.0) == Translate(0, 0, 0), "a sampled transform before its samples");
}

void Steps()
{
    using namespace prism::motion;
    const prism::Shutter shutter{-0.25, 0.25};
    check(Open(shutter) && !Open(prism::Shutter{}) && !Open(prism::Shutter{0.5, 0.5}), "open shutters");
    check(near(TimeAt(shutter, 0.5), 0.0), "the shutter's centre");
    check(StepCount(shutter, {}) == 2, "no inner samples: two steps");
    check(StepCount(shutter, {0.0}) == 3, "a sample at the centre: three steps");
    check(StepCount(shutter, {0.0, 0.125}) == 5, "samples an eighth apart: five steps");
    check(StepCount(shutter, {-0.249, 0.0}) == kMaxSteps, "at most kMaxSteps steps");
    check(StepCount(shutter, {}, 4) == 4, "accelerations ask for four steps");
    check(StepCount(prism::Shutter{}, {0.0}) == 1, "a closed shutter has one step");
    check(StepTime(shutter, 0, 3) == -0.25 && near(StepTime(shutter, 1, 3), 0.0) && StepTime(shutter, 2, 3) == 0.25,
          "uniform step times include the shutter's ends exactly");
}

// The steps of the layer (docs/motion_blur.md): a
// baked mesh's pivot, step counts by the motion's shape, and the steps as
// Embree interpolates them.
void StepMemory()
{
    using namespace prism::motion;
    // DecomposeAbout: pivot then world, with the world's rotation kept.
    prism::Matrix4d pivot = RotateZ(-30.0, 0.5) * Translate(-3, 1, 2);
    pivot[2][0] += 0.2;  // a shear in the pivot
    const prism::Matrix4d world = RotateZ(70.0, 2.0) * Translate(4, -1, 0.5);
    check(Same(Compose(DecomposeAbout(world, pivot)), pivot * world, 1e-9), "decompose a world about a pivot");
    // A mesh baked with its frame-time transform A, turning about its own
    // origin: the pivot inverse(A) keeps the turn about that origin, so two
    // steps follow it exactly (the baked copy at the half turn is A's half
    // turn), where the matrices' own decompositions would cut the arc.
    const prism::Shutter shutter{0.0, 1.0};
    const prism::Matrix4d attached = Translate(5, 0, 0);
    prism::Sampled<prism::Matrix4d> turn{{0.0, RotateZ(0.0) * Translate(5, 0, 0)},
                                         {1.0, RotateZ(90.0) * Translate(5, 0, 0)}};
    const TransformSteps steps = MakeTransformSteps(turn, attached.inverse(), shutter, 2);
    check(steps.quaternion && steps.size() == 2, "a turn takes two decomposed steps");
    bool exact = true;
    for (int i = 0; i <= 8; ++i) {
        const double t = i / 8.0;
        exact = exact && Same(steps.at(float(t)), attached.inverse() * TransformAt(turn, t), 1e-6);
    }
    check(exact, "a baked mesh's turn about its pivot interpolates as its transform does");
    Box box;
    box.add(-1, -1, -1);
    box.add(1, 1, 1);
    Box baked;  // the same box, baked at x = 5
    baked.add(4, -1, -1);
    baked.add(6, 1, 1);
    check(TransformStepCount(turn, attached.inverse(), shutter, baked) == 2, "a turn about the pivot: two steps");
    prism::Sampled<prism::Matrix4d> line{{0.0, Translate(0, 0, 0)}, {0.5, Translate(1, 0, 0)}, {1.0, Translate(2, 0, 0)}};
    check(TransformStepCount(line, prism::Matrix4d(), shutter, box) == 2, "collinear samples at a constant speed: two steps");
    prism::Sampled<prism::Matrix4d> corner{{0.0, Translate(0, 0, 0)}, {0.5, Translate(1, 0, 0)}, {1.0, Translate(1, 1, 0)}};
    check(TransformStepCount(corner, prism::Matrix4d(), shutter, box) == 3, "a corner at the shutter's centre: three steps");
    prism::Sampled<prism::Matrix4d> spin{{0.0, RotateZ(0.0)}, {1.0, RotateZ(170.0)}};
    check(TransformStepCount(spin, prism::Matrix4d(), shutter, box) == 2, "a turn about the origin: two steps");
    prism::Sampled<prism::Matrix4d> curve;
    for (int i = 0; i <= 8; ++i)
        curve.push_back({i / 8.0, Translate(std::cos(i / 8.0 * 3.14159), std::sin(i / 8.0 * 3.14159), 0)});
    check(TransformStepCount(curve, prism::Matrix4d(), shutter, box) == kMaxSteps, "a half circle: the most steps");

    // Embree interpolates the steps as TransformSteps::at does (the shift).
    RTCDevice device = rtcNewDevice(nullptr);
    RTCScene empty = rtcNewScene(device);
    rtcCommitScene(empty);
    RTCGeometry instance = rtcNewGeometry(device, RTC_GEOMETRY_TYPE_INSTANCE);
    rtcSetGeometryInstancedScene(instance, empty);
    rtcSetGeometryTimeStepCount(instance, 2);
    for (unsigned k = 0; k < 2; ++k) {
        Decomposition const& d = steps.decompositions[k];
        RTCQuaternionDecomposition q;
        rtcInitQuaternionDecomposition(&q);
        q.scale_x = float(d.scale[0]); q.scale_y = float(d.scale[1]); q.scale_z = float(d.scale[2]);
        q.skew_xy = float(d.skew[0]); q.skew_xz = float(d.skew[1]); q.skew_yz = float(d.skew[2]);
        q.shift_x = float(d.shift[0]); q.shift_y = float(d.shift[1]); q.shift_z = float(d.shift[2]);
        q.quaternion_r = float(d.quaternion[0]); q.quaternion_i = float(d.quaternion[1]);
        q.quaternion_j = float(d.quaternion[2]); q.quaternion_k = float(d.quaternion[3]);
        q.translation_x = float(d.translation[0]); q.translation_y = float(d.translation[1]);
        q.translation_z = float(d.translation[2]);
        rtcSetGeometryTransformQuaternion(instance, k, &q);
    }
    rtcCommitGeometry(instance);
    bool matches = true;
    for (float t : {0.0f, 0.3f, 0.5f, 0.9f, 1.0f}) {
        float m[12];
        rtcGetGeometryTransform(instance, t, RTC_FORMAT_FLOAT3X4_COLUMN_MAJOR, m);
        const prism::Matrix4d expected = steps.at(t);
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 3; ++r) matches = matches && near(m[c * 3 + r], expected[size_t(c)][r], 1e-4);
    }
    check(matches, "Embree's interpolation of the decomposed steps (with their shift) matches TransformSteps::at");
    rtcReleaseGeometry(instance);
    rtcReleaseScene(empty);
    rtcReleaseDevice(device);
}

void Velocities()
{
    using prism::motion::MovedPoint;
    const std::array<float, 3> p{1.0f, 2.0f, 3.0f}, v{24.0f, 0.0f, -48.0f}, a{0.0f, 48.0f, 0.0f};
    // 12 time codes at 24 per second: half a second.
    auto moved = MovedPoint(p, v, nullptr, 13.0, 1.0, 24.0);
    check(moved[0] == 13.0f && moved[1] == 2.0f && moved[2] == -21.0f, "velocities per second over time codes");
    moved = MovedPoint(p, v, nullptr, 13.0, 1.0, 48.0);
    check(moved[0] == 7.0f && moved[2] == -9.0f, "timeCodesPerSecond scales the motion");
    moved = MovedPoint(p, v, &a, 13.0, 1.0, 24.0);
    check(moved[1] == 2.0f + 0.5f * 48.0f * 0.25f, "accelerations: half a t squared");
    moved = MovedPoint(p, v, nullptr, 13.0, 1.0, 24.0, 2.0f);
    check(moved[0] == 25.0f, "the blur scale scales the time");
    moved = MovedPoint(p, v, nullptr, -11.0, 1.0, 24.0);
    check(moved[0] == -11.0f, "backwards in time");
}

void Stratification()
{
    // Each power-of-two run of a pixel's samples covers its strata once.
    for (unsigned seed : {0u, 1u, 12345u, 0xdeadbeefu}) {
        for (unsigned count : {4u, 16u, 64u}) {
            std::set<unsigned> strata;
            for (unsigned sample = 0; sample < count; ++sample) {
                const float u = prism::device::ShutterFraction(sample, seed);
                check(u > 0.0f && u < 1.0f, "shutter fractions are in (0, 1)");
                strata.insert(std::min(count - 1, unsigned(u * float(count))));
            }
            check(strata.size() == count, "the first " + std::to_string(count) + " samples of pixel seed " +
                  std::to_string(seed) + " are stratified");
        }
    }
    // Another pixel's sequence differs (scrambled per pixel).
    check(prism::device::ShutterFraction(0, 1) != prism::device::ShutterFraction(0, 2), "scrambled per pixel");
    // Its own stream: not the sampler's first dimension of the same pixel.
    Sampler path = {3u, 77u, 0u, kSobolGroups};
    check(path.next1() != prism::device::ShutterFraction(3, 77), "a stream of its own");
}

} // namespace

int main()
{
    Samples();
    Transforms();
    Steps();
    StepMemory();
    Velocities();
    Stratification();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "motion helpers: all checks passed\n";
    return 0;
}
