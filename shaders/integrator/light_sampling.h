#pragma once

// Light sampling of the shared path tracer (lights.h, which includes this file
// after the record types): sampling and intersection of each light shape, and
// the importance of an analytic light at a shading point.

struct Frame {
    float3 t;
    float3 b;
};

inline Frame frameAround(float3 n)
{
    const float s = n.z >= 0.0f ? 1.0f : -1.0f;
    const float a = -1.0f / (s + n.z);
    const float c = n.x * n.y * a;
    const Frame f = {float3(1.0f + s * n.x * n.x * a, s * c, -s * n.x), float3(c, s + n.y * n.y * a, -n.y)};
    return f;
}

// Uniform direction in the cone around `axis` with cos(half angle) cosMax.
inline float3 sampleCone(float3 axis, float cosMax, float2 u)
{
    const float cosTheta = 1.0f - u.x * (1.0f - cosMax);
    const float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = 2.0f * kPi * u.y;
    const Frame f = frameAround(axis);
    return normalize(f.t * (cos(phi) * sinTheta) + f.b * (sin(phi) * sinTheta) + axis * cosTheta);
}

// The same with the cone given by 1 - cos(half angle): a narrow cone's cosine is not representable
// to the precision its solid angle needs, so the direction is built from 1 - cos theta directly.
inline float3 sampleConeOneMinusCos(float3 axis, float oneMinusCosMax, float2 u)
{
    const float oneMinusCosTheta = u.x * oneMinusCosMax;
    const float cosTheta = 1.0f - oneMinusCosTheta;
    const float sinTheta = sqrt(max(0.0f, oneMinusCosTheta * (2.0f - oneMinusCosTheta)));
    const float phi = 2.0f * kPi * u.y;
    const Frame f = frameAround(axis);
    return normalize(f.t * (cos(phi) * sinTheta) + f.b * (sin(phi) * sinTheta) + axis * cosTheta);
}

inline float conePdf(float oneMinusCosMax)
{
    return oneMinusCosMax > 0.0f ? 1.0f / (2.0f * kPi * oneMinusCosMax) : 0.0f;
}

// 1 - cos of the half angle a sphere of radius r subtends at squared distance d2.
inline float sphereOneMinusCos(float r, float d2)
{
    const float sin2 = min(1.0f, r * r / d2);
    return sin2 / (1.0f + sqrt(max(0.0f, 1.0f - sin2)));
}

inline float2 concentricDisk(float2 u)
{
    const float a = 2.0f * u.x - 1.0f;
    const float b = 2.0f * u.y - 1.0f;
    if (a == 0.0f && b == 0.0f) return float2(0.0f, 0.0f);
    float r;
    float phi;
    if (abs(a) > abs(b)) {
        r = a;
        phi = (kPi / 4.0f) * (b / a);
    } else {
        r = b;
        phi = (kPi / 2.0f) - (kPi / 4.0f) * (a / b);
    }
    return float2(r * cos(phi), r * sin(phi));
}

// Area-sampled point q with normal nq: the sample seen from p.
inline LightSample areaSample(LightRecord light, float3 p, float3 q, float3 nq, float3 radiance)
{
    LightSample s = invalidLightSample();
    const float3 d = q - p;
    const float dist2 = dot(d, d);
    if (!(dist2 > 0.0f)) return s;
    const float dist = sqrt(dist2);
    s.wi = d / dist;
    float cosLight = -dot(nq, s.wi);
    if ((light.info.y & kLightTwoSided) != 0u) cosLight = abs(cosLight);
    if (!(cosLight > 0.0f) || !(light.v.w > 0.0f)) return s;
    s.pdf = dist2 / (cosLight * light.v.w);
    s.radiance = radiance;
    s.distance = dist;
    s.delta = false;
    s.valid = isfinite(s.pdf);
    return s;
}

// Uniform sampling of the solid angle a rect light subtends (Urena et al.
// 2013, "An Area-Preserving Parametrization for Spherical Rectangles"). In
// the frame (x, y, z) at the shading point the rectangle spans
// [x0, x1] x [y0, y1] at height z0 < 0.
struct SphericalRect {
    float3 x;
    float3 y;
    float3 z;
    float x0;
    float y0;
    float x1;
    float y1;
    float z0;
    float b0;
    float b1;
    float k;
    float solidAngle;
};

// Below this solid angle the rect is area-sampled: the solid angle loses
// precision (it is a difference of angles near 2 pi) and the two densities
// differ little anyway.
static const float kMinSphericalRectSolidAngle = 1e-3f;

inline SphericalRect sphericalRect(LightRecord light, float3 p)
{
    SphericalRect r;
    const float3 halfU = xyz(light.u);
    const float3 halfV = xyz(light.v);
    const float exl = 2.0f * length(halfU);
    const float eyl = 2.0f * length(halfV);
    r.x = normalize(halfU);
    r.y = normalize(halfV);
    r.z = cross(r.x, r.y);
    const float3 d = xyz(light.p0) - halfU - halfV - p;
    r.z0 = dot(d, r.z);
    if (r.z0 > 0.0f) {
        r.z = -r.z;
        r.z0 = -r.z0;
    }
    r.x0 = dot(d, r.x);
    r.y0 = dot(d, r.y);
    r.x1 = r.x0 + exl;
    r.y1 = r.y0 + eyl;
    const float3 n0 = normalize(float3(0.0f, r.z0, -r.y0));
    const float3 n1 = normalize(float3(-r.z0, 0.0f, r.x1));
    const float3 n2 = normalize(float3(0.0f, -r.z0, r.y1));
    const float3 n3 = normalize(float3(r.z0, 0.0f, -r.x0));
    const float g0 = acos(clamp(-dot(n0, n1), -1.0f, 1.0f));
    const float g1 = acos(clamp(-dot(n1, n2), -1.0f, 1.0f));
    const float g2 = acos(clamp(-dot(n2, n3), -1.0f, 1.0f));
    const float g3 = acos(clamp(-dot(n3, n0), -1.0f, 1.0f));
    r.b0 = n0.z;
    r.b1 = n2.z;
    r.k = 2.0f * kPi - g2 - g3;
    r.solidAngle = g0 + g1 - r.k;
    if (!(r.z0 < 0.0f) || !isfinite(r.solidAngle)) r.solidAngle = 0.0f;
    return r;
}

inline bool useSphericalRect(SphericalRect r) { return r.solidAngle > kMinSphericalRectSolidAngle; }

// The point of the rect for the sample u, relative to the shading point.
inline float3 sampleSphericalRect(SphericalRect r, float2 u)
{
    const float au = u.x * r.solidAngle + r.k;
    const float fu = (cos(au) * r.b0 - r.b1) / sin(au);
    const float cu = clamp((fu > 0.0f ? 1.0f : -1.0f) / sqrt(fu * fu + r.b0 * r.b0), -1.0f, 1.0f);
    const float xu = clamp(-(cu * r.z0) / max(sqrt(1.0f - cu * cu), 1e-7f), r.x0, r.x1);
    const float d2 = xu * xu + r.z0 * r.z0;
    const float h0 = r.y0 / sqrt(d2 + r.y0 * r.y0);
    const float h1 = r.y1 / sqrt(d2 + r.y1 * r.y1);
    const float hv = h0 + u.y * (h1 - h0);
    const float hv2 = hv * hv;
    const float yv = hv2 < 1.0f - 1e-6f ? clamp(hv * sqrt(d2) / sqrt(1.0f - hv2), r.y0, r.y1) : r.y1;
    return r.x * xu + r.y * yv + r.z * r.z0;
}

// Cylinder lights are sampled on the arc a shading point sees (outside the
// cylinder, the points within acos(r / d) of the direction to it, d its
// distance from the axis) and, along the axis, in proportion to the solid
// angle of the axis segment (equiangular). Both depend on the shading point
// only through d and its position along the axis.
struct CylinderFrame {
    float3 axis;      // unit
    float3 e1;        // unit, from the axis toward the shading point
    float3 e2;
    float halfLength;
    float radius;
    float along;      // shading point's coordinate along the axis
    float distance;   // shading point's distance from the axis
    float alpha;      // half angle of the visible arc
    float thetaA;     // angles of the segment's ends seen from the axis point nearest p
    float thetaB;
    bool valid;       // outside the cylinder, non-degenerate
};

inline CylinderFrame cylinderFrame(LightRecord light, float3 p)
{
    CylinderFrame c;
    const float3 axisVector = xyz(light.u);
    c.halfLength = length(axisVector);
    c.radius = length(xyz(light.v));
    c.axis = axisVector / max(c.halfLength, 1e-30f);
    const float3 rel = p - xyz(light.p0);
    c.along = dot(rel, c.axis);
    const float3 perpendicular = rel - c.axis * c.along;
    c.distance = length(perpendicular);
    c.valid = c.halfLength > 0.0f && c.radius > 0.0f && c.distance > c.radius;
    c.e1 = perpendicular / max(c.distance, 1e-30f);
    c.e2 = cross(c.axis, c.e1);
    c.alpha = acos(clamp(c.radius / max(c.distance, 1e-30f), 0.0f, 1.0f));
    c.thetaA = atan2(-c.halfLength - c.along, c.distance);
    c.thetaB = atan2(c.halfLength - c.along, c.distance);
    c.valid = c.valid && c.alpha > 0.0f && c.thetaB > c.thetaA;
    return c;
}

// Density per unit area of the point at axial coordinate t on the visible arc.
inline float cylinderPdfArea(CylinderFrame c, float t)
{
    const float h = t - c.along;
    const float pdfT = c.distance / ((c.thetaB - c.thetaA) * (c.distance * c.distance + h * h));
    return pdfT / (2.0f * c.alpha * c.radius);
}

// Luminance with the working space's weights (SampleSettings::luminance;
// prism::color::ColorManagement::luminanceWeights).
inline float luminanceOf(float3 c, float3 weights) { return max(0.0f, dot(weights, c)); }

// Spatial light selection: about the unoccluded irradiance an analytic light
// brings to p, without the receiver's cosine (its radiance times the solid
// angle it subtends, at most a hemisphere). Zero only where the light cannot
// reach p: behind a one-sided planar light, inside a sphere or cylinder.
inline float lightImportance(LightRecord light, float3 p, float3 luminance)
{
    const float l = luminanceOf(xyz(light.radiance), luminance);
    const uint type = light.info.x;
    if (type == kLightDistant) return light.u.x > 0.0f ? l * 2.0f * kPi * light.u.x : l;
    const float3 d = p - xyz(light.p0);
    const float d2 = dot(d, d);
    if (type == kLightPoint) return l / max(d2, 1e-20f);
    float solidAngle = 0.0f;
    if (type == kLightSphere) {
        const float r = light.p0.w;
        if (!(d2 > r * r)) return 0.0f;
        solidAngle = 2.0f * kPi * sphereOneMinusCos(r, d2);
    } else if (type == kLightRect || type == kLightDisk) {
        float cosLight = dot(xyz(light.n), d) / sqrt(max(d2, 1e-30f));
        if ((light.info.y & kLightTwoSided) != 0u) cosLight = abs(cosLight);
        if (!(cosLight > 0.0f)) return 0.0f;
        solidAngle = light.v.w * max(cosLight, 0.1f) / max(d2, 1e-20f);
    } else if (type == kLightCylinder) {
        // A thin segment: 2 r (sin(thetaB) - sin(thetaA)) / distance.
        const float3 axisVector = xyz(light.u);
        const float halfLength = length(axisVector);
        const float r = length(xyz(light.v));
        const float along = dot(d, axisVector) / max(halfLength, 1e-30f);
        const float distance2 = max(0.0f, d2 - along * along);
        if (!(distance2 > r * r)) return 0.0f;
        const float b = halfLength - along;
        const float a = -halfLength - along;
        const float sines = b / sqrt(distance2 + b * b) - a / sqrt(distance2 + a * a);
        solidAngle = 2.0f * r * sines / sqrt(distance2);
    }
    return l * min(solidAngle, 2.0f * kPi);
}

// Texture coordinates of a point on a rect light, in image space (top row
// first): UsdLuxRectLight puts "a texture file's min coordinates" (its first
// pixel, the top left) at local (+X, +Y) and its max coordinates at (-X, -Y),
// so the image reads upright and unmirrored from the side the light emits to
// (-Z). a and b are the point's local x and y over the half width and height.
inline float2 rectTexcoord(float a, float b) { return float2(0.5f * (1.0f - a), 0.5f * (1.0f - b)); }

// Samples light `light` from shading point p. The radiance of textured rect
// lights still has to be multiplied by the texture at `texcoord`; for
// triangles, `texcoord` holds the weights of the record's second and third
// vertex at the sampled point.
struct LightSampleTextured {
    LightSample sample;
    float2 texcoord;
};

inline LightSampleTextured sampleLight(LightRecord light, float3 p, float2 u)
{
    LightSampleTextured result;
    result.sample = invalidLightSample();
    result.texcoord = float2(0.0f, 0.0f);
    const uint type = light.info.x;
    const float3 radiance = xyz(light.radiance);
    // Without analytic lights (PRISM_FEATURE_ANALYTIC_LIGHTS 0) the table
    // holds emissive triangles only.
#if PRISM_FEATURE_ANALYTIC_LIGHTS
    if (type == kLightSphere) {
        const float3 c = xyz(light.p0);
        const float r = light.p0.w;
        const float3 dc = c - p;
        const float d2 = dot(dc, dc);
        if (!(d2 > r * r)) return result; // inside: the surface emits outward only
        const float oneMinusCos = sphereOneMinusCos(r, d2);
        const float3 axis = dc / sqrt(d2);
        const float3 wi = sampleCone(axis, 1.0f - oneMinusCos, u);
        // Nearest root of |p + t wi - c| = r.
        const float b = dot(dc, wi);
        const float t = b - sqrt(max(0.0f, r * r - (d2 - b * b)));
        LightSample s = invalidLightSample();
        s.wi = wi;
        s.radiance = radiance;
        s.pdf = conePdf(oneMinusCos);
        s.distance = max(0.0f, t);
        s.delta = false;
        s.valid = s.pdf > 0.0f && isfinite(s.pdf);
        result.sample = s;
        return result;
    }
    if (type == kLightRect) {
        const SphericalRect sr = sphericalRect(light, p);
        if (useSphericalRect(sr)) {
            const float3 offset = sampleSphericalRect(sr, u);
            const float dist = length(offset);
            const float3 rel = p + offset - xyz(light.p0);
            const float3 axisU = xyz(light.u);
            const float3 axisV = xyz(light.v);
            LightSample s = invalidLightSample();
            s.wi = offset / dist;
            // The emitting side faces the shading point (sr.z points to the rect).
            float facing = -dot(xyz(light.n), s.wi);
            if ((light.info.y & kLightTwoSided) != 0u) facing = abs(facing);
            s.radiance = radiance;
            s.pdf = 1.0f / sr.solidAngle;
            s.distance = dist;
            s.delta = false;
            s.valid = facing > 0.0f && dist > 0.0f && isfinite(dist);
            result.sample = s;
            result.texcoord = rectTexcoord(dot(rel, axisU) / dot(axisU, axisU), dot(rel, axisV) / dot(axisV, axisV));
            return result;
        }
        const float a = 2.0f * u.x - 1.0f;
        const float b = 2.0f * u.y - 1.0f;
        const float3 q = xyz(light.p0) + xyz(light.u) * a + xyz(light.v) * b;
        result.sample = areaSample(light, p, q, xyz(light.n), radiance);
        result.texcoord = rectTexcoord(a, b);
        return result;
    }
    if (type == kLightDisk) {
        const float2 d = concentricDisk(u);
        const float3 q = xyz(light.p0) + xyz(light.u) * d.x + xyz(light.v) * d.y;
        result.sample = areaSample(light, p, q, xyz(light.n), radiance);
        return result;
    }
    if (type == kLightCylinder) {
        const CylinderFrame c = cylinderFrame(light, p);
        if (!c.valid) return result; // inside: the surface emits outward only
        const float phi = (2.0f * u.y - 1.0f) * c.alpha;
        const float3 normal = c.e1 * cos(phi) + c.e2 * sin(phi);
        const float theta = c.thetaA + u.x * (c.thetaB - c.thetaA);
        const float t = clamp(c.along + c.distance * tan(theta), -c.halfLength, c.halfLength);
        const float3 q = xyz(light.p0) + c.axis * t + normal * c.radius;
        LightSample s = invalidLightSample();
        const float3 d = q - p;
        const float dist2 = dot(d, d);
        if (!(dist2 > 0.0f)) return result;
        const float dist = sqrt(dist2);
        s.wi = d / dist;
        const float cosLight = -dot(normal, s.wi);
        if (!(cosLight > 0.0f)) return result;
        s.pdf = cylinderPdfArea(c, t) * dist2 / cosLight;
        s.radiance = radiance;
        s.distance = dist;
        s.delta = false;
        s.valid = s.pdf > 0.0f && isfinite(s.pdf);
        result.sample = s;
        return result;
    }
#endif
    if (type == kLightTriangle) {
        const float su = sqrt(u.x);
        const float b0 = 1.0f - su;
        const float b1 = u.y * su;
        const float3 q = xyz(light.p0) * b0 + xyz(light.u) * b1 + xyz(light.v) * (1.0f - b0 - b1);
        result.sample = areaSample(light, p, q, xyz(light.n), radiance);
        result.texcoord = float2(b1, 1.0f - b0 - b1);
        return result;
    }
#if PRISM_FEATURE_ANALYTIC_LIGHTS
    if (type == kLightDistant) {
        LightSample s = invalidLightSample();
        const float3 toLight = -normalize(xyz(light.n));
        s.distance = infinity();
        s.radiance = radiance;
        if (!(light.u.x > 0.0f)) {
            s.wi = toLight;
            s.pdf = 1.0f;
            s.delta = true;
        } else {
            s.wi = sampleConeOneMinusCos(toLight, light.u.x, u);
            s.pdf = conePdf(light.u.x);
            s.delta = false;
        }
        s.valid = s.pdf > 0.0f;
        result.sample = s;
        return result;
    }
    if (type == kLightPoint) {
        LightSample s = invalidLightSample();
        const float3 d = xyz(light.p0) - p;
        const float dist2 = dot(d, d);
        if (!(dist2 > 0.0f)) return result;
        s.distance = sqrt(dist2);
        s.wi = d / s.distance;
        s.radiance = radiance / dist2;
        s.pdf = 1.0f;
        s.delta = true;
        s.valid = true;
        result.sample = s;
        return result;
    }
#endif
    return result;
}

// The emitting side of an analytic shape along a ray within (tnear, tmax),
// distances in units of the ray's direction (which need not be normalized).
// Distant lights are found on escape (escapedDistantLight) and emissive
// triangles by the acceleration structure. `texcoord` as in sampleLight.
// The pdf is that of sampling the point from `from`, the vertex the ray
// scattered at: its origin, unless it has since crossed cutouts.
struct LightHitTextured {
    LightHit hit;
    float2 texcoord;
};

inline LightHit planarHit(LightRecord light, float t, float pdfDistance, float3 direction, float3 radiance)
{
    LightHit h = noLightHit();
    float cosLight = -dot(xyz(light.n), direction);
    if ((light.info.y & kLightTwoSided) != 0u) cosLight = abs(cosLight);
    if (!(cosLight > 0.0f) || !(light.v.w > 0.0f)) return h;
    h.hit = true;
    h.t = t;
    h.radiance = radiance;
    h.pdf = pdfDistance * pdfDistance / (cosLight * light.v.w);
    return h;
}

inline LightHitTextured intersectLight(LightRecord light, Ray ray, float tmax, float3 from)
{
    LightHitTextured result;
    result.hit = noLightHit();
    result.texcoord = float2(0.0f, 0.0f);
    const uint type = light.info.x;
    const float3 o = ray.origin;
    const float scale = length(ray.direction);
    const float3 d = ray.direction / scale;
    // From here on, distances along the normalized direction.
    const float tmin = ray.tnear * scale;
    tmax *= scale;
    const float3 radiance = xyz(light.radiance);
    if (type == kLightSphere) {
        const float3 c = xyz(light.p0);
        const float r = light.p0.w;
        const float3 oc = c - o;
        const float d2 = dot(oc, oc);
        if (!(d2 > r * r)) return result;
        const float b = dot(oc, d);
        // r^2 minus the squared distance from the centre to the ray's line,
        // that distance taken from the perpendicular vector: d2 - b^2 cancels
        // when the sphere is small and far (float error of d2 against r^2),
        // and missed points near the silhouette that a light sample lands on.
        const float3 perpendicular = oc - d * b;
        const float disc = r * r - dot(perpendicular, perpendicular);
        if (disc < 0.0f) return result;
        const float t = b - sqrt(disc);
        if (!(t > tmin && t < tmax)) return result;
        result.hit.hit = true;
        result.hit.t = t;
        result.hit.radiance = radiance;
        const float3 fc = c - from;
        result.hit.pdf = conePdf(sphereOneMinusCos(r, dot(fc, fc)));
        return result;
    }
    if (type == kLightRect || type == kLightDisk) {
        const float3 n = xyz(light.n);
        const float denom = dot(n, d);
        if (denom == 0.0f) return result;
        const float t = dot(xyz(light.p0) - o, n) / denom;
        if (!(t > tmin && t < tmax)) return result;
        const float3 rel = o + d * t - xyz(light.p0);
        const float3 u = xyz(light.u);
        const float3 v = xyz(light.v);
        const float a = dot(rel, u) / dot(u, u);
        const float b = dot(rel, v) / dot(v, v);
        if (type == kLightRect ? (abs(a) > 1.0f || abs(b) > 1.0f) : (a * a + b * b > 1.0f)) return result;
        result.hit = planarHit(light, t, length(rel + xyz(light.p0) - from), d, radiance);
        result.texcoord = rectTexcoord(a, b);
        if (result.hit.hit && type == kLightRect) {
            const SphericalRect sr = sphericalRect(light, from);
            if (useSphericalRect(sr)) result.hit.pdf = 1.0f / sr.solidAngle;
        }
        return result;
    }
    if (type == kLightCylinder) {
        const float3 axisVector = xyz(light.u);
        const float halfLength = length(axisVector);
        const float r = length(xyz(light.v));
        if (!(halfLength > 0.0f) || !(r > 0.0f)) return result;
        const float3 axis = axisVector / halfLength;
        const float3 oc = o - xyz(light.p0);
        const float3 dp = d - axis * dot(d, axis);
        const float3 op = oc - axis * dot(oc, axis);
        const float a = dot(dp, dp);
        const float b = dot(op, dp);
        const float c = dot(op, op) - r * r;
        if (!(a > 0.0f) || c <= 0.0f) return result; // parallel, or inside: emits outward only
        const float disc = b * b - a * c;
        if (disc < 0.0f) return result;
        const float t = (-b - sqrt(disc)) / a;
        if (!(t > tmin && t < tmax)) return result;
        const float3 q = oc + d * t;
        if (abs(dot(q, axis)) > halfLength) return result;
        const float3 nq = normalize(q - axis * dot(q, axis));
        const float cosLight = -dot(nq, d);
        if (!(cosLight > 0.0f)) return result;
        const CylinderFrame frame = cylinderFrame(light, from);
        if (!frame.valid) return result;
        result.hit.hit = true;
        result.hit.t = t;
        result.hit.radiance = radiance;
        const float3 fq = q + xyz(light.p0) - from;
        result.hit.pdf = cylinderPdfArea(frame, dot(q, axis)) * dot(fq, fq) / cosLight;
        return result;
    }
    return result;
}

// An escaped ray seeing the disk of a distant light with a nonzero angle.
inline LightHit escapedDistantLight(LightRecord light, float3 direction)
{
    LightHit h = noLightHit();
    if (light.info.x != kLightDistant || !(light.u.x > 0.0f)) return h;
    // 1 - cos of the angle to the axis, without the cancellation of 1 - dot near the axis.
    const float3 d = normalize(direction);
    const float3 axis = -normalize(xyz(light.n));
    const float c = dot(d, axis);
    const float s = length(cross(d, axis));
    const float angleOneMinusCos = c >= 0.0f ? s * s / (1.0f + c) : 1.0f - c;
    if (angleOneMinusCos > light.u.x) return h;
    h.hit = true;
    h.t = infinity();
    h.radiance = xyz(light.radiance);
    h.pdf = conePdf(light.u.x);
    return h;
}

// The barycentrics of a triangle's sampled point (sampleLight's texcoord) in
// the primitive's vertex order: the weights of its second and third vertex.
inline float2 primitiveBarycentrics(LightRecord light, float2 weights)
{
    return (light.info.y & kLightSwappedVertices) != 0u ? float2(weights.y, weights.x) : weights;
}
