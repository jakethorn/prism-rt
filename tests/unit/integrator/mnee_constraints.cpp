// The specular constraints of manifold next-event estimation
// (shaders/integrator/mnee.h): a refraction that obeys Snell's law has a zero
// constraint, the derivatives match finite differences on a curved surface,
// and the geometry term of one refraction through a plane matches the solid
// angle that a small patch of the light subtends through it, found by
// solving each refraction directly.
#include "integrator/cpp/hlsl_math.h"
#include "integrator/path_tracer.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

int failures = 0;

struct D3 {
    double x, y, z;
    D3(double a, double b, double c) : x(a), y(b), z(c) {}
};

void Check(bool ok, std::string const& what)
{
    if (ok) return;
    std::printf("FAILED: %s\n", what.c_str());
    ++failures;
}

// A sphere of radius r around the origin, parameterised by angles (u, v):
// position, frame and normal derivatives (outward normal).
struct SpherePoint {
    float3 p;
    MneeFrame f;
};

SpherePoint OnSphere(float r, float u, float v)
{
    const float3 n(std::sin(v) * std::cos(u), std::cos(v), std::sin(v) * std::sin(u));
    const float3 nu(-std::sin(v) * std::sin(u), 0.0f, std::sin(v) * std::cos(u));
    const float3 nv(std::cos(v) * std::cos(u), -std::sin(v), std::cos(v) * std::sin(u));
    SpherePoint s;
    s.p = n * r;
    s.f.n = n;
    s.f.dpdu = nu * r;
    s.f.dpdv = nv * r;
    s.f.dndu = nu;
    s.f.dndv = nv;
    s.f.valid = true;
    return s;
}

// The point on the plane z = 0 where light from x (above, in air) refracts
// into glass of IOR eta towards y (below): 1-D Newton along the line under
// x and y, in double precision.
D3 RefractionPoint(D3 x, D3 y, double eta)
{
    const double dx = y.x - x.x, dy = y.y - x.y;
    const double length = std::sqrt(dx * dx + dy * dy);
    const double ex = length > 0 ? dx / length : 1.0, ey = length > 0 ? dy / length : 0.0;
    // s along the line from x's foot: n1 sin1 = eta sin2.
    double s = length * 0.5;
    for (int i = 0; i < 100; ++i) {
        auto f = [&](double t) {
            const double a = t / std::sqrt(t * t + x.z * x.z);
            const double b = (length - t) / std::sqrt((length - t) * (length - t) + y.z * y.z);
            return a - eta * b;
        };
        const double h = 1e-7 * std::max(1.0, length);
        const double fs = f(s);
        const double d = (f(s + h) - f(s - h)) / (2 * h);
        s -= fs / d;
    }
    return D3(x.x + ex * s, x.y + ey * s, 0.0);
}

} // namespace

int main()
{
    // Snell's law at a plane: zero constraint.
    {
        const float eta = 1.5f;
        const float3 x(0.3f, -0.2f, 1.0f), y(1.1f, 0.4f, -0.7f);
        const D3 q = RefractionPoint(D3(x.x, x.y, x.z), D3(y.x, y.y, y.z), eta);
        const float3 p(float(q.x), float(q.y), 0.0f);
        MneeFrame f;
        f.n = float3(0.0f, 0.0f, 1.0f);
        f.dpdu = float3(1.0f, 0.0f, 0.0f);
        f.dpdv = float3(0.0f, 1.0f, 0.0f);
        f.dndu = f.dndv = float3(0.0f);
        f.valid = true;
        const MneeConstraint c = mneeConstraint(x - p, y - p, 1.0f, eta, f, float3(0.0f), float3(0.0f), float3(0.0f),
                                                float3(0.0f));
        Check(c.valid && mneeError(c.c) < 1e-5f, "Snell's refraction satisfies the constraint");
        const MneeConstraint off = mneeConstraint(x - p - float3(0.05f, 0.0f, 0.0f), y - p, 1.0f, eta, f,
                                                  float3(0.0f), float3(0.0f), float3(0.0f), float3(0.0f));
        Check(mneeError(off.c) > 1e-3f, "a moved neighbour breaks it");
    }

    // Derivatives against central differences on a sphere (the vertex and
    // both neighbours on spheres of their own), away from a solution.
    {
        const float u = 0.7f, v = 1.1f, h = 1e-3f;
        const float3 prevCenter(0.3f, 2.5f, -0.4f), nextCenter(-0.2f, -2.2f, 0.5f);
        auto constraint = [&](float du, float dv, float pu, float pv, float nu, float nv) {
            const SpherePoint s = OnSphere(1.0f, u + du, v + dv);
            const SpherePoint a = OnSphere(0.5f, 0.2f + pu, 0.4f + pv);
            const SpherePoint b = OnSphere(0.5f, 2.0f + nu, 2.5f + nv);
            return mneeConstraint(prevCenter + a.p - s.p, nextCenter + b.p - s.p, 1.0f, 1.5f, s.f, a.f.dpdu, a.f.dpdv,
                                  b.f.dpdu, b.f.dpdv);
        };
        const MneeConstraint c = constraint(0, 0, 0, 0, 0, 0);
        auto near = [](float2 analytic, float2 numeric, float sigmaTerm) {
            const float scale = std::max(1.0f, std::max(std::abs(numeric.x), std::abs(numeric.y)));
            return std::abs(analytic.x - numeric.x) <= 2e-3f * scale + sigmaTerm &&
                   std::abs(analytic.y - numeric.y) <= 2e-3f * scale + sigmaTerm;
        };
        auto diff = [&](float2 plus, float2 minus) { return (plus - minus) * (0.5f / h); };
        Check(near(c.dPrev.c0, diff(constraint(0, 0, h, 0, 0, 0).c, constraint(0, 0, -h, 0, 0, 0).c), 0.0f),
              "dC/du of the previous vertex");
        Check(near(c.dPrev.c1, diff(constraint(0, 0, 0, h, 0, 0).c, constraint(0, 0, 0, -h, 0, 0).c), 0.0f),
              "dC/dv of the previous vertex");
        Check(near(c.dNext.c0, diff(constraint(0, 0, 0, 0, h, 0).c, constraint(0, 0, 0, 0, -h, 0).c), 0.0f),
              "dC/du of the next vertex");
        Check(near(c.dNext.c1, diff(constraint(0, 0, 0, 0, 0, h).c, constraint(0, 0, 0, 0, 0, -h).c), 0.0f),
              "dC/dv of the next vertex");
        // The vertex's own derivative leaves out the frame's rotation, which
        // is O(|C|) away from a solution: compare at a solution instead.
    }

    // The vertex's own derivative at a solution: move the next point until
    // the constraint vanishes (Newton on the next point's sphere angles).
    {
        const float eta = 1.5f;
        const float3 prev(0.2f, 3.0f, 0.1f);
        float nu = 0.3f, nv = 2.6f; // the next point on a sphere of radius 3 inside
        auto at = [&](float du, float dv, float pu, float pv) {
            const SpherePoint s = OnSphere(1.0f, 0.5f + du, 0.6f + dv);
            const SpherePoint b = OnSphere(3.0f, nu + pu, nv + pv);
            return mneeConstraint(prev - s.p, b.p - s.p, 1.0f, eta, s.f, float3(0.0f), float3(0.0f), b.f.dpdu,
                                  b.f.dpdv);
        };
        for (int i = 0; i < 30; ++i) {
            const MneeConstraint c = at(0, 0, 0, 0);
            const MneeInverse inv = mneeInverse(c.dNext);
            if (!inv.valid) break;
            const float2 d = mneeMul(inv.m, c.c);
            nu -= d.x;
            nv -= d.y;
        }
        const MneeConstraint c = at(0, 0, 0, 0);
        Check(mneeError(c.c) < 1e-5f, "the next point solves the constraint");
        const float h = 1e-3f;
        const float2 du = (at(h, 0, 0, 0).c - at(-h, 0, 0, 0).c) * (0.5f / h);
        const float2 dv = (at(0, h, 0, 0).c - at(0, -h, 0, 0).c) * (0.5f / h);
        Check(std::abs(c.dSelf.c0.x - du.x) < 3e-3f && std::abs(c.dSelf.c0.y - du.y) < 3e-3f,
              "dC/du of the vertex at a solution");
        Check(std::abs(c.dSelf.c1.x - dv.x) < 3e-3f && std::abs(c.dSelf.c1.y - dv.y) < 3e-3f,
              "dC/dv of the vertex at a solution");
    }

    // The geometry term through a plane (k = 1): -J^-1 dC/dy gives the
    // vertex's move per move of y; the solid angle at x per area at y
    // against directly solved refractions of a small square around y.
    {
        const float eta = 1.5f;
        const D3 x(0.0, 0.0, 1.0), y(0.8, 0.3, -0.6);
        const D3 q = RefractionPoint(x, y, eta);
        const float3 xf(0.0f, 0.0f, 1.0f), yf(0.8f, 0.3f, -0.6f), p(float(q.x), float(q.y), 0.0f);
        MneeFrame f;
        f.n = float3(0.0f, 0.0f, 1.0f);
        f.dpdu = float3(1.0f, 0.0f, 0.0f);
        f.dpdv = float3(0.0f, 1.0f, 0.0f);
        f.dndu = f.dndv = float3(0.0f);
        f.valid = true;
        const MneeConstraint c =
            mneeConstraint(xf - p, yf - p, 1.0f, eta, f, float3(0.0f), float3(0.0f), float3(0.0f), float3(0.0f));
        const float3 ny = normalize(float3(0.2f, -0.3f, 1.0f)); // the light faces up and a little sideways
        const Frame fy = frameAround(ny);
        MneeMat2 b;
        b.c0 = mneeNextDerivative(c, fy.t);
        b.c1 = mneeNextDerivative(c, fy.b);
        MneeMat2 dy = mneeMulM(mneeInverse(c.dSelf).m, b);
        const float3 m0 = (f.dpdu * dy.c0.x + f.dpdv * dy.c0.y) * -1.0f;
        const float3 m1 = (f.dpdu * dy.c1.x + f.dpdv * dy.c1.y) * -1.0f;
        const float3 toP = p - xf;
        const float dist = length(toP);
        const float3 w = toP / dist;
        const float g = length(cross((m0 - w * dot(w, m0)) / dist, (m1 - w * dot(w, m1)) / dist));
        // Numerically: directions at x to the refraction points of y +- e.
        const double e = 1e-4;
        auto direction = [&](double a, double bb) {
            const D3 yy(y.x + e * (a * fy.t.x + bb * fy.b.x), y.y + e * (a * fy.t.y + bb * fy.b.y),
                             y.z + e * (a * fy.t.z + bb * fy.b.z));
            const D3 r = RefractionPoint(x, yy, eta);
            const D3 d(r.x - x.x, r.y - x.y, r.z - x.z);
            const double l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            return D3(d.x / l, d.y / l, d.z / l);
        };
        const D3 a0 = direction(1, 0), a1 = direction(-1, 0), b0 = direction(0, 1), b1 = direction(0, -1);
        const D3 du((a0.x - a1.x) / (2 * e), (a0.y - a1.y) / (2 * e), (a0.z - a1.z) / (2 * e));
        const D3 dv((b0.x - b1.x) / (2 * e), (b0.y - b1.y) / (2 * e), (b0.z - b1.z) / (2 * e));
        const D3 cr(du.y * dv.z - du.z * dv.y, du.z * dv.x - du.x * dv.z, du.x * dv.y - du.y * dv.x);
        const double numeric = std::sqrt(cr.x * cr.x + cr.y * cr.y + cr.z * cr.z);
        std::printf("geometry term: %.6g analytic, %.6g numeric\n", g, numeric);
        Check(std::abs(g - numeric) < 2e-3 * numeric, "the geometry term through a plane");
    }

    if (failures == 0) std::printf("mnee constraints: all passed\n");
    return failures == 0 ? 0 : 1;
}
