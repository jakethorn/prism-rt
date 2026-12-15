#pragma once

// Phase functions of media: Henyey-Greenstein, Draine, and the two-lobe
// mixture of them that a medium may scatter with. Densities are per
// steradian over the angle to the forward direction; all of them integrate
// to one, and the samplers draw from them exactly.
//
//   Henyey-Greenstein  p(mu) = (1 - g^2) / (4 pi (1 + g^2 - 2 g mu)^(3/2))
//   Draine             p(mu) = HG(mu) (1 + alpha mu^2) / (1 + alpha (1 + 2 g^2) / 3)
//
// B. T. Draine, Scattering by Interstellar Dust Grains, ApJ 598 (2003).
// J. Jendersie, E. d'Eon, An Approximate Mie Scattering Function for Fog and
// Cloud Rendering, SIGGRAPH 2023 Talks: fog of water droplets of a diameter
// d (micrometres) scatters with (1 - w) HG(gHG) + w Draine(gD, alpha); the
// parameters are the paper's fits (fogPhase).

#include "types.h"

// Henyey-Greenstein phase function: a direction around the forward
// direction `w` (the direction of travel), sampled exactly (weight one).
inline float3 sampleHenyeyGreenstein(float3 w, float g, float2 u)
{
    float cosTheta;
    if (abs(g) < 1e-3f) {
        cosTheta = 1.0f - 2.0f * u.x;
    } else {
        const float square = (1.0f - g * g) / (1.0f + g - 2.0f * g * u.x);
        cosTheta = (1.0f + g * g - square * square) / (2.0f * g);
    }
    cosTheta = clamp(cosTheta, -1.0f, 1.0f);
    const float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = 2.0f * kPi * u.y;
    const Frame f = frameAround(w);
    return normalize(f.t * (sinTheta * cos(phi)) + f.b * (sinTheta * sin(phi)) + w * cosTheta);
}

// The Henyey-Greenstein density of a direction at cos(angle to the forward
// direction) cosTheta (sampleHenyeyGreenstein's distribution).
inline float henyeyGreensteinPdf(float cosTheta, float g)
{
    if (abs(g) < 1e-3f) return 1.0f / (4.0f * kPi);
    const float denominator = max(1e-7f, 1.0f + g * g - 2.0f * g * cosTheta);
    return (1.0f - g * g) / (4.0f * kPi * denominator * sqrt(denominator));
}

#if PRISM_FEATURE_PHASE_LOBES
// Draine's density; alpha 0 is Henyey-Greenstein's.
inline float drainePdf(float cosTheta, float g, float alpha)
{
    return henyeyGreensteinPdf(cosTheta, g) * (1.0f + alpha * cosTheta * cosTheta) /
           (1.0f + alpha * (1.0f + 2.0f * g * g) / 3.0f);
}

// The part of Draine's distribution at cosines above cosTheta, for 0 < g:
// with s = 1 + g^2 - 2 g mu, the integral of (1 + alpha mu^2) s^(-3/2) is
// elementary in r = sqrt(s).
inline float draineTail(float cosTheta, float g, float alpha)
{
    const float a = 1.0f + g * g;
    const float r1 = 1.0f - g;
    const float r = sqrt(max(r1 * r1, a - 2.0f * g * cosTheta));
    // F(r) = -1/r (1 + c a^2) - 2 c a r + c r^3 / 3, c = alpha / (4 g^2); the
    // difference F(r) - F(r1), with the common factor r - r1 taken out.
    const float c = alpha / (4.0f * g * g);
    const float difference =
        (r - r1) * ((1.0f + c * a * a) / (r * r1) - 2.0f * c * a + c * (r * r + r * r1 + r1 * r1) / 3.0f);
    return (1.0f - g * g) / (2.0f * g) * difference / (1.0f + alpha * (1.0f + 2.0f * g * g) / 3.0f);
}

// The cosine Draine's distribution reaches with probability u above it: the
// Henyey-Greenstein one as the start, then safeguarded Newton steps.
inline float sampleDraineCosine(float g, float alpha, float u)
{
    const bool flip = g < 0.0f;
    const float h = max(abs(g), 1e-2f);
    float low = -1.0f;
    float high = 1.0f;
    // u is the part above: the cosine falls from 1 as u grows.
    const float start = (1.0f - h * h) / (1.0f + h - 2.0f * h * u);
    float mu = clamp((1.0f + h * h - start * start) / (2.0f * h), -1.0f, 1.0f);
    for (int i = 0; i < 12; ++i) {
        const float error = draineTail(mu, h, alpha) - u;
        if (error > 0.0f) low = mu;
        else high = mu;
        // d(tail)/d(mu) = -2 pi p(mu)
        const float next = mu + error / max(1e-6f, 2.0f * kPi * drainePdf(mu, h, alpha));
        const float previous = mu;
        mu = next > low && next < high ? next : 0.5f * (low + high);
        if (abs(mu - previous) < 1e-6f) break;
    }
    return flip ? -mu : mu;
}

inline float3 sampleDraine(float3 w, float g, float alpha, float2 u)
{
    const float cosTheta = clamp(sampleDraineCosine(g, alpha, u.x), -1.0f, 1.0f);
    const float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = 2.0f * kPi * u.y;
    const Frame f = frameAround(w);
    return normalize(f.t * (sinTheta * cos(phi)) + f.b * (sinTheta * sin(phi)) + w * cosTheta);
}

// Draine's mean cosine.
inline float draineMeanCosine(float g, float alpha)
{
    return g * (1.0f + alpha * (3.0f + 2.0f * g * g) / 5.0f) / (1.0f + alpha * (1.0f + 2.0f * g * g) / 3.0f);
}

// A medium's phase function: lobe 0 (Henyey-Greenstein, g0) with probability
// 1 - weight1, lobe 1 (Draine; alpha1 0: Henyey-Greenstein) with weight1.
struct PhaseLobes {
    float g0;
    float g1;
    float alpha1;
    float weight1;
};

// The paper's fits of the parameters by the droplets' diameter d (the
// supplemental material's equations 11 to 14 up to 0.1 micrometres, 15 to 18
// up to 1.5, 19 to 22 up to 5, and 7 to 10 above, which are fitted up to 50).
inline PhaseLobes fogPhase(float diameter)
{
    const float d = clamp(diameter, 0.0f, 50.0f);
    PhaseLobes p;
    if (d <= 0.1f) {
        p.g0 = 13.8f * d * d;
        p.g1 = 1.1456f * d * sin(9.29044f * d);
        p.alpha1 = 250.0f;
        p.weight1 = 0.252977f - 312.983f * pow(d, 4.3f);
    } else if (d < 1.5f) {
        const float l = log(d);
        const float a = (l - 0.238604f) * (l + 1.00667f);
        const float b = 0.507522f - 0.15677f * l;
        p.g0 = 0.862f - 0.143f * l * l;
        p.g1 = 0.379685f * cos(1.19692f * cos(a / b) + 1.37932f * l + 0.0625835f) + 0.344213f;
        p.alpha1 = 250.0f;
        p.weight1 = 0.146209f * cos(3.38707f * l + 2.11193f) + 0.316072f + 0.0778917f * l;
    } else if (d < 5.0f) {
        const float l = log(d);
        const float ll = log(l);
        p.g0 = 0.0604931f * ll + 0.940256f;
        p.g1 = 0.500411f - 0.081287f / (-2.0f * l + tan(l) + 1.27551f);
        p.alpha1 = 7.30354f * l + 6.31675f;
        p.weight1 = 0.026914f * (l - cos(5.68947f * (ll - 0.0292149f))) + 0.376475f;
    } else {
        p.g0 = exp(-0.0990567f / (d - 1.67154f));
        p.g1 = exp(-2.20679f / (d + 3.91029f) - 0.428934f);
        p.alpha1 = exp(3.62489f - 8.29288f / (d + 5.52825f));
        p.weight1 = exp(-0.599085f / (d - 0.641583f) - 0.665888f);
    }
    p.weight1 = clamp(p.weight1, 0.0f, 1.0f);
    return p;
}

// What a material's volume gives (MDL's VDF; its phase functions have no
// generated code): the anisotropy of an anisotropic_vdf, or the particle size
// of a fog_vdf, of up to two components, and their weights.
static const uint kPhaseFog0 = 1u;   // component 0 is a fog_vdf
static const uint kPhaseFog1 = 2u;   // component 1 is
static const uint kPhaseSecond = 4u; // there is a component 1

inline float phaseAnisotropy(float g) { return isfinite(g) ? clamp(g, -0.99f, 0.99f) : 0.0f; }

// A component beside another: a fog_vdf keeps its mean cosine.
inline float componentAnisotropy(float value, bool fog)
{
    if (!fog) return phaseAnisotropy(value);
    const PhaseLobes p = fogPhase(value);
    return phaseAnisotropy((1.0f - p.weight1) * p.g0 + p.weight1 * draineMeanCosine(p.g1, p.alpha1));
}

// One component alone.
inline PhaseLobes makePhaseLobe(bool fog, float value)
{
    if (fog && isfinite(value)) return fogPhase(value);
    const PhaseLobes single = {phaseAnisotropy(value), 0.0f, 0.0f, 0.0f};
    return single;
}

inline PhaseLobes makePhaseLobes(uint kind, float value0, float value1, float weight0, float weight1)
{
    const bool fog0 = (kind & kPhaseFog0) != 0u;
    const bool fog1 = (kind & kPhaseFog1) != 0u;
    const float w0 = isfinite(weight0) ? max(weight0, 0.0f) : 0.0f;
    const float w1 = (kind & kPhaseSecond) != 0u && isfinite(weight1) ? max(weight1, 0.0f) : 0.0f;
    if (!(w1 > 0.0f)) return makePhaseLobe(fog0, value0);
    if (!(w0 > 0.0f)) return makePhaseLobe(fog1, value1);
    const float g0 = componentAnisotropy(value0, fog0);
    const float g1 = componentAnisotropy(value1, fog1);
    const PhaseLobes mixed = {g0, g1, 0.0f, g0 == g1 ? 0.0f : w1 / (w0 + w1)};
    return mixed;
}
#endif

// A direction a medium scatters into, and the density of one. u.z picks the
// lobe, which media of one lobe ignore.
inline float3 sampleMediumPhase(MediumCoefficients m, float3 forward, float3 u)
{
#if PRISM_FEATURE_PHASE_LOBES
    if (u.z < m.weight1)
        return m.alpha1 > 0.0f ? sampleDraine(forward, m.g1, m.alpha1, float2(u.x, u.y))
                               : sampleHenyeyGreenstein(forward, m.g1, float2(u.x, u.y));
#endif
    return sampleHenyeyGreenstein(forward, m.g, float2(u.x, u.y));
}

inline float mediumPhasePdf(MediumCoefficients m, float cosTheta)
{
    const float pdf = henyeyGreensteinPdf(cosTheta, m.g);
#if PRISM_FEATURE_PHASE_LOBES
    if (m.weight1 > 0.0f) return lerpScalar(pdf, drainePdf(cosTheta, m.g1, m.alpha1), m.weight1);
#endif
    return pdf;
}
