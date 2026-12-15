// Prepared 8-bit sRGB textures hold the correctly rounded sRGB EOTF of every
// code, on every platform: an 8-bit image of all 256 codes is prepared with
// the sRGB transfer, and each texel of level 0 must equal powf's exact value
// rounded to float. The reference takes the power in double precision and
// checks that the exact value is nowhere near a float rounding boundary, so
// the double's own error cannot change the rounding.
#include "texture/texture_service.h"
#include "core/resource_limits.h"

#include <OpenImageIO/imagebuf.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, std::string const &message)
{
    if (!condition) throw std::runtime_error(message);
}

// The sRGB EOTF of code k, correctly rounded to float, or a failure when the
// double-precision value is too close to a float rounding boundary to decide.
float Reference(int k)
{
    const float a = static_cast<float>(k) * (1.0f / 255.0f);
    if (a <= 0.04045f) return a / 12.92f;  // one correctly rounded division
    const double exact = std::pow(static_cast<double>((a + 0.055f) / 1.055f), static_cast<double>(2.4f));
    const float rounded = static_cast<float>(exact);
    // The two float rounding boundaries around `rounded`: halfway to each neighbour.
    const double below = 0.5 * (static_cast<double>(std::nextafter(rounded, 0.0f)) + rounded);
    const double above = 0.5 * (static_cast<double>(std::nextafter(rounded, 2.0f)) + rounded);
    const double margin = 16.0 * std::abs(exact) * 0x1p-52;  // well over pow's double error
    require(exact - below > margin && above - exact > margin,
            "code " + std::to_string(k) + " is too close to a float rounding boundary to check");
    return rounded;
}

} // namespace

int main()
{
    try {
        const auto root = std::filesystem::temp_directory_path() /
            ("prism_texture_srgb_decode_test_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        // 256 x 1, RGB: R holds code x, G code 255 - x, B code (x * 7) % 256.
        OIIO::ImageBuf image(OIIO::ImageSpec(256, 1, 3, OIIO::TypeDesc::UINT8));
        std::vector<uint8_t> codes(256 * 3);
        for (int x = 0; x < 256; ++x) {
            codes[size_t(x) * 3 + 0] = uint8_t(x);
            codes[size_t(x) * 3 + 1] = uint8_t(255 - x);
            codes[size_t(x) * 3 + 2] = uint8_t((x * 7) % 256);
        }
        require(image.set_pixels(OIIO::ROI(0, 256, 0, 1, 0, 1, 0, 3), OIIO::TypeDesc::UINT8, codes.data()),
                "cannot fill the 8-bit image");
        const auto source = root / "codes.png";
        require(image.write(source.string()), "cannot write the 8-bit image");

        prism::TextureServiceOptions options;
        options.cacheDirectory = root / "cache";
        options.diskBudgetBytes = prism::TextureArtifactBudgetBytes(prism::PersistentDiskBudgetBytes(1.0));
        options.backgroundWrites = false;
        auto service = prism::TextureService::Create(options);
        auto resource = service->prepare(source, prism::MdlTexturePrepareOptions(2.2f));
        require(bool(resource), "cannot prepare the 8-bit image: " + prism::TextureService::lastError());

        std::vector<float> texels(256 * 3);
        require(service->readPixels(*resource, 0, 0, 256, 1, 0, 3, texels.data()),
                "cannot read the prepared texels: " + prism::TextureService::lastError());
        int mismatches = 0;
        for (size_t i = 0; i < texels.size(); ++i) {
            const float expected = Reference(codes[i]);
            if (std::memcmp(&expected, &texels[i], sizeof expected) != 0) {
                if (++mismatches <= 5)
                    std::fprintf(stderr, "code %d: prepared %a, correctly rounded %a\n", int(codes[i]),
                                 double(texels[i]), double(expected));
            }
        }
        require(mismatches == 0, std::to_string(mismatches) + " prepared texels are not correctly rounded");

        resource.reset();
        service.reset();
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::cout << "srgb decode: 256 codes x 3 channels correctly rounded\n";
        return 0;
    } catch (std::exception const &error) {
        std::cerr << "prism_texture_srgb_decode_test: " << error.what() << '\n';
        return 1;
    }
}
