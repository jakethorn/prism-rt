// The build-time parts of the environments (environment.h): the dome's
// sampling tables and in-memory mip levels, a transformed dome's inverse and
// a composite's selection weights. Lookups and sampling stay inline.

#include "environment.h"

void EnvironmentMap::DomeLevels::build(ImageTexture<Color3> const& image) {
    const int width = image.width, height = image.height;
    std::vector<float> texels(size_t(width) * height * 3);
    std::atomic<bool> failed{false};
    tbb::parallel_for(tbb::blocked_range<int>(0, height, 16), [&](tbb::blocked_range<int> const& range) {
        for (int y = range.begin(); y != range.end(); ++y)
            if (!image.readRow(y, texels.data() + size_t(y) * width * 3, 3)) failed = true;
    });
    if (failed) return;
    float largest = 0.0f;
    bool finite = true;
    for (float v : texels) {
        finite = finite && isFinite(v);
        largest = std::max(largest, std::fabs(v));
    }
    // Non-finite texels: the texture system's lookup, which the
    // callers already sanitize.
    if (!finite) return;
    const bool half = largest <= 65504.0f;
    std::vector<float> next;
    for (int w = width, h = height;;) {
        DomeLevel level;
        level.width = w; level.height = h;
        if (half) {
            level.half.resize(texels.size());
            tbb::parallel_for(tbb::blocked_range<size_t>(0, texels.size(), 1 << 16),
                [&](tbb::blocked_range<size_t> const& range) {
                    for (size_t i = range.begin(); i != range.end(); ++i)
                        level.half[i] = FloatToHalf(texels[i]);
                });
        }
        if (w == 1 && h == 1) {
            if (!half) level.wide = std::move(texels);
            bytes += level.wide.size() * sizeof(float) + level.half.size() * sizeof(uint16_t);
            levels.push_back(std::move(level));
            break;
        }
        const int cw = std::max(1, w / 2), ch = std::max(1, h / 2);
        next.assign(size_t(cw) * ch * 3, 0.0f);
        tbb::parallel_for(tbb::blocked_range<int>(0, ch, 16), [&](tbb::blocked_range<int> const& range) {
            for (int y = range.begin(); y != range.end(); ++y)
                for (int x = 0; x < cw; ++x) {
                    const int x0 = std::min(2 * x, w - 1), x1 = std::min(2 * x + 1, w - 1);
                    const int y0 = std::min(2 * y, h - 1), y1 = std::min(2 * y + 1, h - 1);
                    for (int c = 0; c < 3; ++c)
                        next[(size_t(y) * cw + x) * 3 + c] = 0.25f * (
                            texels[(size_t(y0) * w + x0) * 3 + c] + texels[(size_t(y0) * w + x1) * 3 + c] +
                            texels[(size_t(y1) * w + x0) * 3 + c] + texels[(size_t(y1) * w + x1) * 3 + c]);
                }
        });
        if (!half) level.wide = std::move(texels);
        bytes += level.wide.size() * sizeof(float) + level.half.size() * sizeof(uint16_t);
        levels.push_back(std::move(level));
        texels = std::move(next);
        next.clear();
        w = cw; h = ch;
    }
    valid = true;
}

bool EnvironmentMap::LookupInMemory() {
    static const bool on = [] {
        const char* value = std::getenv("PRISM_ENVIRONMENT_LOOKUP");
        return !(value && std::string_view(value) == "texture");
    }();
    return on;
}

void EnvironmentMap::buildDistribution(prism::color::ColorManagement const& color) {
    texelDensity.clear(); rowStart.clear(); columnStart.clear();
    rowGuide.clear(); columnGuide.clear(); rowCells.clear();
    levelsState.reset();
    auto* image = dynamic_cast<ImageTexture<Color3>*>(texture);
    imageTexture = image;
    if (!image || image->width <= 0 || image->height <= 0) return;
    width = image->width; height = image->height;
    const size_t count = static_cast<size_t>(width) * height;
    const auto rows = [this](auto const& body) {
        tbb::parallel_for(tbb::blocked_range<int>(0, height, 16), [&](tbb::blocked_range<int> const& range) {
            for (int y = range.begin(); y != range.end(); ++y) body(y);
        });
    };
    std::vector<float> weights(count); double total = 0.0;
    std::atomic<bool> readFailed{false};
    levelsState = std::make_shared<DomeLevels>();
    rows([&](int y) {
        std::vector<float> row(static_cast<size_t>(width) * 3);
        if (!image->readRow(y, row.data(), 3)) {
            readFailed = true;
            return;
        }
        for (int x = 0; x < width; ++x) {
            const float* pixel = row.data() + 3*x;
            Color3 c = multiplier * Color3(pixel[0], pixel[1], pixel[2]);
            float lum = std::max(0.0f, color.Luminance(c));
            if (!isFinite(lum)) lum = 0.0f;
            weights[static_cast<size_t>(y)*width+x] = lum;
        }
    });
    if (readFailed) throw std::runtime_error("Cannot read environment sampling distribution");
    for (int y = 0; y < height; ++y) {
        double row = 0.0;
        for (int x = 0; x < width; ++x) row += weights[size_t(y) * width + x];
        total += row * texelSolidAngle(y);
    }
    if (!(total > 0.0) || !isFinite(total)) return;
    luminanceIntegral = float(total);
    // The mean of a cell's four corners (the integral of their bilinear
    // interpolation over it) times its solid angle.
    const auto cellMass = [&](std::vector<float> const& values, int row, int column) {
        const size_t r0 = size_t(std::max(row - 1, 0)) * width, r1 = size_t(std::min(row, height - 1)) * width;
        const size_t c0 = size_t(column), c1 = column + 1 == width ? 0 : size_t(column) + 1;
        return 0.25 * (double(values[r0 + c0]) + values[r0 + c1] + values[r1 + c0] + values[r1 + c1]) *
               cellSolidAngle(uint32_t(row));
    };
    const size_t cells = size_t(height + 1) * width;
    const auto cellRows = [this](auto const& body) {
        tbb::parallel_for(tbb::blocked_range<int>(0, height + 1, 16), [&](tbb::blocked_range<int> const& range) {
            for (int row = range.begin(); row != range.end(); ++row) body(row);
        });
    };
    // What the interpolated luminance integrates to.
    std::vector<double> rowMass(size_t(height) + 1, 0.0);
    cellRows([&](int row) {
        double sum = 0.0;
        for (int column = 0; column < width; ++column) sum += cellMass(weights, row, column);
        rowMass[size_t(row)] = sum;
    });
    double interpolated = 0.0;
    for (double mass : rowMass) interpolated += mass;
    if (!(interpolated > 0.0) || !isFinite(interpolated)) return;
    // The density at the texels' centres. Filtered lookups (a footprint
    // wider than a texel) can show radiance where the texels are black:
    // the uniform mixture keeps full support.
    constexpr double uniformMixture = 0.001;
    texelDensity.resize(count);
    rows([&](int y) {
        for (int x = 0; x < width; ++x)
            texelDensity[size_t(y) * width + x] =
                float((1 - uniformMixture) * weights[size_t(y) * width + x] / interpolated +
                      uniformMixture / (4.0 * 3.14159265358979323846));
    });
    columnStart.resize(cells);
    cellRows([&](int row) {
        std::vector<double> mass(static_cast<size_t>(width));
        double sum = 0.0;
        for (int column = 0; column < width; ++column) sum += mass[size_t(column)] = cellMass(texelDensity, row, column);
        rowMass[size_t(row)] = sum;
        const auto starts = QuantizeStarts(mass.data(), size_t(width));
        std::copy(starts.begin(), starts.end(), columnStart.begin() + size_t(row) * width);
    });
    // The densities sampleLocalDirection and directionPdf give are those
    // of the quantized distribution (DomeCell::scale).
    rowStart = QuantizeStarts(rowMass.data(), size_t(height) + 1);
    rowGuideBits = GuideBits(uint32_t(height) + 1u);
    rowGuide.resize(size_t(1) << rowGuideBits);
    BuildGuide(rowStart.data(), uint32_t(height) + 1u, rowGuideBits, rowGuide.data());
    columnGuideBits = GuideBits(uint32_t(width));
    columnGuide.resize(size_t(height + 1) << columnGuideBits);
    cellRows([&](int row) {
        BuildGuide(columnStart.data() + size_t(row) * width, uint32_t(width), columnGuideBits,
                   columnGuide.data() + (size_t(row) << columnGuideBits));
    });
    constexpr double pi = 3.14159265358979323846;
    rowCells.resize(size_t(height) + 1);
    for (int row = 0; row <= height; ++row) {
        RowCell& cell = rowCells[size_t(row)];
        cell.theta0 = pi * std::max(double(row) - 0.5, 0.0) / height;
        cell.theta1 = pi * std::min(double(row) + 0.5, double(height)) / height;
        cell.cos0 = std::cos(cell.theta0);
        cell.cos1 = std::cos(cell.theta1);
        cell.solidAngle = cellSolidAngle(uint32_t(row));
        cell.versine0 = Versine(cell.theta0);
        cell.versine1 = Versine(cell.theta1);
    }
}

std::vector<uint32_t> EnvironmentMap::QuantizeStarts(const double* masses, size_t n) {
    std::vector<uint32_t> starts(n, 0u);
    double total = 0.0;
    for (size_t i = 0; i < n; ++i) total += masses[i];
    constexpr double scale = 4294967296.0;
    double cumulative = 0.0;
    uint64_t previous = 0;
    for (size_t i = 1; i < n; ++i) {
        cumulative += masses[i - 1];
        uint64_t s = total > 0.0 ? uint64_t(std::llround(cumulative / total * scale)) : uint64_t(i * scale / n);
        s = std::max<uint64_t>(s, previous + 1);
        s = std::min<uint64_t>(s, uint64_t(scale) - (n - i));
        starts[i] = uint32_t(s);
        previous = s;
    }
    return starts;
}

float EnvironmentMap::texelSolidAngle(int y) const {
    constexpr double pi = 3.14159265358979323846;
    return float((4*pi/width)*std::sin(pi*(y+0.5)/height)*std::sin(pi/(2*height)));
}

void TransformedEnvironmentMap::invert() {
    det=m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+m[2]*(m[3]*m[7]-m[4]*m[6]);
    if (!isFinite(det) || std::fabs(det)<1e-12f) {
        std::cerr << "PrismRT: invalid or singular dome transform; using identity\n";
        m={1,0,0,0,1,0,0,0,1}; det=1;
    }
    const float q=1/det;
    inv={ (m[4]*m[8]-m[5]*m[7])*q,(m[2]*m[7]-m[1]*m[8])*q,(m[1]*m[5]-m[2]*m[4])*q,
         (m[5]*m[6]-m[3]*m[8])*q,(m[0]*m[8]-m[2]*m[6])*q,(m[2]*m[3]-m[0]*m[5])*q,
         (m[3]*m[7]-m[4]*m[6])*q,(m[1]*m[6]-m[0]*m[7])*q,(m[0]*m[4]-m[1]*m[3])*q };
}

CompositeEnvironment::CompositeEnvironment(std::vector<const Environment*> environments,
                                           prism::color::ColorManagement const& color)
    : parts(std::move(environments)) {
    double total = 0.0;
    std::vector<double> power(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        const float p = parts[i]->integratedLuminance(color);
        power[i] = isFinite(p) && p > 0.0f ? p : 0.0;
        total += power[i];
    }
    weights.resize(parts.size());
    for (size_t i = 0; i < parts.size(); ++i)
        weights[i] = total > 0.0 ? float(power[i] / total) : 1.0f / float(parts.size());
}

bool EnvironmentHasLobes(Environment const* environment)
{
    if (!environment) return false;
    if (auto const* composite = dynamic_cast<CompositeEnvironment const*>(environment)) {
        for (auto const* part : composite->parts)
            if (EnvironmentHasLobes(part)) return true;
        return false;
    }
    return environment->diffuseFactor != 1.0f || environment->specularFactor != 1.0f;
}
