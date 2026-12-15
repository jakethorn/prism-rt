// The phase functions of media (shaders/integrator/phase.h): Henyey-Greenstein,
// Draine, and the mixtures of two lobes media scatter with (mixed VDFs, and
// the fog of Jendersie and d'Eon 2023). Each density integrates to one, its
// sampler draws from it (chi-square over the cosine, and a uniform azimuth),
// and media of one lobe sample as Henyey-Greenstein, bit for bit.
#include "integrator/cpp/hlsl_math.h"
#include "integrator/path_tracer.h"

#include <algorithm>

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, std::string const& what)
{
    if (ok) return;
    std::printf("FAILED: %s\n", what.c_str());
    ++failures;
}

double Density(MediumCoefficients const& m, double mu) { return 2.0 * 3.14159265358979 * mediumPhasePdf(m, float(mu)); }

// The distribution over [-1, 1] on a grid that is fine towards both ends:
// mu = 1 - 2 t^3 towards 1 (peaks of forward lobes) and its mirror image.
struct Distribution {
    std::vector<double> mu, cdf;
};

Distribution Integrate(MediumCoefficients const& m)
{
    Distribution d;
    const int n = 200000;
    std::vector<double> nodes;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n;
        nodes.push_back(-1.0 + t * t * t);                           // -1 .. 0
    }
    for (int i = n - 1; i >= 0; --i) {
        const double t = double(i) / n;
        nodes.push_back(1.0 - t * t * t);                            // 0 .. 1
    }
    d.mu = nodes;
    d.cdf.assign(nodes.size(), 0.0);
    for (size_t i = 1; i < nodes.size(); ++i)
        d.cdf[i] = d.cdf[i - 1] + 0.5 * (Density(m, nodes[i]) + Density(m, nodes[i - 1])) * (nodes[i] - nodes[i - 1]);
    return d;
}

double At(Distribution const& d, double mu)
{
    const size_t k = size_t(std::upper_bound(d.mu.begin(), d.mu.end(), mu) - d.mu.begin());
    if (k == 0) return 0.0;
    if (k >= d.mu.size()) return d.cdf.back();
    const double f = (mu - d.mu[k - 1]) / (d.mu[k] - d.mu[k - 1]);
    return d.cdf[k - 1] + f * (d.cdf[k] - d.cdf[k - 1]);
}

void Test(std::string const& name, MediumCoefficients const& m)
{
    const Distribution d = Integrate(m);
    Check(std::abs(d.cdf.back() - 1.0) < 2e-3, name + ": the density integrates to " + std::to_string(d.cdf.back()));
    // Chi-square: the cdf of a sample is uniform, so equally likely bins.
    const int bins = 64, azimuths = 16, count = 200000;
    std::vector<int> histogram(bins, 0), around(azimuths, 0);
    // Cosines closer to 1 than float resolves the narrowest lobes' densities are one bin.
    const int last = std::min(bins - 1, std::max(0, int(At(d, 1.0 - 1e-5) / d.cdf.back() * bins)));
    std::mt19937 random(7);
    std::uniform_real_distribution<float> uniform(0.0f, std::nextafter(1.0f, 0.0f));
    const float3 forward = normalize(float3(0.3f, -0.5f, 0.8f));
    const Frame f = frameAround(forward);
    double mean = 0.0;
    for (int i = 0; i < count; ++i) {
        const float3 u(uniform(random), uniform(random), uniform(random));
        const float3 w = sampleMediumPhase(m, forward, u);
        const double mu = std::min(1.0, std::max(-1.0, double(dot(w, forward))));
        mean += mu;
        const double phi = std::atan2(double(dot(w, f.b)), double(dot(w, f.t))) / (2.0 * 3.14159265358979) + 0.5;
        ++histogram[size_t(std::min(last, std::max(0, int(At(d, mu) / d.cdf.back() * bins))))];
        ++around[size_t(std::min(azimuths - 1, std::max(0, int(phi * azimuths))))];
    }
    mean /= count;
    double chi = 0.0, chiAround = 0.0;
    for (int b = 0; b <= last; ++b) {
        const double expected = double(count) / bins * (b == last ? bins - last : 1);
        chi += std::pow(histogram[size_t(b)] - expected, 2) / expected;
    }
    for (int h : around) chiAround += std::pow(h - double(count) / azimuths, 2) / (double(count) / azimuths);
    // At most 63 and 15 degrees of freedom: the 1e-5 quantiles.
    Check(chi < 120.0, name + ": chi-square of the cosine " + std::to_string(chi));
    Check(chiAround < 50.0, name + ": chi-square of the azimuth " + std::to_string(chiAround));
    const double expected = (1.0 - m.weight1) * m.g + m.weight1 * draineMeanCosine(m.g1, m.alpha1);
    Check(std::abs(mean - expected) < 6e-3, name + ": mean cosine " + std::to_string(mean) + ", expected " +
                                                std::to_string(expected));
    std::printf("%-28s integral %.5f chi2 %.1f azimuth %.1f mean cosine %.4f (%.4f)\n", name.c_str(), d.cdf.back(),
                chi, chiAround, mean, expected);
}

MediumCoefficients Medium(PhaseLobes const& lobes)
{
    MediumCoefficients m = noMedium();
    m.g = lobes.g0;
    m.g1 = lobes.g1;
    m.alpha1 = lobes.alpha1;
    m.weight1 = lobes.weight1;
    return m;
}

} // namespace

int main()
{
    for (float g : {-0.9f, -0.3f, 0.0f, 0.2f, 0.7f, 0.95f})
        Test("henyey-greenstein " + std::to_string(g), Medium({g, 0.0f, 0.0f, 0.0f}));
    for (float g : {-0.6f, -0.05f, 0.02f, 0.3f, 0.6f, 0.9f})
        for (float alpha : {0.5f, 5.0f, 30.0f, 250.0f})
            Test("draine " + std::to_string(g) + " " + std::to_string(alpha), Medium({0.0f, g, alpha, 1.0f}));
    for (float d : {0.05f, 0.1f, 0.3f, 1.0f, 1.4f, 1.6f, 3.0f, 4.9f, 5.0f, 10.0f, 25.0f, 50.0f})
        Test("fog " + std::to_string(d), Medium(makePhaseLobes(kPhaseFog0, d, 0.0f, 1.0f, 0.0f)));
    Test("mix 0.8/-0.4", Medium(makePhaseLobes(kPhaseSecond, 0.8f, -0.4f, 0.3f, 0.1f)));
    Test("mix 0/0.9", Medium(makePhaseLobes(kPhaseSecond, 0.0f, 0.9f, 1.0f, 1.0f)));
    Test("fog in a mix", Medium(makePhaseLobes(kPhaseSecond | kPhaseFog1, -0.2f, 10.0f, 0.5f, 0.5f)));

    // The fits join up at the limits of the paper's ranges (in the mean
    // cosine: below and above 1.5 they are different decompositions).
    auto meanCosine = [](PhaseLobes const& p) {
        return (1.0f - p.weight1) * p.g0 + p.weight1 * draineMeanCosine(p.g1, p.alpha1);
    };
    for (float edge : {0.1f, 1.5f, 5.0f})
        Check(std::abs(meanCosine(fogPhase(edge * 0.9999f)) - meanCosine(fogPhase(edge * 1.0001f))) < 0.03f,
              "the fog fits differ at " + std::to_string(edge));
    // Every fit is a distribution.
    for (float d = 0.0f; d < 60.0f; d += 0.01f) {
        const PhaseLobes p = fogPhase(d);
        Check(p.g0 >= 0.0f && p.g0 < 1.0f && std::abs(p.g1) < 1.0f && p.alpha1 >= 0.0f && p.weight1 >= 0.0f &&
                  p.weight1 <= 1.0f, "fog parameters at " + std::to_string(d));
    }
    // Components without weight leave the other's phase function alone.
    const PhaseLobes first = makePhaseLobes(kPhaseSecond, 0.4f, 0.7f, 0.5f, 0.0f);
    Check(first.g0 == 0.4f && first.weight1 == 0.0f, "a second component of no weight");
    const PhaseLobes second = makePhaseLobes(kPhaseSecond, 0.4f, 0.7f, 0.0f, 0.5f);
    Check(second.g0 == 0.7f && second.weight1 == 0.0f, "a first component of no weight");
    // One lobe samples as before lobes, whatever u.z.
    std::mt19937 random(3);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    const MediumCoefficients single = Medium({0.45f, 0.0f, 0.0f, 0.0f});
    const float3 forward = normalize(float3(-0.2f, 0.9f, 0.1f));
    for (int i = 0; i < 1000; ++i) {
        const float2 u(uniform(random), uniform(random));
        const float3 a = sampleMediumPhase(single, forward, float3(u.x, u.y, uniform(random)));
        const float3 b = sampleHenyeyGreenstein(forward, 0.45f, u);
        Check(a.x == b.x && a.y == b.y && a.z == b.z, "one lobe differs from Henyey-Greenstein");
    }
    if (failures) return 1;
    std::printf("phase functions: ok\n");
    return 0;
}
