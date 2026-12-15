#pragma once

#include <OpenImageIO/imageio.h>
#include <pxr/pxr.h>
#include <pxr/base/work/workTBB/detachedTask_impl.h>

namespace prism {

// Waits for the background work of the USD and OpenImageIO libraries before a
// command-line process returns from main. Process exit ends every other thread
// first and only then runs the libraries' static destructors; a thread ended
// while it holds a lock those destructors need leaves them spinning forever.
//
// - OpenUSD hands the teardown of a stage's prim and spec maps to detached
//   tasks (WorkSwapDestroyAsync, WorkMoveDestroyAsync); one ended while it
//   holds the lock of Sdf's path node table hangs the static SdfPath
//   destructors during DLL unload. OpenUSD's own switch for synchronous
//   destruction (WORK_SYNCHRONIZE_ASYNC_DESTROY_CALLS) is read when the
//   libraries load, before main, so a process cannot turn it on for itself.
// - OpenImageIO documents shutdown() for exactly this: it stops its thread
//   pool before the static destructors run.
//
// Call it once the stage and everything else that owns USD objects has been
// released, just before main returns.
inline void finishLibraryTeardown()
{
    PXR_NS::WorkTBB_GetDetachedDispatcher().Wait();
    OIIO::shutdown();
}

} // namespace prism
