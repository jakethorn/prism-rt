#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace prism::session {

inline constexpr unsigned RefinementTileSize = 32;
inline constexpr unsigned MinRefinementTileSize = 8;
// Tiles per render thread a pass should offer (see ChooseRefinementTileSize).
inline constexpr unsigned kTilesPerThread = 8;

struct RefinementTile {
    unsigned x, y, width, height;
    size_t index;
};

// The tile edge for an image: RefinementTileSize, halved while the image would
// have fewer than minTiles tiles. A small image otherwise gives each thread
// one or two tiles per pass, and the pass barrier waits for the slowest.
inline unsigned ChooseRefinementTileSize(unsigned width, unsigned height, size_t minTiles)
{
    unsigned size = RefinementTileSize;
    auto count = [&](unsigned edge) {
        return size_t((width + edge - 1) / edge) * ((height + edge - 1) / edge);
    };
    while (size > MinRefinementTileSize && count(size) < minTiles) size /= 2;
    return size;
}

// Reverse the interleaved coordinate bits so early tiles visit separated
// screen regions. The schedule consumes no random numbers and clips edge tiles.
inline std::vector<RefinementTile> MakeRefinementTiles(unsigned width, unsigned height,
    unsigned tileSize = RefinementTileSize)
{
    const unsigned nx = width / tileSize + (width % tileSize != 0);
    const unsigned ny = height / tileSize + (height % tileSize != 0);
    unsigned bits = 0;
    for (uint64_t extent = 1; extent < std::max(nx, ny); extent <<= 1) ++bits;
    auto key = [bits](unsigned x, unsigned y) {
        uint64_t value = 0;
        for (unsigned bit = 0; bit < bits; ++bit) {
            value = (value << 1) | ((x >> bit) & 1);
            value = (value << 1) | ((y >> bit) & 1);
        }
        return value;
    };
    std::vector<RefinementTile> result;
    result.reserve(static_cast<size_t>(nx) * ny);
    for (unsigned y = 0; y < ny; ++y)
        for (unsigned x = 0; x < nx; ++x)
            result.push_back({x * tileSize, y * tileSize,
                std::min(tileSize, width - x * tileSize),
                std::min(tileSize, height - y * tileSize),
                static_cast<size_t>(y) * nx + x});
    std::sort(result.begin(), result.end(), [&](auto const &a, auto const &b) {
        return key(a.x / tileSize, a.y / tileSize) <
               key(b.x / tileSize, b.y / tileSize);
    });
    return result;
}

} // namespace prism::session
