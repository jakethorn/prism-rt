#!/usr/bin/env python3
"""Prints kDispersionInverseCdf of shaders/integrator/dispersion.h.

    python tools/dispersion_bands.py

Each ACEScg channel's band is its colour matching function: CIE 1931 2-degree
x-bar, y-bar, z-bar (the multi-lobe fit of Wyman, Sloan and Shirley 2013,
"Simple Analytic Approximations to the CIE XYZ Color Matching Functions")
through the XYZ to AP1 matrix, negative lobes clamped to zero, summed in 1 nm
bins from 380 to 780 nm. The table is each band's inverse cumulative
distribution at 64 equal steps (linear within a bin), the outer tails clamped
to 400-700 nm (blue's upper tail to 560 nm), in micrometres. Standard library
only.
"""
import math

LOW, HIGH, STEPS = 380, 780, 64
UPPER = (700.0, 700.0, 560.0)  # per channel: R, G, B

# XYZ to ACEScg (AP1, D60).
XYZ_TO_AP1 = ((1.6410233797, -0.3248032942, -0.2364246952),
              (-0.6636628587, 1.6153315917, 0.0167563477),
              (0.0117218943, -0.0082844420, 0.9883948585))


def lobe(l, mu, below, above):
    t = (l - mu) / (below if l < mu else above)
    return math.exp(-0.5 * t * t)


def cie1931(l):
    x = 1.056 * lobe(l, 599.8, 37.9, 31.0) + 0.362 * lobe(l, 442.0, 16.0, 26.7) - 0.065 * lobe(l, 501.1, 20.4, 26.2)
    y = 0.821 * lobe(l, 568.8, 46.9, 40.5) + 0.286 * lobe(l, 530.9, 16.3, 31.1)
    z = 1.217 * lobe(l, 437.0, 11.8, 36.0) + 0.681 * lobe(l, 459.0, 26.0, 13.8)
    return x, y, z


def inverse_cdf(channel):
    wavelengths = list(range(LOW, HIGH + 1))
    weights = []
    for l in wavelengths:
        xyz = cie1931(l)
        weights.append(max(0.0, sum(m * v for m, v in zip(XYZ_TO_AP1[channel], xyz))))
    cdf = [0.0]
    for w in weights[:-1]:
        cdf.append(cdf[-1] + w)  # the bin [l, l + 1)
    total = cdf[-1]
    result = []
    for k in range(STEPS + 1):
        q = total * k / STEPS
        j = 0
        while j < len(cdf) - 2 and cdf[j + 1] < q:
            j += 1
        t = 0.0 if cdf[j + 1] == cdf[j] else (q - cdf[j]) / (cdf[j + 1] - cdf[j])
        nm = min(max(wavelengths[j] + t, 400.0), UPPER[channel])
        result.append(nm / 1000.0)
    return result


def main():
    for channel, name in enumerate("RGB"):
        values = ["%.4ff" % v for v in inverse_cdf(channel)]
        print("    // " + name)
        for start in range(0, len(values), 12):
            print("    " + ", ".join(values[start:start + 12]) + ",")


if __name__ == "__main__":
    main()
