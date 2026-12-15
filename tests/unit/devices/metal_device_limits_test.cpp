// The Metal device at its limits and beside a rendering scene:
// - PrepareAhead of another scene compiles its pipelines only: the scene
//   prepared before stays bound (no acceleration structures are built for the
//   other scene, and preparing the first again builds none);
// - an image whose buffers exceed the device's largest buffer stops with the
//   buffer-limit error before anything is allocated;
// - a texture wider than Metal's largest texture side (16384 px) is uploaded
//   at a lower resolution: the scene still renders on the GPU.
// Skipped (77) without a Metal device.
#include "device/device.h"
#include "../scene_api_test_util.h"

#include <prism/renderer.h>
#include <prism/scene.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

using namespace prism::device;

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

std::shared_ptr<const std::vector<float>> Floats(std::vector<float> values)
{
    return std::make_shared<const std::vector<float>>(std::move(values));
}

prism::MeshDesc Box(float size)
{
    std::vector<float> points;
    for (int i = 0; i < 8; ++i)
        points.insert(points.end(), {(i & 1 ? 0.5f : -0.5f) * size, (i & 2 ? 1.0f : 0.0f) * size,
                                     (i & 4 ? 0.5f : -0.5f) * size});
    auto counts = std::make_shared<const std::vector<int32_t>>(6, 4);
    auto indices = std::make_shared<const std::vector<int32_t>>(std::vector<int32_t>{
        0, 1, 3, 2, 4, 6, 7, 5, 0, 4, 5, 1, 2, 3, 7, 6, 0, 2, 6, 4, 1, 5, 7, 3});
    prism::MeshDesc mesh;
    mesh.points = prism::Constant(prism::BufferView::Of(Floats(points), 3, prism::DataType::Float32));
    mesh.faceVertexCounts = prism::BufferView::Of(counts, 1, prism::DataType::Int32);
    mesh.faceVertexIndices = prism::BufferView::Of(indices, 1, prism::DataType::Int32);
    mesh.subdivision.scheme = prism::SubdivisionDesc::Scheme::None;
    return mesh;
}

SceneManager& BoxScene(prism::Scene& api, float size)
{
    prism::InstanceDesc instance;
    instance.prototype = api.addMesh(Box(size));
    api.addInstance(instance);
    api.commit();
    return prism::detail::SceneAccess::committed(api);
}

// A quad whose UsdPreviewSurface reads a `width` x 16 texture.
std::filesystem::path WriteTexturedScene(std::filesystem::path const& dir, int width)
{
    std::filesystem::create_directories(dir);
    {
        std::ofstream image(dir / "wide.ppm", std::ios::binary | std::ios::trunc);
        image << "P6\n" << width << " 16\n255\n";
        std::vector<char> row(size_t(width) * 3);
        for (int x = 0; x < width; ++x) {
            row[size_t(x) * 3 + 0] = char(x * 255 / width);
            row[size_t(x) * 3 + 1] = char(128);
            row[size_t(x) * 3 + 2] = char(40);
        }
        for (int y = 0; y < 16; ++y) image.write(row.data(), std::streamsize(row.size()));
    }
    const std::filesystem::path scene = dir / "wide.usda";
    std::ofstream usda(scene, std::ios::trunc);
    usda << R"(#usda 1.0
(
    upAxis = "Y"
)
def Mesh "Quad" (
    prepend apiSchemas = ["MaterialBindingAPI"]
)
{
    int[] faceVertexCounts = [4]
    int[] faceVertexIndices = [0, 1, 2, 3]
    point3f[] points = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)]
    texCoord2f[] primvars:st = [(0, 0), (1, 0), (1, 1), (0, 1)] (interpolation = "vertex")
    uniform token subdivisionScheme = "none"
    rel material:binding = </Looks/Wide>
}
def Scope "Looks"
{
    def Material "Wide"
    {
        token outputs:surface.connect = </Looks/Wide/Surface.outputs:surface>
        def Shader "Surface"
        {
            uniform token info:id = "UsdPreviewSurface"
            color3f inputs:diffuseColor.connect = </Looks/Wide/Texture.outputs:rgb>
            token outputs:surface
        }
        def Shader "Texture"
        {
            uniform token info:id = "UsdUVTexture"
            asset inputs:file = @./wide.ppm@
            float2 inputs:st.connect = </Looks/Wide/UV.outputs:result>
            float3 outputs:rgb
        }
        def Shader "UV"
        {
            uniform token info:id = "UsdPrimvarReader_float2"
            token inputs:varname = "st"
            float2 outputs:result
        }
    }
}
)";
    return scene;
}

} // namespace

int main()
{
    try {
        const auto options = prism::test::TestRendererOptions();
        prism::DeviceResources resources(options.devices);
        std::string note;
        auto device = CreateDevice(DevicePreference::Metal, resources, &note);
        if (!device || device->Info().kind != DeviceKind::Metal) {
            std::cout << "no Metal device: skipped (" << note << ")\n";
            return 77;
        }
        device->RequireDevice();
        prism::Renderer renderer(options);

        // PrepareAhead leaves the bound scene alone.
        prism::Scene first = renderer.createScene();
        prism::Scene second = renderer.createScene();
        SceneManager& a = BoxScene(first, 1.0f);
        SceneManager& b = BoxScene(second, 2.0f);
        device->Prepare(a);
        const AccelerationStats prepared = device->Acceleration();
        check(prepared.structuresBuilt > 0, "preparing a scene builds its acceleration structures");
        device->PrepareAhead(b);
        const AccelerationStats ahead = device->Acceleration();
        check(ahead.structuresBuilt == prepared.structuresBuilt && ahead.structuresKept == prepared.structuresKept,
              "PrepareAhead of another scene builds no acceleration structures");
        device->Prepare(a);
        check(device->Acceleration().structuresBuilt == prepared.structuresBuilt,
              "the scene prepared before PrepareAhead is still the bound one");

        // Over the largest buffer: the limit error, before any buffer exists
        // (the request's arrays are not touched).
        {
            PassRequest request;
            request.width = 65536;
            request.height = 65536;
            std::string failure;
            try {
                device->RenderPass(a, request);
            } catch (std::exception const& error) {
                failure = error.what();
            }
            check(failure.find("does not fit the GPU") != std::string::npos,
                  "an image over the largest buffer stops with the limit error: " + failure);
        }

        // A texture wider than 16384 px renders on the GPU (RequireDevice
        // turns a CPU fallback into an exception).
        {
            const std::string tag = std::to_string(static_cast<unsigned long>(
#ifdef _WIN32
                _getpid()
#else
                getpid()
#endif
                ));
            const auto dir = std::filesystem::temp_directory_path() / ("prism_metal_wide_texture_" + tag);
            const auto path = WriteTexturedScene(dir, 20000);
            prism::Scene textured = renderer.createScene();
            SceneManager& scene = prism::test::LoadUsd(textured, path.string());
            std::string failure;
            try {
                device->Prepare(scene);
            } catch (std::exception const& error) {
                failure = error.what();
            }
            check(failure.empty(), "a 20000 px wide texture renders on the GPU: " + failure);
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } catch (std::exception const& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    if (failures) return 1;
    std::cout << "Metal device limit checks passed\n";
    return 0;
}
