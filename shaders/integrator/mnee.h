#pragma once

// Manifold next-event estimation (MNEE; Hanika, Droske and Fascione 2015,
// "Manifold Next Event Estimation"): the geometry of a light path from a
// shading point x through smooth solid glass (Material::smoothGlassIor) to a
// point y on a light. The path tracer's part (PathTracer::mnee*) finds the
// path, weights it and keeps the path tracer from counting it again; this file
// holds the specular constraints, their derivatives and the small linear
// algebra, in the subset of C++ and HLSL that types.h describes.
//
// A path x -> v1 .. vk -> y (k <= kMneeMaxVertices) is specular when at every
// vertex the generalised half vector H = etaPrev wPrev + etaNext wNext (the
// unit directions towards the neighbours times the IOR on their side) is
// parallel to the shading normal. The constraint of a vertex is H's
// normalised tangential part, (Hn . t1, Hn . t2), in an orthonormal frame of
// the normal. Each vertex moves on its surface by (du, dv) along the frame
// of its hit (MneeFrame): triangles by their barycentrics.

#include "light_sampling.h"

// Specular vertices of a path (entering the glass, then leaving it).
static const int kMneeMaxVertices = 2;
// Newton steps, step halvings included.
static const int kMneeIterations = 24;
// Converged when every constraint is below this (the sine of the angle
// between Hn and the normal), or below the rounding of the vertices'
// positions over their shortest segment if that is larger.
static const float kMneeTolerance = 1e-4f;
// A throughput sample of a solved vertex counts when its direction is within
// 1 - kMneeAccept (in cosine, about 2.6 degrees) of the solved direction: the
// whole lobe of qualifying glass, which is ten times narrower.
static const float kMneeAccept = 1e-3f;
// The path tracer leaves to MNEE a path whose first direction lies within
// this squared distance (about 1 degree) of the solution's.
static const float kMneeSameDirection = 3e-4f;
// Solutions that focus the light more than this (G |y - x|^2) are left to
// the path tracer: near a fold of the caustic G grows without bound.
static const float kMneeMaxAmplification = 1e3f;
// M connects to points y whose emitting side faces x at least this much (the
// cosine at y towards x): the light samplers' density at y falls with that
// cosine while the path through the glass may arrive head-on, and their ratio
// weighs the estimate. Points seen more obliquely stay with the path tracer.
static const float kMneeMinFacing = 0.05f;
// The geometric spheres of the light table end shadow rays this fraction
// of their radius short of their surface (PathTracer::vertexLight).
static const float kMneeSphereGap = 0.01f;

// A hit's surface to first order: dp/du, dp/dv, the unit shading normal (as
// the hit's, facing the ray) and its derivatives.
struct MneeFrame {
    float3 dpdu;
    float3 dpdv;
    float3 n;
    float3 dndu;
    float3 dndv;
    bool valid;
};

inline MneeFrame invalidMneeFrame()
{
    const MneeFrame f = {(float3)0.0f, (float3)0.0f, (float3)0.0f, (float3)0.0f, (float3)0.0f, false};
    return f;
}

// A 2x2 matrix by its columns.
struct MneeMat2 {
    float2 c0;
    float2 c1;
};

inline float2 mneeMul(MneeMat2 m, float2 v) { return m.c0 * v.x + m.c1 * v.y; }

inline MneeMat2 mneeMulM(MneeMat2 a, MneeMat2 b)
{
    MneeMat2 r;
    r.c0 = mneeMul(a, b.c0);
    r.c1 = mneeMul(a, b.c1);
    return r;
}

inline MneeMat2 mneeSub(MneeMat2 a, MneeMat2 b)
{
    MneeMat2 r;
    r.c0 = a.c0 - b.c0;
    r.c1 = a.c1 - b.c1;
    return r;
}

inline float mneeDet(MneeMat2 m) { return m.c0.x * m.c1.y - m.c1.x * m.c0.y; }

// The inverse; valid false where the determinant vanishes (relative to the
// entries' scale).
struct MneeInverse {
    MneeMat2 m;
    bool valid;
};

inline MneeInverse mneeInverse(MneeMat2 a)
{
    MneeInverse r;
    const float det = mneeDet(a);
    const float scale = max(max(abs(a.c0.x), abs(a.c0.y)), max(abs(a.c1.x), abs(a.c1.y)));
    r.valid = scale > 0.0f && abs(det) > 1e-12f * scale * scale && isfinite(det);
    const float inv = r.valid ? 1.0f / det : 0.0f;
    r.m.c0 = float2(a.c1.y, -a.c0.y) * inv;
    r.m.c1 = float2(-a.c1.x, a.c0.x) * inv;
    return r;
}

// One vertex's constraint and its derivatives with respect to the (u, v)
// moves of the vertex itself, of the previous and of the next vertex.
struct MneeConstraint {
    float2 c;
    MneeMat2 dSelf;
    MneeMat2 dPrev;
    MneeMat2 dNext;
    // For the geometry term: the derivative by a move of the next point
    // along an arbitrary 3-vector is t . (that) (mneeNextDerivative).
    float3 hn;
    float lh;
    float3 wNext;
    float lNext;
    float etaNext;
    float3 t1;
    float3 t2;
    bool valid;
};

// d(Hn) for a move `delta` of a neighbour seen along unit w at distance len
// with IOR eta.
inline float3 mneeHalfDerivative(float3 delta, float3 w, float len, float eta, float3 hn, float lh)
{
    const float3 dh = (delta - w * dot(w, delta)) * (eta / len);
    return (dh - hn * dot(hn, dh)) / lh;
}

inline float2 mneeProject(float3 v, float3 t1, float3 t2) { return float2(dot(v, t1), dot(v, t2)); }

// The constraint at a vertex with frame f, given the vectors to its
// neighbours (toPrev = prev - p, toNext = next - p) and the IORs on their
// sides. prevDpdu/prevDpdv, nextDpdu/nextDpdv: the neighbours' frames (zero
// for fixed endpoints).
inline MneeConstraint mneeConstraint(float3 toPrev, float3 toNext, float etaPrev, float etaNext, MneeFrame f,
                                     float3 prevDpdu, float3 prevDpdv, float3 nextDpdu, float3 nextDpdv)
{
    MneeConstraint r;
    const float lp = length(toPrev);
    const float ln = length(toNext);
    const float3 wp = toPrev / lp;
    const float3 wn = toNext / ln;
    const float3 h = wp * etaPrev + wn * etaNext;
    const float lh = length(h);
    r.valid = lp > 0.0f && ln > 0.0f && lh > 0.0f && isfinite(lh);
    const float3 hn = r.valid ? h / lh : f.n;
    const Frame frame = frameAround(f.n);
    r.t1 = frame.t;
    r.t2 = frame.b;
    r.c = mneeProject(hn, r.t1, r.t2);
    r.hn = hn;
    r.lh = r.valid ? lh : 1.0f;
    r.wNext = wn;
    r.lNext = r.valid ? ln : 1.0f;
    r.etaNext = etaNext;
    const float lpSafe = r.valid ? lp : 1.0f;
    const float sigma = dot(hn, f.n);
    // Moving a neighbour.
    r.dPrev.c0 = mneeProject(mneeHalfDerivative(prevDpdu, wp, lpSafe, etaPrev, hn, r.lh), r.t1, r.t2);
    r.dPrev.c1 = mneeProject(mneeHalfDerivative(prevDpdv, wp, lpSafe, etaPrev, hn, r.lh), r.t1, r.t2);
    r.dNext.c0 = mneeProject(mneeHalfDerivative(nextDpdu, wn, r.lNext, etaNext, hn, r.lh), r.t1, r.t2);
    r.dNext.c1 = mneeProject(mneeHalfDerivative(nextDpdv, wn, r.lNext, etaNext, hn, r.lh), r.t1, r.t2);
    // Moving the vertex itself: both directions change, and so does the
    // normal (the frame's own change drops out at a solution, Hn = +-n).
    const float3 su = -(mneeHalfDerivative(f.dpdu, wp, lpSafe, etaPrev, hn, r.lh) +
                        mneeHalfDerivative(f.dpdu, wn, r.lNext, etaNext, hn, r.lh));
    const float3 sv = -(mneeHalfDerivative(f.dpdv, wp, lpSafe, etaPrev, hn, r.lh) +
                        mneeHalfDerivative(f.dpdv, wn, r.lNext, etaNext, hn, r.lh));
    r.dSelf.c0 = mneeProject(su, r.t1, r.t2) - mneeProject(f.dndu, r.t1, r.t2) * sigma;
    r.dSelf.c1 = mneeProject(sv, r.t1, r.t2) - mneeProject(f.dndv, r.t1, r.t2) * sigma;
    return r;
}

// The constraint's derivative for a move `delta` of the next point.
inline float2 mneeNextDerivative(MneeConstraint c, float3 delta)
{
    return mneeProject(mneeHalfDerivative(delta, c.wNext, c.lNext, c.etaNext, c.hn, c.lh), c.t1, c.t2);
}

inline float mneeError(float2 c) { return max(abs(c.x), abs(c.y)); }

// The rounding of positions of magnitude up to `reach` over a segment of
// length `segment`: the angle noise of directions between float vertices.
inline float mneeRoundingAngle(float reach, float segment)
{
    return segment > 0.0f ? 8.0f * 1.2e-7f * reach / segment : 1.0f;
}

// The vertex x a connection leaves from, as spawned rays leave it
// (offsetRayOrigin): its point, geometric and shading normals and the
// rounding error of the point.
struct MneeOrigin {
    float3 p;
    float3 ng;
    float3 n;
    float error;
};

inline MneeOrigin mneeOriginOf(SurfaceHit s)
{
    const MneeOrigin o = {s.p, s.n_g, s.n, s.offsetError};
    return o;
}

// A chain of the path tracer's MNEE state (PathState::mnee*): its vertex x,
// the direction the path leaves x by, the glass vertices since, x's depth and
// whether x sampled every light. PathTracer::mneeOwnsChain asks whether M
// returns the chain's path; another strategy that samples the same path (the
// caustic pass) describes it the way the path tracer would have.
struct MneeChain {
    MneeOrigin origin;
    float3 first;
    int count;
    int depth;
    bool allLights;
};

// offsetRayOrigin for an origin.
inline float3 mneeRayOrigin(MneeOrigin o, float3 direction)
{
    float3 n = isZero(o.ng) ? o.n : o.ng;
    if (dot(n, direction) < 0.0f) n = -n;
    const float3 p = float3(offsetCoordinate(o.p.x, n.x), offsetCoordinate(o.p.y, n.y), offsetCoordinate(o.p.z, n.z));
    return p + n * o.error;
}

// A path M found (PathTracer::mneeSolve).
struct MneeResult {
    bool valid;
    int count;         // specular vertices
    float3 first;      // the unit direction from x to the first vertex
    float3 toVertex;   // the unit direction from y to the last vertex
    float geometry;    // |d omega_x / dA_y|: solid angle at x per unit light area
};

inline MneeResult noMneeResult()
{
    const MneeResult r = {false, 0, (float3)0.0f, (float3)0.0f, 0.0f};
    return r;
}

inline float mneeReach(float3 p) { return max(max(abs(p.x), abs(p.y)), abs(p.z)); }
