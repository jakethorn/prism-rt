// prism_io (include/prism/io.h): render results as image files, through the
// image writer the CLI and prism_hydra_render share (output/image_writer.h).

#include <prism/io.h>

#include "material/material_output_values.h"
#include "output/aov.h"
#include "io/image_writer.h"
#include "renderer/renderer_context.h"

#include <algorithm>
#include <stdexcept>

namespace prism::io {

bool IsMultiChannelFormat(std::string const& path) { return output::IsMultiChannelFormat(path); }

void Write(std::string const& path, RenderResult const& result, Renderer const& renderer, WriteOptions const& options,
           std::vector<std::string>* warnings)
{
    std::vector<Layer> layers = options.layers;
    if (layers.empty()) {
        for (auto const& [aov, image] : result.aovs) layers.push_back({aov, std::string(), 0});
        for (auto const& [name, image] : result.materialAovs) {
            Layer layer;
            layer.materialAov = name;
            layers.push_back(layer);
        }
    }
    const Window& window = result.dataWindow;
    output::Image file;
    file.width = int(window.width);
    file.height = int(window.height);
    file.multiPart = options.multiPart;
    for (auto const& [name, value] : options.oiioAttributes) {
        if (name.empty()) throw Error(ErrorCode::InvalidArgument, "an OpenImageIO attribute has an empty name");
        file.oiioAttributes.push_back({name, value});
    }
    if (!(window.x == 0 && window.y == 0 && window.width == result.width && window.height == result.height)) {
        file.x = int(window.x);
        file.y = int(window.y);
        file.fullWidth = int(result.width);
        file.fullHeight = int(result.height);
    }
    const size_t pixels = size_t(window.width) * window.height;
    // The colour and light AOVs of an EXR go to the output space
    // (ColorOptions::outputSpace); other formats are display-encoded from
    // the working space.
    auto const colors = renderer.context()->colorManagement();
    color::Matrix3 toOutput = color::kIdentity;
    {
        std::string name, error;
        if (!colors->ResolveOutputSpace(colors->requested().outputSpace, &toOutput, &name, &error))
            throw Error(ErrorCode::InvalidArgument, "output space " + error);
        if (output::IsMultiChannelFormat(path) && name != colors->workingSpace()) {
            file.colorSpace = name;
            file.colorSpaceMaterialX = colors->MaterialXSpaceOf(name);
        } else if (!output::IsMultiChannelFormat(path) && !colors->requested().outputSpace.empty() && warnings) {
            warnings->push_back("the output space applies to EXR images; " + path + " is encoded from the working space");
        }
    }
    const bool convert = file.colorSpace.size() && toOutput != color::kIdentity;
    bool beautyTaken = false;
    for (Layer const& layer : layers) {
        if (!layer.materialAov.empty()) {
            // A material AOV: data, written as computed (material_outputs.h).
            const std::string name = layer.name.empty() ? layer.materialAov : layer.name;
            auto found = result.materialAovs.find(layer.materialAov);
            if (found == result.materialAovs.end() || found->second.pixelCount() != pixels ||
                found->second.type() != DataType::Float32) {
                if (warnings) warnings->push_back("Material AOV <" + name + "> was not rendered; skipped");
                continue;
            }
            Image const& image = found->second;
            const unsigned channels = image.channels();
            auto type = result.materialAovTypes.find(layer.materialAov);
            output::ImageLayer out;
            out.name = name;
            for (std::string const& suffix : material_outputs::ChannelSuffixes(
                     type == result.materialAovTypes.end() ? std::string() : type->second, channels))
                out.channels.push_back(name + "." + suffix);
            if (out.channels.size() != channels) {
                if (warnings) warnings->push_back("Material AOV <" + name + "> has unsupported channels; skipped");
                continue;
            }
            out.pixels.assign(image.floats(), image.floats() + pixels * channels);
            file.layers.push_back(std::move(out));
            continue;
        }
        const std::string name = layer.name.empty() ? std::string(AovName(layer.aov)) : layer.name;
        const auto kind = output::AovKindFromName(AovName(layer.aov));
        auto found = result.aovs.find(layer.aov);
        if (found == result.aovs.end() || found->second.pixelCount() != pixels) {
            if (warnings) warnings->push_back("Render var <" + name + "> was not rendered; skipped");
            continue;
        }
        Image const& image = found->second;
        const int available = int(image.channels());
        const int components = layer.components ? int(layer.components) : available;
        const bool beauty = layer.aov == Aov::Color && !beautyTaken;
        beautyTaken = beautyTaken || beauty;
        output::ImageLayer out;
        out.name = name;
        out.color = output::ColorAov(kind);
        out.channels = output::LayerChannels(name, kind, components, beauty);
        out.pixels.resize(pixels * size_t(components));
        // RGB colour renders are opaque: a requested alpha is 1.
        const bool opaqueAlpha = output::ColorAov(kind) && available == 3;
        if (components > available && !opaqueAlpha && warnings)
            warnings->push_back("Render var <" + name + "> asks for " + std::to_string(components) +
                                " channels; the render has " + std::to_string(available) + " (alpha is written as 1)");
        if (image.type() == DataType::Int32) {
            int32_t const* values = image.ints();
            for (size_t p = 0; p < pixels; ++p)
                for (int c = 0; c < components; ++c)
                    out.pixels[p * components + c] = c < available ? float(values[p * available + c]) : 1.0f;
        } else {
            float const* values = image.floats();
            for (size_t p = 0; p < pixels; ++p)
                for (int c = 0; c < components; ++c)
                    out.pixels[p * components + c] = c < available ? values[p * available + c] : 1.0f;
        }
        if (convert && components >= 3 && (output::ColorAov(kind) || output::LightAov(kind)))
            for (size_t p = 0; p < pixels; ++p) {
                float* v = out.pixels.data() + p * components;
                const float r = v[0], g = v[1], b = v[2];
                v[0] = toOutput[0] * r + toOutput[1] * g + toOutput[2] * b;
                v[1] = toOutput[3] * r + toOutput[4] * g + toOutput[5] * b;
                v[2] = toOutput[6] * r + toOutput[7] * g + toOutput[8] * b;
            }
        file.layers.push_back(std::move(out));
    }
    if (file.layers.empty()) throw Error(ErrorCode::InvalidArgument, "nothing to write to " + path);
    try {
        output::WriteImage(path, file, *colors, warnings);
    } catch (Error const&) {
        throw;
    } catch (std::exception const& error) {
        throw Error(ErrorCode::Internal, error.what());
    }
}

Image ToDisplay(Image const& color, Renderer const& renderer)
{
    if (color.empty() || color.type() != DataType::Float32 || (color.channels() != 3 && color.channels() != 4))
        throw Error(ErrorCode::InvalidArgument, "ToDisplay: expected a float colour image with 3 or 4 channels");
    Image encoded(color.width(), color.height(), color.channels());
    std::copy_n(color.floats(), color.valueCount(), encoded.floats());
    output::EncodeForDisplay(encoded.floats(), encoded.pixelCount(), int(encoded.channels()),
                             *renderer.context()->colorManagement());
    return encoded;
}

Image ToDisplay(RenderResult const& result, Renderer const& renderer)
{
    if (result.has(Aov::Color)) return ToDisplay(result.aov(Aov::Color), renderer);
    if (result.has(Aov::Denoised)) return ToDisplay(result.aov(Aov::Denoised), renderer);
    throw Error(ErrorCode::NotFound, "ToDisplay: the result has no colour (Color or Denoised)");
}

} // namespace prism::io
