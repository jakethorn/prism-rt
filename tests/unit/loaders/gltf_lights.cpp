// KHR_lights_punctual and glTF cameras (docs/gltf.md): the loader's lights render as the equivalent
// hand-built UsdLux-style lights of the scene API do (within noise), a point light and a
// directional light of the same irradiance light the floor's centre alike, a spot light's cone
// limits its light, and the cameras come back as USD-style cameras.
//   prism_gltf_lights_test <tests/gltf directory>
#include <prism/gltf.h>
#include <prism/renderer.h>
#include <prism/scene.h>
#include <prism/session.h>

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

constexpr unsigned kSize = 24;

prism::Matrix4d translate(double x, double y, double z)
{
    prism::Matrix4d m;
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    return m;
}

// The red channel of a kSize x kSize CPU render of `scene` through `camera`.
std::vector<float> render(prism::Renderer const& renderer, prism::Scene& scene, prism::CameraDesc const& camera)
{
    scene.commit();
    prism::SessionOptions options;
    options.device = prism::DevicePreference::Cpu;
    options.width = options.height = kSize;
    options.cameraDesc = camera;
    options.aovs = {prism::Aov::Color};
    options.settings.samples = 256;
    options.settings.adaptiveThreshold = 0.0f;
    prism::Session session = renderer.createSession(scene, options);
    const prism::RenderResult result = session.render();
    prism::Image const& image = result.aov(prism::Aov::Color);
    std::vector<float> red(image.pixelCount());
    for (size_t i = 0; i < red.size(); ++i) red[i] = image.floats()[i * image.channels()];
    return red;
}

double mean(std::vector<float> const& image, unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    double sum = 0.0;
    for (unsigned y = y0; y < y1; ++y)
        for (unsigned x = x0; x < x1; ++x) sum += image[size_t(y) * kSize + x];
    return sum / double((x1 - x0) * (y1 - y0));
}

double whole(std::vector<float> const& image) { return mean(image, 0, 0, kSize, kSize); }
double centre(std::vector<float> const& image) { return mean(image, kSize / 2 - 1, kSize / 2 - 1, kSize / 2 + 1, kSize / 2 + 1); }

// A file's scene (with its lights) and its first camera.
struct Loaded {
    prism::Scene scene;
    prism::gltf::LoadResult result;
    Loaded(prism::Renderer const& renderer, std::string const& path) : scene(renderer.createScene())
    {
        result = prism::gltf::Load(scene, path);
    }
};

void expectClose(double actual, double expected, double relative, std::string const& what)
{
    check(expected > 0.0 && std::abs(actual - expected) <= relative * expected,
          what + ": " + std::to_string(actual) + " against " + std::to_string(expected));
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: prism_gltf_lights_test <tests/gltf directory>\n";
        return 2;
    }
    const std::string directory = argv[1];
    try {
        prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
        options.color = {};
        options.color.workingSpace = "lin_rec709";
        const prism::Renderer renderer(options);
        constexpr float pi = 3.14159265358979323846f;

        // Cameras.
        Loaded floor(renderer, directory + "/loader_floor.gltf");
        check(floor.result.lights.empty(), "the floor file has no lights");
        check(floor.result.cameras.size() == 2, "two cameras");
        if (floor.result.cameras.size() == 2) {
            auto const& top = floor.result.cameras[0];
            auto const& ortho = floor.result.cameras[1];
            check(top.name == "top" && top.index == 0 && ortho.name == "ortho" && ortho.index == 1,
                  "camera names and indices");
            check(top.desc.projection == prism::CameraDesc::Projection::Perspective, "perspective camera");
            check(std::abs(top.desc.verticalAperture / top.desc.focalLength - 2.0f * std::tan(0.4f)) < 1e-5f,
                  "the vertical field of view is yfov");
            check(std::abs(top.desc.horizontalAperture - top.desc.verticalAperture) < 1e-4f, "aspect ratio 1");
            check(std::abs(top.desc.nearClip - 0.1f) < 1e-6f && std::abs(top.desc.farClip - 100.0f) < 1e-3f,
                  "clip range");
            check(top.desc.cameraToWorld.front().value[3][2] == 8.0, "the camera node's translation");
            check(ortho.desc.projection == prism::CameraDesc::Projection::Orthographic &&
                      std::abs(ortho.desc.horizontalAperture - 60.0f) < 1e-4f,
                  "orthographic camera, xmag 3 as 60 tenths of a unit");
        }
        // --camera's choice: by name, else by index; the image's aspect ratio.
        check(&prism::gltf::FindCamera(floor.result.cameras, "ortho") == &floor.result.cameras.at(1) &&
                  &prism::gltf::FindCamera(floor.result.cameras, "0") == &floor.result.cameras.at(0),
              "FindCamera by name and by index");
        try {
            prism::gltf::FindCamera(floor.result.cameras, "nope");
            check(false, "FindCamera throws for an unknown camera");
        } catch (prism::Error const& error) {
            check(error.code() == prism::ErrorCode::NotFound &&
                      std::string(error.what()) == "The glTF scene has no camera 'nope' (cameras: 0 'top', 1 'ortho')",
                  "FindCamera lists the cameras");
        }
        {
            const prism::CameraDesc wide = prism::gltf::CameraForImage(floor.result.cameras.at(0), 200, 100);
            check(wide.horizontalAperture == wide.verticalAperture * 200.0f / 100.0f &&
                      wide.verticalAperture == floor.result.cameras.at(0).desc.verticalAperture,
                  "CameraForImage keeps the vertical field of view at the image's aspect ratio");
        }
        const prism::CameraDesc camera = floor.result.cameras.at(0).desc;

        // A point light of 100 cd at height 5 and a small sphere light of the same radiant intensity
        // (L pi r^2 = 100, radiance 100 / (pi r^2)).
        Loaded point(renderer, directory + "/loader_light_point.gltf");
        check(point.result.lights.size() == 1, "one point light");
        const std::vector<float> pointImage = render(renderer, point.scene, camera);
        Loaded sphere(renderer, directory + "/loader_floor.gltf");
        {
            prism::LightDesc light;
            light.shape = prism::LightDesc::Shape::Sphere;
            light.transform = prism::Constant(translate(0, 0, 5));
            light.radius = 0.05f;
            light.intensity = 100.0f / (pi * light.radius * light.radius);
            sphere.scene.addLight(light);
        }
        const std::vector<float> sphereImage = render(renderer, sphere.scene, camera);
        check(centre(pointImage) > 0.01, "the floor is lit");
        expectClose(whole(pointImage), whole(sphereImage), 0.02, "point light against a sphere light, whole image");
        expectClose(centre(pointImage), centre(sphereImage), 0.02, "point light against a sphere light, centre");

        // 4 lux of directional light is the point light's irradiance at the floor's centre (100 / 5^2).
        Loaded directional(renderer, directory + "/loader_light_directional.gltf");
        const std::vector<float> directionalImage = render(renderer, directional.scene, camera);
        expectClose(centre(directionalImage), centre(pointImage), 0.03, "directional against point light, centre");
        Loaded distant(renderer, directory + "/loader_floor.gltf");
        {
            prism::LightDesc light;
            light.shape = prism::LightDesc::Shape::Distant;
            light.angle = 0.53f;
            light.normalize = true;  // irradiance = intensity
            light.intensity = 4.0f;
            distant.scene.addLight(light);
        }
        const std::vector<float> distantImage = render(renderer, distant.scene, camera);
        expectClose(whole(directionalImage), whole(distantImage), 0.02, "directional light against a distant light");

        // A spot light: the cone of the hand-built shaping, and its outside is dark.
        Loaded spot(renderer, directory + "/loader_light_spot.gltf");
        const std::vector<float> spotImage = render(renderer, spot.scene, camera);
        Loaded cone(renderer, directory + "/loader_floor.gltf");
        {
            prism::LightDesc light;
            light.shape = prism::LightDesc::Shape::Sphere;
            light.transform = prism::Constant(translate(0, 0, 5));
            light.radius = 0.05f;
            light.intensity = 100.0f / (pi * light.radius * light.radius);
            light.shaping.active = true;
            light.shaping.coneAngle = 0.5f * 180.0f / pi;
            light.shaping.coneSoftness = 1.0f - 0.2f / 0.5f;
            cone.scene.addLight(light);
        }
        const std::vector<float> coneImage = render(renderer, cone.scene, camera);
        expectClose(whole(spotImage), whole(coneImage), 0.03, "spot light against a shaped sphere light");
        expectClose(centre(spotImage), centre(pointImage), 0.02, "the spot's axis is lit like the point light");
        check(mean(spotImage, 0, 0, 3, 3) < 0.001 * centre(spotImage), "outside the spot's cone is dark");
        check(whole(spotImage) < 0.9 * whole(pointImage), "the cone lights less of the floor than the point light");
    } catch (std::exception const& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return failures ? 1 : 0;
}
