// Images from memory (Scene::setImage / removeImage): a
// MaterialX image node whose `file` names a registered image reads its
// pixels. An unlit emissive quad seen by an orthographic camera maps one
// texel to one pixel, so with pixel-centre sampling the render is the
// texture (the baking recipe). Checks the texel values for float32, float16,
// uint8 and RGBA images, the same name in two scenes, replacing and removing
// an image, unused and unregistered names, strict mode, and that nothing of
// the registered images outlives the scenes.
//   prism_scene_image_test
//   prism_scene_image_test --render <cpu|vulkan|metal> <output.exr>
// The second form renders the float32 case on a device and writes it, for
// comparing devices.
#include <prism/renderer.h>
#include <prism/io.h>
#include <prism/scene.h>
#include <prism/session.h>

#include "../scoped_cache_dir.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

constexpr unsigned kSize = 8;

prism::MeshDesc quad()
{
    static const std::vector<float> points = {-4, -4, 0, 4, -4, 0, 4, 4, 0, -4, 4, 0};
    static const std::vector<float> uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    static const std::vector<int32_t> counts = {4};
    static const std::vector<int32_t> indices = {0, 1, 2, 3};
    prism::MeshDesc desc;
    desc.points = prism::Constant(prism::BufferView::Of(points, 3, prism::DataType::Float32));
    desc.faceVertexCounts = prism::BufferView::Of(counts, 1, prism::DataType::Int32);
    desc.faceVertexIndices = prism::BufferView::Of(indices, 1, prism::DataType::Int32);
    desc.uvs = prism::BufferView::Of(uvs, 2, prism::DataType::Float32);
    desc.uvsInterpolation = prism::Interpolation::Vertex;
    return desc;
}

// An unlit emitter of the image node reading `file`.
prism::MaterialDesc emitter(std::string const& name, std::string const& file)
{
    prism::MaterialDesc desc;
    desc.kind = prism::MaterialDesc::Kind::MaterialXString;
    desc.name = name;
    desc.document = R"(<?xml version="1.0"?>
<materialx version="1.39" colorspace="lin_rec709">
  <image name="tex" type="color3">
    <input name="file" type="filename" value=")" + file + R"(" />
    <input name="filtertype" type="string" value="closest" />
  </image>
  <standard_surface name="surface" type="surfaceshader">
    <input name="base" type="float" value="0" />
    <input name="specular" type="float" value="0" />
    <input name="emission" type="float" value="1" />
    <input name="emission_color" type="color3" nodename="tex" />
  </standard_surface>
  <surfacematerial name="mat" type="material">
    <input name="surfaceshader" type="surfaceshader" nodename="surface" />
  </surfacematerial>
</materialx>)";
    return desc;
}

prism::RendererOptions options()
{
    prism::RendererOptions result = prism::RendererOptions::FromEnvironment();
    result.color = {};
    result.color.workingSpace = "lin_rec709";
    return result;
}

struct TestScene {
    prism::Scene scene;
    prism::CameraId camera;
    prism::MaterialId material;
};

TestScene build(prism::Renderer const& renderer, prism::MaterialDesc const& material, bool strict = false)
{
    prism::SceneOptions sceneOptions;
    sceneOptions.strict = strict;
    TestScene test{renderer.createScene(sceneOptions), {}, {}};
    prism::InstanceDesc instance;
    instance.prototype = test.scene.addMesh(quad());
    test.material = test.scene.addMaterial(material);
    instance.materials = {test.material};
    test.scene.addInstance(instance);
    prism::CameraDesc camera;
    camera.projection = prism::CameraDesc::Projection::Orthographic;
    camera.horizontalAperture = camera.verticalAperture = 80;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    prism::Matrix4d place;
    place[3][2] = 5;
    camera.cameraToWorld = prism::Constant(place);
    test.camera = test.scene.addCamera(camera);
    return test;
}

// The colour of the committed scene, one texel per pixel.
std::vector<float> render(prism::Renderer const& renderer, prism::Scene& scene, prism::CameraId camera,
                          prism::DevicePreference device = prism::DevicePreference::Cpu,
                          std::string const& output = {})
{
    prism::SessionOptions session;
    session.device = device;
    session.allowFallback = device == prism::DevicePreference::Cpu;
    session.width = session.height = kSize;
    session.camera = camera;
    session.aovs = {prism::Aov::Color};
    session.settings.samples = 4;
    session.settings.adaptiveThreshold = 0.0f;
    session.settings.sampleClamp = 0.0f;
    session.settings.indirectClamp = 0.0f;
    session.settings.pixelSampling = prism::PixelSampling::Center;
    session.settings.textureFiltering = prism::TextureFiltering::Bilinear;
    prism::Session s = renderer.createSession(scene, session);
    const prism::RenderResult result = s.render();
    if (!output.empty()) prism::io::Write(output, result, renderer);
    prism::Image const& color = result.aov(prism::Aov::Color);
    // The RGB of the RGBA colour (alpha is the coverage).
    std::vector<float> rgb;
    for (size_t p = 0; p < size_t(kSize) * kSize; ++p)
        rgb.insert(rgb.end(), color.floats() + p * color.channels(), color.floats() + p * color.channels() + 3);
    return rgb;
}

// Texel (x, y) of the test pattern (top row first), channels r g b a.
// `seed` changes every value. Values go above 1: nothing clamps.
float texel(unsigned x, unsigned y, unsigned c, unsigned seed)
{
    const float base = 0.05f + 0.045f * float((x * 7 + y * 3 + c * 5 + seed * 11) % 64);
    return c == 3 ? 1.0f : base;
}

std::vector<float> pattern(unsigned channels, unsigned seed)
{
    std::vector<float> values;
    for (unsigned y = 0; y < kSize; ++y)
        for (unsigned x = 0; x < kSize; ++x)
            for (unsigned c = 0; c < channels; ++c) values.push_back(texel(x, y, c, seed));
    return values;
}

prism::ImageDesc describe(std::vector<float> const& values, unsigned channels)
{
    prism::ImageDesc image;
    image.width = image.height = kSize;
    image.channels = channels;
    image.data = values.data();
    return image;
}

// The largest difference of the rendered colour (RGB) and the pattern's.
float difference(std::vector<float> const& rendered, unsigned seed)
{
    float worst = 0;
    for (unsigned y = 0; y < kSize; ++y)
        for (unsigned x = 0; x < kSize; ++x)
            for (unsigned c = 0; c < 3; ++c) {
                const float want = texel(x, y, c, seed);
                const float got = rendered[(size_t(y) * kSize + x) * 3 + c];
                worst = std::max(worst, std::abs(got - want) / std::max(1.0f, want));
            }
    return worst;
}

constexpr float kTolerance = 2e-3f;

size_t publishedFiles(std::filesystem::path const& cache)
{
    size_t count = 0;
    std::error_code ec;
    const auto folder = cache / "scene_images";
    if (!std::filesystem::exists(folder, ec)) return 0;
    for (auto const& entry : std::filesystem::recursive_directory_iterator(folder, ec))
        if (entry.is_regular_file()) ++count;
    return count;
}

bool hasError(prism::Scene const& scene, std::string const& text)
{
    for (auto const& diagnostic : scene.diagnostics())
        if (diagnostic.level == prism::DiagnosticLevel::Error && diagnostic.message.find(text) != std::string::npos)
            return true;
    return false;
}

} // namespace

int main(int argc, char** argv)
{
    ScopedCacheDir cache("scene-image");
    // What a crashed process leaves: the folder of a pid no process has, with a
    // file in it. The first image of this process removes it, and nothing else
    // (this process's own folder, a folder that is no pid, a file outside
    // scene_images).
    namespace fs = std::filesystem;
    // The caches' versioned store below the cache folder (docs/caches.md).
    const fs::path store = cache.path() / "v2";
    const fs::path stale = store / "scene_images" / "999999";
    const fs::path ownFolder = store / "scene_images" / std::to_string(
#ifdef _WIN32
        _getpid()
#else
        getpid()
#endif
    );
    const fs::path notAPid = store / "scene_images" / "keep_me";
    const fs::path outside = store / "scene_images_outside.txt";
    for (fs::path const& folder : {stale, ownFolder, notAPid}) {
        fs::create_directories(folder);
        std::ofstream(folder / "x.exr") << "x";
    }
    std::ofstream(outside) << "x";
    try {
        const prism::RendererOptions rendererOptions = options();
        const prism::Renderer renderer(rendererOptions);
        if (argc == 4 && std::string(argv[1]) == "--render") {
            const std::string device = argv[2];
            const std::vector<float> values = pattern(3, 1);
            TestScene test = build(renderer, emitter("bake", "bake_input.exr"));
            test.scene.setImage("bake_input.exr", describe(values, 3));
            test.scene.commit();
            const auto rendered = render(renderer, test.scene, test.camera,
                                         device == "vulkan" ? prism::DevicePreference::Vulkan
                                         : device == "metal" ? prism::DevicePreference::Metal
                                                             : prism::DevicePreference::Cpu, argv[3]);
            std::cout << "wrote " << argv[3] << " (difference from the image " << difference(rendered, 1) << ")\n";
            return 0;
        }
        if (rendererOptions.materials.materialxLibraries.empty()) {
            std::cout << "scene image checks skipped (no PRISM_MATERIALX_LIBRARY_PATH)\n";
            return 77;
        }
        {
            // The texel values of a float32 RGB image (and an unused image).
            const std::vector<float> a = pattern(3, 1);
            TestScene test = build(renderer, emitter("bake", "bake_input.exr"));
            test.scene.setImage("bake_input.exr", describe(a, 3));
            test.scene.setImage("never_named", describe(a, 3));
            test.scene.commit();
            check(publishedFiles(store) >= 1, "a registered image is stored");
            check(!fs::exists(stale), "the folder of a process that no longer exists is removed");
            check(fs::exists(ownFolder / "x.exr"), "this process's own folder is kept");
            check(fs::exists(notAPid / "x.exr"), "a folder that is no process id is kept");
            check(fs::exists(outside), "nothing outside scene_images is touched");
            // The later checks count the files of scene_images.
            std::error_code ignored;
            fs::remove(ownFolder / "x.exr", ignored);
            fs::remove_all(notAPid, ignored);
            const auto first = render(renderer, test.scene, test.camera);
            check(difference(first, 1) < kTolerance, "float32 RGB: the render is the image (" +
                                                          std::to_string(difference(first, 1)) + ")");
            check(!hasError(test.scene, "bake"), "a registered image is not a problem");

            // The same name in another scene with other pixels: both render their own.
            const std::vector<float> b = pattern(3, 2);
            TestScene other = build(renderer, emitter("bake", "bake_input.exr"));
            other.scene.setImage("bake_input.exr", describe(b, 3));
            other.scene.commit();
            check(difference(render(renderer, other.scene, other.camera), 2) < kTolerance,
                  "the same name in a second scene reads that scene's pixels");
            check(difference(render(renderer, test.scene, test.camera), 1) < kTolerance,
                  "the first scene still reads its own pixels");

            // Replacing: the next commit recompiles the material, the render changes.
            test.scene.setImage("bake_input.exr", describe(b, 3));
            check(test.scene.pendingEdits() != 0, "replacing an image is an edit");
            const prism::CommitResult replaced = test.scene.commit();
            check(replaced.materialsCompiled == 1, "replacing an image recompiles the materials that name it");
            check(difference(render(renderer, test.scene, test.camera), 2) < kTolerance,
                  "after replacing, the render shows the new pixels");
            // The same pixels again, or an image nothing names: nothing to do.
            test.scene.setImage("bake_input.exr", describe(b, 3));
            check(test.scene.pendingEdits() == 0, "the same pixels again is no edit");
            test.scene.setImage("never_named", describe(b, 3));
            const prism::CommitResult unused = test.scene.commit();
            check(unused.materialsCompiled == 0, "an image no material names recompiles nothing");

            // Removing: the name is a file again (missing: an Error diagnostic, no throw).
            test.scene.removeImage("bake_input.exr");
            test.scene.removeImage("bake_input.exr");
            const prism::CommitResult removed = test.scene.commit();
            check(removed.materialsCompiled == 1, "removing an image recompiles the materials that name it");
            check(hasError(test.scene, "bake_input.exr"), "a removed image is a missing file again");
            test.scene.setImage("bake_input.exr", describe(a, 3));
            test.scene.commit();
            check(difference(render(renderer, test.scene, test.camera), 1) < kTolerance,
                  "registering the name again brings the image back");
        }
        check(publishedFiles(store) == 0, "the scenes' images are removed with the scenes");

        {
            // RGBA (straight alpha 1), grey and half: the same texels.
            const std::vector<float> rgba = pattern(4, 3);
            TestScene test = build(renderer, emitter("bake", "rgba"));
            test.scene.setImage("rgba", describe(rgba, 4));
            test.scene.commit();
            check(difference(render(renderer, test.scene, test.camera), 3) < kTolerance, "float32 RGBA");

            std::vector<uint8_t> bytes;
            for (unsigned y = 0; y < kSize; ++y)
                for (unsigned x = 0; x < kSize; ++x)
                    for (unsigned c = 0; c < 3; ++c) bytes.push_back(uint8_t((x * 31 + y * 17 + c * 5) % 256));
            prism::ImageDesc image;
            image.width = image.height = kSize;
            image.channels = 3;
            image.format = prism::ImageFormat::UInt8;
            image.data = bytes.data();
            TestScene eight = build(renderer, emitter("bake", "bytes"));
            eight.scene.setImage("bytes", image);
            eight.scene.commit();
            const auto got = render(renderer, eight.scene, eight.camera);
            float worst = 0;
            for (unsigned i = 0; i < kSize * kSize * 3; ++i)
                worst = std::max(worst, std::abs(got[i] - float(bytes[i]) / 255.0f));
            check(worst < 1e-3f, "uint8 values are n / 255 (" + std::to_string(worst) + ")");

            // Half floats given as their bits.
            static const uint16_t bits[] = {0x3800, 0x3400, 0x3C00, 0x4000, 0x3A00, 0x3E00};  // .5 .25 1 2 .75 1.5
            static const float values[] = {0.5f, 0.25f, 1.0f, 2.0f, 0.75f, 1.5f};
            std::vector<uint16_t> halves;
            for (unsigned i = 0; i < kSize * kSize * 3; ++i) halves.push_back(bits[(i / 3 + i) % 6]);
            image.format = prism::ImageFormat::Float16;
            image.data = halves.data();
            TestScene half = build(renderer, emitter("bake", "halves"));
            half.scene.setImage("halves", image);
            half.scene.commit();
            const auto gotHalf = render(renderer, half.scene, half.camera);
            worst = 0;
            for (unsigned i = 0; i < kSize * kSize * 3; ++i)
                worst = std::max(worst, std::abs(gotHalf[i] - values[(i / 3 + i) % 6]));
            check(worst < 1e-3f, "float16 values (" + std::to_string(worst) + ")");
        }
        check(publishedFiles(store) == 0, "the files of the second batch are removed too");

        {
            // A name nothing registered is a file: missing, as today; an Error in strict mode.
            TestScene test = build(renderer, emitter("ghost", "no_such_image.exr"));
            test.scene.setImage("other_name", describe(pattern(3, 1), 3));
            test.scene.commit();
            check(hasError(test.scene, "no_such_image.exr"), "an unregistered missing file is a problem as before");
            bool threw = false;
            try {
                TestScene strict = build(renderer, emitter("ghost", "no_such_image.exr"), true);
                strict.scene.commit();
            } catch (prism::Error const& error) {
                threw = error.code() == prism::ErrorCode::InvalidArgument;
            }
            check(threw, "strict mode fails on an unregistered missing file");
            // The same without a file extension.
            TestScene bare = build(renderer, emitter("ghost_bare", "no_such_image_bare"));
            bare.scene.commit();
            check(hasError(bare.scene, "no_such_image_bare"), "an unregistered name without an extension is a missing file too");
            bool bareThrew = false;
            try {
                TestScene strictBare = build(renderer, emitter("ghost_bare", "no_such_image_bare"), true);
                strictBare.scene.commit();
            } catch (prism::Error const& error) {
                bareThrew = error.code() == prism::ErrorCode::InvalidArgument &&
                            std::string(error.what()).find("no_such_image_bare") != std::string::npos;
            }
            check(bareThrew, "strict mode fails on an unregistered name without an extension");
            // A registered name in a strict scene is fine.
            TestScene strict = build(renderer, emitter("fine", "known"), true);
            strict.scene.setImage("known", describe(pattern(3, 1), 3));
            strict.scene.commit();
            check(strict.scene.revision() == 1, "a registered image passes strict mode");

            // Invalid descriptions throw.
            bool invalid = false;
            try {
                prism::ImageDesc empty;
                strict.scene.setImage("x", empty);
            } catch (prism::Error const& error) {
                invalid = error.code() == prism::ErrorCode::InvalidArgument;
            }
            check(invalid, "an empty image description throws InvalidArgument");
        }
        check(publishedFiles(store) == 0, "nothing is left after the last scene");
    } catch (std::exception const& error) {
        std::cerr << "FAILED with an exception: " << error.what() << '\n';
        return 1;
    }
    if (failures) return 1;
    std::cout << "scene images: all checks passed\n";
    return 0;
}
