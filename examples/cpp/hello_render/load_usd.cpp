// Loads a USD stage into a scene through the prism_usd library, renders it
// and writes a PPM file.
//
//   hello_usd <scene.usd> <camera prim path> [output.ppm]

#include "write_ppm.h"

#include <prism/renderer.h>
#include <prism/usd.h>

#include <pxr/usd/usd/stage.h>

#include <iostream>

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "usage: hello_usd <scene.usd> <camera prim path> [output.ppm]\n";
        return 2;
    }
    const std::string output = argc > 3 ? argv[3] : "hello_usd.ppm";

    try {
        prism::Renderer renderer;
        prism::Scene scene = renderer.createScene();

        pxr::UsdStageRefPtr stage = pxr::UsdStage::Open(argv[1]);
        if (!stage) throw std::runtime_error(std::string("cannot open ") + argv[1]);
        const prism::usd::LoadResult loaded = prism::usd::Load(scene, stage);
        std::cout << loaded.renderablePlacements() << " placements, " << loaded.lights << " lights, "
                  << loaded.materials << " materials\n";

        // The camera is a prim of the stage; the scene holds it as a camera.
        const prism::CameraId camera = scene.addCamera(prism::usd::LoadCamera(stage, pxr::SdfPath(argv[2])));
        scene.commit();

        prism::SessionOptions options;
        options.device = prism::DevicePreference::Cpu;
        options.camera = camera;
        options.width = 512;
        options.height = 512;
        options.settings.samples = 64;
        options.settings.adaptiveThreshold = 0.0f;
        prism::Session session = renderer.createSession(scene, options);

        const prism::RenderResult result = session.render();
        WritePpm(output, result.aov(prism::Aov::Color));
        std::cout << "wrote " << output << '\n';
    } catch (std::exception const& error) {
        std::cerr << "error: " << error.what() << '\n';
        prism::usd::WaitForBackgroundWork();
        prism::finishDeviceTeardowns();
        return 1;
    }
    prism::usd::WaitForBackgroundWork();
    prism::finishDeviceTeardowns();
    return 0;
}
