// The caustic pass's shared functions (shaders/integrator/caustic.h): the
// smooth-event test for mirror reflections and Snell refractions, the
// interior walk, and the light paths' emission: points on the light's
// emitting surface, cosine-distributed directions, and weights that match
// the light's radiance where a ray finds it (intersectLight) over the
// densities causticLightDensity states. Both ends of a path classify it
// alike (the smooth-event test and the interior walk, from the camera and
// from the light), and the camera end's functions invert cameraRay and give
// its pixel samples' density at a point (pinhole, thin lens, non-square
// images and pixels).
#include "integrator/cpp/hlsl_math.h"
#include "integrator/path_tracer.h"
#include "integrator/caustic.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace {

int failures = 0;

void Check(bool ok, std::string const& what)
{
    if (ok) return;
    std::printf("FAILED: %s\n", what.c_str());
    ++failures;
}

bool Near(float a, float b, float tolerance) { return std::abs(a - b) <= tolerance * std::max(1.0f, std::abs(b)); }

float3 Refract(float3 n, float3 a, float eta)
{
    const float cosA = dot(n, a);
    const float k = 1.0f - eta * eta * (1.0f - cosA * cosA);
    return normalize(n * (eta * cosA - std::sqrt(k)) - a * eta);
}

void SmoothEvents()
{
    const float3 n = normalize(float3(0.2f, 1.0f, -0.1f));
    const float3 a = normalize(float3(0.5f, 0.8f, 0.3f));
    const float3 mirror = normalize(n * (2.0f * dot(n, a)) - a);
    Check(causticSmooth(true, 0.0f, n, a, mirror, true), "mirror reflection is smooth");
    Check(causticSmooth(true, 0.0f, -n, a, mirror, true), "either side of the normal");
    Check(!causticSmooth(false, 0.0f, n, a, mirror, true), "no smooth lobes: never smooth");
    const float3 off = normalize(mirror + float3(0.01f, 0.0f, 0.0f));
    Check(!causticSmooth(true, 0.0f, n, a, off, true), "a reflection off the mirror direction is not smooth");
    // Into glass of IOR 1.5 from the front, and out of it from the back.
    const float3 into = Refract(n, a, 1.0f / 1.5f);
    Check(causticSmooth(true, 1.5f, n, a, into, true), "Snell refraction into the interior");
    Check(!causticSmooth(true, 0.0f, n, a, into, true), "no interior IOR: a transmission is not smooth");
    Check(!causticSmooth(true, 1.33f, n, a, into, true), "another IOR's refraction is not smooth");
    // The same event walked the other way: from the interior side.
    const float3 out = Refract(-n, into, 1.5f);
    Check(causticSmooth(true, 1.5f, n, into, out, false), "Snell refraction out of the interior");
    Check(Near(dot(out, a), 1.0f, 1e-5f), "the refraction out retraces the one in");
    // Total internal reflection: no transmission at a grazing angle inside.
    const float3 tangent = normalize(float3(1.0f, 0.0f, 0.0f) - n * dot(n, float3(1.0f, 0.0f, 0.0f)));
    const float3 grazing = normalize(tangent - n * 0.2f);  // inside, towards the back face
    Check(!causticSmooth(true, 1.5f, n, grazing, normalize(tangent + n * 0.5f), false),
          "no transmission under total internal reflection");
}

void Interiors()
{
    CausticInterior s = causticOutside();
    s = causticInteriorStep(s, true, 7u);
    Check(s.count == 1 && s.object == 7u, "entering an object");
    Check(causticInteriorStep(s, false, 8u).count == -1, "leaving through another object");
    Check(causticInteriorStep(s, true, 8u).count == -1, "a second interior");
    s = causticInteriorStep(s, false, 7u);
    Check(s.count == 0, "leaving the object entered");
    Check(causticInteriorStep(s, false, 7u).count == -1, "leaving an object never entered");
}

LightRecord Record(uint type, bool twoSided)
{
    LightRecord light{};
    light.info = uint4(type, twoSided ? kLightTwoSided : 0u, kLightTextureNone, 0u);
    light.radiance = float4(2.0f, 3.0f, 4.0f, 0.0f);
    light.n.w = 0.25f;
    return light;
}

// A Halton point, for deterministic well-spread samples.
float Halton(uint i, uint base)
{
    float f = 1.0f, r = 0.0f;
    while (i > 0u) {
        f /= float(base);
        r += f * float(i % base);
        i /= base;
    }
    return r;
}

// Every emission of `light`: a ray towards its point from the emitted
// direction finds the light there with its radiance, the weight is the
// radiance times pi area (both sides: 2 pi area), and the directions are
// cosine-distributed about the side's normal (mean cosine 2/3). `center`:
// the mean of the points.
void Emission(char const* name, LightRecord light, float area, float3 center)
{
    const int n = 4096;
    const float sides = causticProjectedDensity(light) < 1.0f / kPi ? 2.0f : 1.0f;
    double cosine = 0.0, flipped = 0.0;
    double mean[3] = {0.0, 0.0, 0.0};
    int bad = 0;
    for (int i = 0; i < n; ++i) {
        const uint k = uint(i) + 1u;
        const CausticEmission e = sampleCausticEmission(light, float2(Halton(k, 2u), Halton(k, 3u)),
                                                        float2(Halton(k, 5u), Halton(k, 7u)), Halton(k, 11u));
        if (!e.valid) {
            ++bad;
            continue;
        }
        cosine += dot(e.n, e.w);
        flipped += light.info.x != kLightSphere && light.info.x != kLightCylinder &&
                   dot(e.n, normalize(xyz(light.n))) < 0.0f;
        mean[0] += e.p.x;
        mean[1] += e.p.y;
        mean[2] += e.p.z;
        if (!Near(e.weight.x, 2.0f * kPi * area * sides, 1e-4f) || !Near(e.weight.z, 4.0f * kPi * area * sides, 1e-4f))
            ++bad;
        if (light.info.x == kLightTriangle) continue;  // found by the acceleration structure
        Ray ray;
        ray.origin = e.p + e.w * 0.5f;
        ray.direction = -e.w;
        ray.tnear = 0.0f;
        ray.tfar = 1.0f;
        const LightHitTextured hit = intersectLight(light, ray, 1.0f, ray.origin);
        if (!hit.hit.hit || !Near(hit.hit.t, 0.5f, 1e-3f) || !Near(hit.hit.radiance.y, 3.0f, 1e-6f)) ++bad;
    }
    Check(bad == 0, std::string(name) + ": " + std::to_string(bad) + " emissions off the light or misweighted");
    Check(Near(float(cosine / n), 2.0f / 3.0f, 0.01f), std::string(name) + ": directions are not cosine-distributed");
    if (sides == 2.0f)
        Check(std::abs(flipped / n - 0.5) < 0.02, std::string(name) + ": both sides are not emitted alike");
    const float3 m(float(mean[0] / n), float(mean[1] / n), float(mean[2] / n));
    Check(length(m - center) < 0.01f, std::string(name) + ": points are not uniform over the light");
    // The density the path tracer weighs a hit on the light with.
    const float density = causticLightDensity(light, 0.5f);
    Check(Near(density, 0.5f / area / (kPi * sides), 1e-5f), std::string(name) + ": density");
}

void Emissions()
{
    for (bool twoSided : {false, true}) {
        const std::string sided = twoSided ? " (two-sided)" : "";
        LightRecord rect = Record(kLightRect, twoSided);
        rect.p0 = float4(1.0f, 2.0f, 3.0f, 0.0f);
        rect.u = float4(0.5f, 0.0f, 0.0f, 0.0f);
        rect.v = float4(0.0f, 0.0f, 0.25f, 0.5f);
        rect.n = float4(0.0f, -1.0f, 0.0f, 0.25f);
        Emission(("rect" + sided).c_str(), rect, 0.5f, float3(1.0f, 2.0f, 3.0f));
        LightRecord disk = Record(kLightDisk, twoSided);
        disk.p0 = float4(-1.0f, 1.0f, 0.0f, 0.0f);
        disk.u = float4(0.3f, 0.0f, 0.0f, 0.0f);
        disk.v = float4(0.0f, 0.3f, 0.0f, kPi * 0.09f);
        disk.n = float4(0.0f, 0.0f, 1.0f, 0.25f);
        Emission(("disk" + sided).c_str(), disk, kPi * 0.09f, float3(-1.0f, 1.0f, 0.0f));
        LightRecord triangle = Record(kLightTriangle, twoSided);
        triangle.p0 = float4(0.0f, 0.0f, 0.0f, 0.0f);
        triangle.u = float4(1.0f, 0.0f, 0.0f, 0.0f);
        triangle.v = float4(0.0f, 1.0f, 0.0f, 0.5f);
        triangle.n = float4(0.0f, 0.0f, 1.0f, 0.25f);
        Emission(("triangle" + sided).c_str(), triangle, 0.5f, float3(1.0f / 3.0f, 1.0f / 3.0f, 0.0f));
    }
    LightRecord sphere = Record(kLightSphere, true);  // spheres emit outward only
    sphere.p0 = float4(0.0f, 1.0f, 0.0f, 0.2f);
    Emission("sphere", sphere, 4.0f * kPi * 0.04f, float3(0.0f, 1.0f, 0.0f));
    LightRecord cylinder = Record(kLightCylinder, false);
    cylinder.p0 = float4(0.0f, 0.0f, 1.0f, 0.0f);
    cylinder.u = float4(0.0f, 0.0f, 0.5f, 0.0f);
    cylinder.v = float4(0.1f, 0.0f, 0.0f, 2.0f * kPi * 0.1f);
    Emission("cylinder", cylinder, 4.0f * kPi * 0.05f, float3(0.0f, 0.0f, 1.0f));
    // Point lights: their intensity over the uniform density of directions;
    // the path tracer never reaches them (infinite density).
    LightRecord point = Record(kLightPoint, false);
    point.p0 = float4(1.0f, 1.0f, 1.0f, 0.0f);
    const CausticEmission e = sampleCausticEmission(point, float2(0.3f, 0.6f), float2(0.1f, 0.2f), 0.0f);
    Check(e.valid && e.delta && Near(length(e.w), 1.0f, 1e-5f) && Near(e.weight.y, 12.0f * kPi, 1e-5f), "point light");
    Check(std::isinf(causticLightDensity(point, 1.0f)), "point light density");
    // Eligibility: the dome, distant lights, linked and varying lights are not traced from.
    Check(causticLightEligible(sphere), "sphere eligible");
    LightRecord linked = sphere;
    linked.info.w = 4u;
    Check(!causticLightEligible(linked), "light-linked light");
    LightRecord shadowLinked = sphere;
    shadowLinked.radiance.w = 1.0f;
    Check(!causticLightEligible(shadowLinked), "shadow-linked light");
    LightRecord distant = Record(kLightDistant, false);
    distant.n.w = 0.25f;
    Check(!causticLightEligible(distant), "distant light");
    LightRecord varying = Record(kLightTriangle, false);
    varying.info.y |= kLightVaryingEmission;
    Check(!causticLightEligible(varying), "varying-emission triangle");
}

// Random smooth chains walked from both ends: a vertex's smooth test with
// (a, b) from the camera end and (b, a) from the light end, and the interior
// walk forwards and backwards (each event entering from one end leaves from
// the other), must agree: C2 membership is the same from either end. A
// refraction scales angles differently on its two sides, so directions near
// the test's tolerance (kCausticSmooth) may be classified differently; the
// smooth events here are exact to rounding, the others well off them.
void Classification()
{
    std::mt19937 generator(3);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    auto unit = [&]() {
        const float z = 1.0f - 2.0f * uniform(generator), phi = 2.0f * kPi * uniform(generator);
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return float3(r * std::cos(phi), r * std::sin(phi), z);
    };
    int disagreements = 0, events = 0, chains = 0, members = 0, smooth = 0;
    for (int c = 0; c < 20000; ++c) {
        // A chain of up to four events at surfaces of glass (IOR 1.5) or
        // mirrors, object ids 1 and 2; a in each event points back along the
        // chain (to the camera), b on (to the light).
        struct Event {
            float3 n, a, b;
            bool aFront, entering, leaving, glass;
            uint object;
        };
        Event chain[4];
        const int length = 1 + int(uniform(generator) * 4.0f) % 4;
        for (int i = 0; i < length; ++i) {
            Event& e = chain[i];
            e.n = unit();
            e.a = unit();
            e.glass = uniform(generator) < 0.6f;
            e.object = uniform(generator) < 0.8f ? 1u : 2u;
            e.aFront = dot(e.n, e.a) > 0.0f;
            const float3 n = e.aFront ? e.n : -e.n;
            const float cosA = dot(n, e.a);
            const float3 mirror = normalize(n * (2.0f * cosA) - e.a);
            e.b = mirror;
            if (e.glass && uniform(generator) < 0.7f) {
                const float eta = e.aFront ? 1.0f / 1.5f : 1.5f;
                const float k = 1.0f - eta * eta * (1.0f - cosA * cosA);
                if (k > 0.0f) e.b = normalize(n * (eta * cosA - std::sqrt(k)) - e.a * eta);
            }
            // Events that are not smooth: a direction well off the smooth one, or any.
            const float roll = uniform(generator);
            if (roll < 0.1f) {
                e.b = unit();
            } else if (roll < 0.2f) {
                const float3 u = unit();
                e.b = normalize(e.b + normalize(u - e.b * dot(u, e.b)) * 0.2f);
            }
            // Not near grazing on either side: there a refraction magnifies
            // angles enormously, and the ends' tolerances differ.
            if (std::abs(dot(e.n, e.a)) < 0.05f || std::abs(dot(e.n, e.b)) < 0.05f) {
                --i;
                continue;
            }
            // A transmission enters the interior towards the light when a is outside.
            const bool transmitted = e.glass && e.aFront != (dot(e.n, e.b) > 0.0f);
            e.entering = transmitted && e.aFront;
            e.leaving = transmitted && !e.aFront;
        }
        ++chains;
        bool cameraSmooth = true, lightSmooth = true;
        CausticInterior fromCamera = causticOutside(), fromLight = causticOutside();
        for (int i = 0; i < length; ++i) {
            const Event& e = chain[i];
            const float ior = e.glass ? 1.5f : 0.0f;
            const bool forward = causticSmooth(true, ior, e.n, e.a, e.b, e.aFront);
            const bool backward = causticSmooth(true, ior, e.n, e.b, e.a, dot(e.n, e.b) > 0.0f);
            ++events;
            if (forward != backward) ++disagreements;
            smooth += forward;
            cameraSmooth = cameraSmooth && forward;
            if (forward && (e.entering || e.leaving)) fromCamera = causticInteriorStep(fromCamera, e.entering, e.object);
            // The light end meets the events in reverse order; an entry from
            // the camera is an exit from the light.
            const Event& r = chain[length - 1 - i];
            const bool rSmooth = causticSmooth(true, r.glass ? 1.5f : 0.0f, r.n, r.b, r.a, dot(r.n, r.b) > 0.0f);
            lightSmooth = lightSmooth && rSmooth;
            if (rSmooth && (r.entering || r.leaving)) fromLight = causticInteriorStep(fromLight, r.leaving, r.object);
        }
        const bool cameraMember = cameraSmooth && fromCamera.count == 0;
        const bool lightMember = lightSmooth && fromLight.count == 0;
        members += cameraMember;
        if (cameraMember != lightMember) {
            Check(false, "the two ends classify a chain differently");
            break;
        }
    }
    std::printf("classification: %d chains (%d in C2), %d events (%d smooth), %d disagreements\n", chains, members,
                events, smooth, disagreements);
    Check(members > 1000 && smooth < events, "too few chains in C2 or no event that is not smooth");
    Check(disagreements == 0, "the ends' smooth tests disagree");
}

// A perspective camera at `origin` looking along the rotated -z, its image
// plane at distance 1 spanning tanX by tanY (half extents) around the offset
// (offsetX, offsetY); a thin lens of `aperture` radius focused at `focus`.
CameraParams Camera(float tanX, float tanY, float offsetX, float offsetY, float aperture, float focus)
{
    CameraParams camera{};
    camera.inverseProjection[0] = float4(tanX, 0.0f, 0.0f, 0.0f);
    camera.inverseProjection[1] = float4(0.0f, tanY, 0.0f, 0.0f);
    camera.inverseProjection[2] = float4(0.0f, 0.0f, 1.0f, 0.0f);
    camera.inverseProjection[3] = float4(offsetX, offsetY, 0.0f, 1.0f);
    const float3 x = normalize(float3(0.9f, 0.0f, 0.3f));
    const float3 y = normalize(cross(float3(-0.3f, 0.2f, 0.9f), x));
    const float3 z = cross(x, y);
    camera.cameraToWorld[0] = float4(x, 0.0f);
    camera.cameraToWorld[1] = float4(y, 0.0f);
    camera.cameraToWorld[2] = float4(z, 0.0f);
    camera.cameraToWorld[3] = float4(0.3f, 1.2f, -0.5f, 1.0f);
    camera.nearClip = 0.01f;
    camera.farClip = 100.0f;
    camera.apertureRadius = aperture;
    camera.focusDistance = focus;
    camera.orthographic = false;
    return camera;
}

// The camera under a parent that scales world z by 3 and shears x along y,
// as in a rig: camera space is no longer a rotated, uniformly scaled world.
CameraParams Rigged(CameraParams camera)
{
    auto parent = [](float4 v) { return float4(v.x + 0.4f * v.y, v.y, 3.0f * v.z, v.w); };
    for (int r = 0; r < 4; ++r) camera.cameraToWorld[r] = parent(camera.cameraToWorld[r]);
    return camera;
}

// For random pixel positions and lens points: causticProject finds the
// pixel position of cameraRay's ray through a point on it, and
// causticEyeDensity is the density of the pixel samples (one per pixel) per
// unit area at that point, the Jacobian of the projection on the surface.
void CameraEnd(char const* name, CameraParams camera, uint width, uint height)
{
    std::mt19937 generator(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    const CausticView view = causticViewOf(camera, width, height);
    Check(view.valid, std::string(name) + ": view");
    const bool lens = hasLens(camera);
    double worstPixel = 0.0, worstDensity = 0.0;
    for (int i = 0; i < 2000; ++i) {
        const float sx = uniform(generator) * float(width), sy = uniform(generator) * float(height);
        const float angle = 2.0f * kPi * uniform(generator), radius = std::sqrt(uniform(generator));
        const float2 lensSample(std::sin(angle) * radius, std::cos(angle) * radius);
        const Ray ray = cameraRay(camera, sx, sy, width, height, lens, lensSample);
        const float t = 1.0f + 4.0f * uniform(generator);
        const float3 z = ray.origin + ray.direction * t;
        const float3 lensPoint =
            lens ? float3(lensSample.x * camera.apertureRadius, lensSample.y * camera.apertureRadius, 0.0f) : float3(0.0f);
        const CausticPixel pixel = causticProject(view, camera, lensPoint, z, width, height);
        Check(pixel.valid, std::string(name) + ": projection valid");
        worstPixel = std::max(worstPixel, double(std::max(std::abs(pixel.sx - sx), std::abs(pixel.sy - sy))));
        // A surface at z facing the eye at a random angle.
        float3 ng = normalize(-ray.direction + float3(uniform(generator), uniform(generator), uniform(generator)) - 0.5f);
        if (dot(ng, ray.direction) > -0.2f) ng = -ray.direction;
        const float3 t1 = normalize(cross(ng, std::abs(ng.x) < 0.9f ? float3(1.0f, 0.0f, 0.0f) : float3(0.0f, 1.0f, 0.0f)));
        const float3 t2 = cross(ng, t1);
        const float h = 2e-3f * t;
        auto at = [&](float3 p) { return causticProject(view, camera, lensPoint, p, width, height); };
        const CausticPixel px0 = at(z - t1 * h), px1 = at(z + t1 * h), py0 = at(z - t2 * h), py1 = at(z + t2 * h);
        const double j00 = (double(px1.sx) - px0.sx) / (2.0 * h), j10 = (double(px1.sy) - px0.sy) / (2.0 * h);
        const double j01 = (double(py1.sx) - py0.sx) / (2.0 * h), j11 = (double(py1.sy) - py0.sy) / (2.0 * h);
        const double jacobian = std::abs(j00 * j11 - j01 * j10);
        const float4 eye = transformRows(float4(lensPoint, 1.0f), camera.cameraToWorld[0], camera.cameraToWorld[1],
                                         camera.cameraToWorld[2], camera.cameraToWorld[3]);
        const double density = causticEyeDensity(view, float3(eye.x, eye.y, eye.z), z, ng);
        worstDensity = std::max(worstDensity, std::abs(density / jacobian - 1.0));
    }
    std::printf("%s: largest pixel error %.2e, largest relative density error %.2e\n", name, worstPixel, worstDensity);
    Check(worstPixel <= 2e-3, std::string(name) + ": causticProject does not invert cameraRay");
    Check(worstDensity <= 2e-3, std::string(name) + ": the eye density is not the pixel samples' density");
}

void CameraEnds()
{
    CameraEnd("pinhole", Camera(0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f), 64, 64);
    CameraEnd("non-square image", Camera(0.8f, 0.45f, 0.0f, 0.0f, 0.0f, 0.0f), 160, 90);
    // Pixels twice as wide as high: the plane's aspect differs from the image's.
    CameraEnd("non-square pixels", Camera(0.8f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f), 80, 40);
    CameraEnd("aperture offset", Camera(0.5f, 0.4f, 0.1f, -0.05f, 0.0f, 0.0f), 96, 72);
    CameraEnd("thin lens", Camera(0.6f, 0.4f, 0.0f, 0.0f, 0.08f, 2.5f), 120, 80);
    CameraEnd("scaled and sheared parent", Rigged(Camera(0.5f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f)), 96, 72);
    CameraEnd("scaled and sheared parent, thin lens", Rigged(Camera(0.6f, 0.4f, 0.0f, 0.0f, 0.08f, 2.5f)), 120, 80);
}

} // namespace

int main()
{
    SmoothEvents();
    Interiors();
    Emissions();
    Classification();
    CameraEnds();
    if (failures) return 1;
    std::printf("caustic ok\n");
    return 0;
}
