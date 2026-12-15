// DecodeWithHio (material/materialx/hio_image.h) on OpenEXR files of one to
// four channels, alpha among them, in half and float: the decoded image must
// hold the file's channels in its own layout, exactly. CPU only; OpenUSD's
// hioOpenEXR plugin decodes the files, plain and packaged in a .usdz (read
// through Ar). The decoded layouts by channel names, and without them
// (ExrLayoutOf), are checked directly.
//
// On Linux CTest runs this test with glibc's malloc checker preloaded, which
// aborts the test when a write lands past the end of a heap block.
#include "material/materialx/hio_image.h"

#include <OpenImageIO/filesystem.h>
#include <OpenImageIO/imageio.h>
#ifdef PRISM_USD_HAVE_HIO
#include <pxr/usd/sdf/zipFile.h>
#endif

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string const& message)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", message.c_str());
    ++failures;
}

// A distinct value per pixel and channel, exact in half: alpha is far from
// every colour value.
float Sample(int x, int y, std::string const& name)
{
    const float base = float(1 + x + 8 * y) / 64.0f;
    if (name == "R" || name == "Y") return base;
    if (name == "G") return base + 0.25f;
    if (name == "B") return base + 0.5f;
    if (name == "0") return 0.0f;  // a colour channel the file lacks
    return 2.0f + float(x + 8 * y) / 8.0f;  // A
}

struct Case {
    std::vector<std::string> channels;  // written to the file
    std::vector<std::string> expected;  // the file channel each decoded channel holds
    bool greenIsRed = false;            // green holds red's values in every pixel
    bool packaged = false;              // read from inside a .usdz
};

void Run(std::filesystem::path const& folder, Case const& test, OIIO::TypeDesc type)
{
    std::string name;
    for (auto const& channel : test.channels) name += channel;
    if (test.greenIsRed) name += "_GisR";
    name += type == OIIO::TypeDesc::HALF ? "_half" : "_float";
    if (test.packaged) name += "_usdz";
    auto value = [&](int x, int y, std::string const& channel) {
        return Sample(x, y, test.greenIsRed && channel == "G" ? "R" : channel);
    };

    // Hio's OpenEXR reader fails on a packaged file smaller than the chunk
    // its header read asks for (a packaged asset reads nothing past its end),
    // so the packaged images are larger.
    const int width = test.packaged ? 64 : 5, height = test.packaged ? 32 : 3;
    const int fileChannels = int(test.channels.size());
    OIIO::ImageSpec spec(width, height, fileChannels, type);
    spec.channelnames = test.channels;
    spec.alpha_channel = -1;
    for (int c = 0; c < fileChannels; ++c)
        if (test.channels[c] == "A") spec.alpha_channel = c;
    spec.attribute("compression", "none");
    std::vector<float> values(size_t(width) * height * fileChannels);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < fileChannels; ++c)
                values[(size_t(y) * width + x) * fileChannels + c] = value(x, y, test.channels[c]);
    const std::string path = (folder / (name + ".exr")).string();
    auto writer = OIIO::ImageOutput::create(path);
    const bool written = writer && writer->open(path, spec) &&
        writer->write_image(OIIO::TypeDesc::FLOAT, values.data()) && writer->close();
    check(written, name + ": cannot write the test image");
    if (!written) return;
    std::string source = path;
#ifdef PRISM_USD_HAVE_HIO
    if (test.packaged) {
        // Stored uncompressed in a .usdz, which only Ar opens (as Storm reads
        // textures from packages): OpenImageIO cannot open the packaged path.
        const std::string package = (folder / (name + ".usdz")).string();
        auto zip = PXR_NS::SdfZipFileWriter::CreateNew(package);
        const bool added = !zip.AddFile(path, "image.exr").empty() && zip.Save();
        check(added, name + ": cannot write the package");
        if (!added) return;
        source = package + "[image.exr]";
        check(!OIIO::ImageInput::open(source), name + ": OpenImageIO opens the packaged path");
        (void)OIIO::geterror();
    }
#endif

    const auto decoded = prism::materialx::DecodeWithHio(source);
    check(decoded.has_value(), name + ": not decoded");
    if (!decoded) return;
    check(decoded->extension == ".exr", name + ": extension " + decoded->extension);

    std::vector<unsigned char> bytes(decoded->bytes.begin(), decoded->bytes.end());
    OIIO::Filesystem::IOMemReader memory(bytes.data(), bytes.size());
    auto reader = OIIO::ImageInput::open("decoded.exr", nullptr, &memory);
    check(bool(reader), name + ": the decoded image cannot be read: " + OIIO::geterror());
    if (!reader) return;
    const OIIO::ImageSpec& out = reader->spec();
    const int channels = int(test.expected.size());
    check(out.width == width && out.height == height, name + ": size");
    check(out.nchannels == channels,
          name + ": " + std::to_string(out.nchannels) + " channels, expected " + std::to_string(channels));
    check(out.format == type, name + ": component type " + out.format.c_str());
    if (out.width != width || out.height != height || out.nchannels != channels) return;
    std::vector<float> pixels(size_t(width) * height * channels);
    check(reader->read_image(0, 0, 0, channels, OIIO::TypeDesc::FLOAT, pixels.data()),
          name + ": the decoded pixels cannot be read");
    reader->close();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < channels; ++c) {
                const float got = pixels[(size_t(y) * width + x) * channels + c];
                const float want = value(x, y, test.expected[c]);
                check(got == want, name + ": pixel " + std::to_string(x) + "," + std::to_string(y) +
                                       " channel " + std::to_string(c) + " is " + std::to_string(got) +
                                       ", expected " + std::to_string(want));
            }
}

#ifdef PRISM_USD_HAVE_HIO
// "<channels>:<slot of each channel>", z for a zero channel.
void CheckLayout(int channels, std::optional<std::vector<std::string>> const& names, std::string const& want)
{
    std::string label = std::to_string(channels) + " channels, names";
    if (!names) label += " unknown";
    else
        for (auto const& name : *names) label += " " + name;
    const auto layout = prism::materialx::hio_detail::ExrLayoutOf(channels, names);
    std::string got = std::to_string(layout.channels) + ":";
    for (int c = 0; c < layout.channels; ++c)
        got += layout.slots[size_t(c)] < 0 ? std::string("z") : std::to_string(layout.slots[size_t(c)]);
    check(got == want, "layout of " + label + ": " + got + ", expected " + want);
}
#endif
} // namespace

int main()
{
#ifndef PRISM_USD_HAVE_HIO
    std::printf("hio image decode: no Hio in this build\n");
    return 77;
#else
    const auto folder = std::filesystem::temp_directory_path() /
        ("prism_hio_image_decode_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    const std::vector<Case> cases = {
        {{"R", "G", "B", "A"}, {"R", "G", "B", "A"}},
        {{"R", "G", "B"}, {"R", "G", "B"}},
        {{"Y"}, {"Y"}},
        {{"Y", "A"}, {"Y", "A"}},
        {{"R", "G"}, {"R", "G"}},
        // Green equal to red everywhere: still red and green, by name.
        {{"R", "G"}, {"R", "G"}, true},
        // Alpha never in a colour channel: RGBA with a zero blue.
        {{"R", "G", "A"}, {"R", "G", "0", "A"}},
        {{"A"}, {"A"}},
        {{"Y", "A"}, {"Y", "A"}, false, true},
        {{"R", "G"}, {"R", "G"}, true, true},
        {{"R", "G", "A"}, {"R", "G", "0", "A"}, false, true},
    };
    for (OIIO::TypeDesc type : {OIIO::TypeDesc::FLOAT, OIIO::TypeDesc::HALF})
        for (Case const& test : cases) Run(folder, test, type);

    // By name as nanoexr matches it, in the file's (sorted) order.
    using Names = std::vector<std::string>;
    CheckLayout(2, Names{"diffuse.A", "diffuse.Y"}, "2:03");
    CheckLayout(2, Names{"red", "Alpha"}, "2:03");
    CheckLayout(2, Names{"G", "A"}, "2:13");
    CheckLayout(2, Names{"Z", "A"}, "2:z3");    // Z is not read: a zero grey
    CheckLayout(1, Names{"A"}, "1:3");
    CheckLayout(3, Names{"R", "G", "A"}, "4:01z3");
    CheckLayout(3, Names{"B", "G", "A"}, "4:z123");
    CheckLayout(4, Names{"R", "G", "B", "A"}, "4:0123");
    CheckLayout(4, Names{"R", "G", "A", "Z"}, "4:01z3");
    CheckLayout(2, Names{"G", "B"}, "2:12");
    CheckLayout(2, Names{"R", "Y"}, "2:01");    // Y does not take red's slot
    CheckLayout(2, Names{"Y", "Z"}, "2:01");    // Z is not read: the next free slot
    CheckLayout(1, Names{"depth"}, "1:0");
    CheckLayout(3, Names{"R", "G", "B"}, "3:012");
    // Without the names: the slots Hio gives a read of that many components;
    // three channels of an R+G+A file are R, G and Hio's copy of G.
    CheckLayout(1, std::nullopt, "1:0");
    CheckLayout(2, std::nullopt, "2:01");
    CheckLayout(3, std::nullopt, "3:012");
    CheckLayout(4, std::nullopt, "4:0123");
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    if (failures) {
        std::fprintf(stderr, "hio image decode: %d failures\n", failures);
        return 1;
    }
    std::printf("hio image decode: ok\n");
    return 0;
#endif
}
