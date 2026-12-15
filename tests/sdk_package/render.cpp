// A USD render through the installed SDK's public API alone (prism_usd and
// prism_io through their imported targets): the stage's camera, a fixed
// sample count without adaptive sampling, seed 1, no denoising, on the CPU
// device, written as EXR. prism_sdk_render_match compares it with the CLI's
// render of the same scene and settings, exactly.
//
//   prism_package_render <scene.usda> <camera prim path> <width> <height> <spp> <output.exr>
#include <prism/io.h>
#include <prism/renderer.h>
#include <prism/usd.h>

#include <pxr/usd/usd/stage.h>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if (argc != 7) {
        std::cerr << "usage: prism_package_render <scene.usda> <camera> <width> <height> <spp> <output.exr>\n";
        return 2;
    }
    int status = 0;
    try {
        prism::Renderer renderer;
        prism::Scene scene = renderer.createScene();
        pxr::UsdStageRefPtr stage = pxr::UsdStage::Open(argv[1]);
        if (!stage) throw std::runtime_error(std::string("cannot open ") + argv[1]);
        if (prism::usd::Load(scene, stage).renderablePlacements() == 0)
            throw std::runtime_error("the scene has no renderable geometry");
        prism::SessionOptions options;
        options.device = prism::DevicePreference::Cpu;
        options.camera = scene.addCamera(prism::usd::LoadCamera(stage, pxr::SdfPath(argv[2])));
        scene.commit();
        options.width = static_cast<unsigned>(std::atoi(argv[3]));
        options.height = static_cast<unsigned>(std::atoi(argv[4]));
        options.settings.samples = std::atoi(argv[5]);
        options.settings.adaptiveThreshold = 0.0f;
        options.settings.seed = 1;
        prism::Session session = renderer.createSession(scene, options);
        const prism::RenderResult result = session.render();
        std::vector<std::string> warnings;
        prism::io::Write(argv[6], result, renderer, {}, &warnings);
        for (auto const& warning : warnings) std::cerr << "warning: " << warning << '\n';
    } catch (std::exception const& error) {
        std::cerr << "error: " << error.what() << '\n';
        status = 1;
    }
    prism::usd::WaitForBackgroundWork();
    prism::finishDeviceTeardowns();
    return status;
}
