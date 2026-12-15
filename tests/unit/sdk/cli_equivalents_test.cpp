// What the command line does, through the public API (docs/sdk.md): the
// product writer (prism::usd::WriteProduct) writes a layer per var in one
// part or a part per var, with the product's OpenImageIO attributes and the
// result's data window, and skips vars that were not rendered; the --env and
// --env-color environments (prism::EnvironmentFromFile, ConstantEnvironment).
//   prism_cli_equivalents_test <scratch directory> <an existing image file>
#include <prism/renderer.h>
#include <prism/usd_render_settings.h>

#include <OpenImageIO/imageio.h>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, std::string const& message)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAILED: " << message << '\n';
    }
}

template <class F>
bool Throws(F&& call, prism::ErrorCode code)
{
    try {
        call();
    } catch (prism::Error const& error) {
        return error.code() == code;
    }
    return false;
}

prism::Image Filled(unsigned width, unsigned height, unsigned channels, float base)
{
    prism::Image image(width, height, channels);
    float* values = image.floats();
    for (size_t i = 0; i < image.valueCount(); ++i) values[i] = base + float(i) * 0.25f;
    return image;
}

prism::usd::RenderVarSpec Var(std::string const& name, prism::Aov aov, int components)
{
    prism::usd::RenderVarSpec var;
    var.path = "/Render/Vars/" + name;
    var.name = name;
    var.sourceName = name;
    var.aov = aov;
    var.components = components;
    return var;
}

struct Part {
    std::string name;
    std::vector<std::string> channels;
    int x = 0, y = 0, width = 0, height = 0, fullWidth = 0, fullHeight = 0;
    std::string compression;
};

std::vector<Part> ReadParts(std::string const& path)
{
    std::vector<Part> parts;
    auto input = OIIO::ImageInput::open(path);
    if (!input) return parts;
    for (int index = 0; input->seek_subimage(index, 0); ++index) {
        OIIO::ImageSpec const& spec = input->spec();
        parts.push_back({spec.get_string_attribute("name"), spec.channelnames, spec.x, spec.y, spec.width,
                         spec.height, spec.full_width, spec.full_height, spec.get_string_attribute("compression")});
    }
    return parts;
}

} // namespace

int main(int argc, char** argv)
{
    using namespace prism;
    if (argc < 3) {
        std::cerr << "usage: prism_cli_equivalents_test <scratch directory> <an existing image file>\n";
        return 2;
    }
    const std::filesystem::path scratch = argv[1];
    std::filesystem::create_directories(scratch);
    try {
        RendererOptions options = RendererOptions::FromEnvironment();
        options.color = {};
        options.color.workingSpace = "lin_rec709";
        const Renderer renderer(options);

        // A render of an 8 x 6 image's 4 x 3 data window at (2, 1): colour and normals.
        RenderResult result;
        result.width = 8;
        result.height = 6;
        result.dataWindow = Window{2, 1, 4, 3};
        result.traced = true;
        result.aovs[Aov::Color] = Filled(4, 3, 4, 0.0f);
        result.aovs[Aov::Normal] = Filled(4, 3, 3, 1.0f);

        usd::RenderProductSpec product;
        product.path = "/Render/Products/Layers";
        product.width = 8;
        product.height = 6;
        product.vars = {Var("Color", Aov::Color, 4), Var("Normal", Aov::Normal, 3), Var("Albedo", Aov::Albedo, 3)};
        product.oiioAttributes["compression"] = std::string("zip");

        // One part: every rendered var, the beauty unprefixed; the missing var is a warning.
        product.output = (scratch / "layers.exr").string();
        std::vector<std::string> warnings;
        Check(usd::WriteProduct(product, result, renderer, {}, &warnings), "one part: written");
        Check(warnings.size() == 1 && warnings[0].find("/Render/Vars/Albedo") != std::string::npos,
              "a var the result lacks is a warning");
        auto parts = ReadParts(product.output);
        Check(parts.size() == 1, "one part");
        if (parts.size() == 1) {
            Part const& part = parts[0];
            const std::vector<std::string> expected{"R", "G", "B", "A", "Normal.X", "Normal.Y", "Normal.Z"};
            Check(part.channels == expected, "the beauty and the prefixed normal layer");
            Check(part.x == 2 && part.y == 1 && part.width == 4 && part.height == 3 && part.fullWidth == 8 &&
                      part.fullHeight == 6,
                  "the result's data window inside the display window");
            Check(part.compression == "zip", "the product's OpenImageIO attributes");
        }

        // A part per var, named after it.
        product.multiPart = true;
        product.output = (scratch / "parts.exr").string();
        warnings.clear();
        Check(usd::WriteProduct(product, result, renderer, {}, &warnings), "multi-part: written");
        parts = ReadParts(product.output);
        Check(parts.size() == 2 && parts[0].name == "Color" && parts[1].name == "Normal",
              "a part per rendered var, named after it");

        // Material AOVs only go to formats with layers.
        usd::RenderProductSpec png = product;
        png.multiPart = false;
        png.output = (scratch / "beauty.png").string();
        usd::WriteProductOptions writeOptions;
        writeOptions.materialAovs = {"paint"};
        warnings.clear();
        Check(usd::WriteProduct(png, result, renderer, writeOptions, &warnings), "png: written");
        bool warnedMaterial = false;
        for (auto const& warning : warnings) warnedMaterial |= warning.find("material AOVs") != std::string::npos;
        Check(warnedMaterial && std::filesystem::exists(png.output), "material AOVs need layers");

        // Nothing rendered: nothing written.
        usd::RenderProductSpec none = product;
        none.vars = {Var("Albedo", Aov::Albedo, 3)};
        none.vars.push_back(Var("Hydra", Aov::Color, 3));
        none.vars.back().aov.reset();  // a source only the Hydra delegate renders
        none.output = (scratch / "none.exr").string();
        std::filesystem::remove(none.output);
        warnings.clear();
        Check(!usd::WriteProduct(none, result, renderer, {}, &warnings) && warnings.size() == 2 &&
                  !std::filesystem::exists(none.output),
              "no rendered var: false, nothing written");

        // --env and --env-color.
        const std::string image = argv[2];
        const EnvironmentDesc file = EnvironmentFromFile(image, 0.5f);
        Check(file.kind == EnvironmentDesc::Kind::LatLong && file.texture == image &&
                  file.textureColorSpace == "lin_rec709" && file.colorSpace.empty() && file.intensity == 1.0f &&
                  file.exposure == 0.5f,
              "--env: an untransformed lat-long dome at intensity 1");
        Check(Throws([&] { EnvironmentFromFile((scratch / "missing.hdr").string()); }, ErrorCode::NotFound),
              "--env: a missing file throws NotFound");
        const EnvironmentDesc constant = ConstantEnvironment(Color3(0.2f, 0.3f, 0.4f), -1.0f);
        Check(constant.kind == EnvironmentDesc::Kind::Constant && constant.color.y() == 0.3f &&
                  constant.colorSpace == "lin_rec709" && constant.exposure == -1.0f,
              "--env-color: a constant linear Rec.709 radiance");
    } catch (std::exception const& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    if (failures) return 1;
    std::cout << "cli equivalents: ok\n";
    return 0;
}
