// One component's library through its imported target (PACKAGE_TEST_<COMPONENT>): a static module's
// objects link with the packages its component finds, and the shared libraries load.
#include <prism/renderer.h>
#if PACKAGE_TEST_USD
#include <prism/usd.h>
#elif PACKAGE_TEST_IO
#include <prism/io.h>
#elif PACKAGE_TEST_GLTF
#include <prism/gltf.h>
#elif PACKAGE_TEST_OBJ
#include <prism/obj.h>
#endif

#include <iostream>

int main()
{
    bool ok = false;
    try {
#if PACKAGE_TEST_USD
        ok = !prism::usd::MaterialPreviewScene().empty();
        prism::usd::WaitForBackgroundWork();
#elif PACKAGE_TEST_IO
        ok = prism::io::IsMultiChannelFormat("image.exr") && !prism::io::IsMultiChannelFormat("image.png");
#else
        // The loader runs and reports the missing file.
        prism::Renderer renderer;
        prism::Scene scene = renderer.createScene();
        try {
#if PACKAGE_TEST_GLTF
            prism::gltf::Load(scene, "missing.gltf");
#else
            prism::obj::Load(scene, "missing.obj");
#endif
        } catch (prism::Error const& error) {
            ok = error.code() == prism::ErrorCode::NotFound;
        }
#endif
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
    }
    prism::finishDeviceTeardowns();
    return ok ? 0 : 1;
}
