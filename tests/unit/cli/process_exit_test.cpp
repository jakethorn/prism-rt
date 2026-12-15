// finishLibraryTeardown() returns only after the detached tasks OpenUSD runs
// (here a stage's asynchronous teardown and a slow task of our own) are done,
// and leaves OpenImageIO's thread pool stopped.
#include "core/process_exit.h"

#include <OpenImageIO/imagebuf.h>
#include <OpenImageIO/imagebufalgo.h>
#include <pxr/pxr.h>
#include <pxr/base/work/detachedTask.h>
#include <pxr/usd/usd/stage.h>
#include <pxr/usd/usdGeom/xform.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

int main()
{
    PXR_NAMESPACE_USING_DIRECTIVE

    std::atomic<bool> finished{false};
    {
        auto stage = UsdStage::CreateInMemory();
        for (int i = 0; i < 2000; ++i)
            UsdGeomXform::Define(stage, SdfPath("/World/X" + std::to_string(i)));
        // The stage's maps are destroyed on detached tasks.
    }
    WorkRunDetachedTask([&finished] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        finished = true;
    });
    // Threaded OpenImageIO work, so the pool has workers to stop.
    OIIO::ImageBuf buffer(OIIO::ImageSpec(512, 512, 4, OIIO::TypeDesc::FLOAT));
    OIIO::ImageBufAlgo::fill(buffer, { 0.25f, 0.5f, 0.75f, 1.0f });
    prism::finishLibraryTeardown();
    if (!finished) {
        std::fprintf(stderr, "finishLibraryTeardown returned before a detached task finished\n");
        return 1;
    }
    return 0;
}
