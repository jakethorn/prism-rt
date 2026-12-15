#pragma once

// Background destruction of GPU devices. Destroying a GPU device waits for the GPU and for driver
// compiles that cannot be interrupted (a kernel pipeline, a raygen prediction:
// up to seconds). A device hands what it owns to a teardown thread instead,
// so the host call that drops it (a delegate's destruction, a device change,
// the CLI's end) returns at once. The work owns everything it touches.
//
// Process exit: front ends that own their exit (the CLI, prism_hydra_render,
// the Python package's atexit hook) call FinishTeardownsAtExit before
// returning. A host that exits without it (usdview) ends the teardown thread
// with the process on Windows, which leaves the driver to free the device. On
// Linux exit() calls it, unless it already ran (WaitForTeardownsAtExit): the
// driver's exit handlers would otherwise run while a thread is still in
// vkDestroyDevice.

#include "core/internal_export.h"

#include <chrono>
#include <cstdint>
#include <functional>

namespace prism::device {

// The work receives `memoryReleased`, to call once the device memory it
// owns is freed (the rest, such as waiting for compiles, may take longer);
// it is also called when the work ends.
using TeardownWork = std::function<void(std::function<void()> const& memoryReleased)>;

// Runs `work` on its own thread; inline when background teardown is off
// (PRISM_GPU_BACKGROUND_TEARDOWN=0) or the process is exiting
// (FinishTeardownsAtExit ran). `label` names it for PRISM_LOAD_PROFILE.
// Test hook: PRISM_TEST_GPU_TEARDOWN_DELAY_MS delays every background one.
PRISM_INTERNAL_API void RunTeardown(TeardownWork work, const char* label);

// Waits until every running teardown has released its device memory, at
// most `timeout`; false on timeout. A new device calls it before it
// allocates, so it never shares the GPU's memory budget with the device it
// replaces.
PRISM_INTERNAL_API bool WaitForReleasedMemory(std::chrono::milliseconds timeout);

// Waits until every running teardown has ended, at most `timeout`; false on timeout.
PRISM_INTERNAL_API bool WaitForTeardowns(std::chrono::milliseconds timeout);

// Before the process exits: later teardowns run inline, and running ones
// are waited for, at most PRISM_GPU_TEARDOWN_EXIT_SECONDS (default 60;
// the length of a driver compile). False (with a warning) when one is
// still running, which then ends with the process.
PRISM_INTERNAL_API bool FinishTeardownsAtExit();

// Linux: makes exit() call FinishTeardownsAtExit unless it already ran;
// elsewhere nothing. A GPU device calls it before its background teardown:
// its driver is loaded by then, so this exit handler, registered later, runs
// before the driver's.
PRISM_INTERNAL_API void WaitForTeardownsAtExit();

struct TeardownStats {
    uint64_t started = 0;     // handed to a teardown thread
    uint64_t completed = 0;   // of those, ended
    uint64_t running = 0;     // started - completed
    uint64_t holdingMemory = 0; // running and not yet past memoryReleased
};
PRISM_INTERNAL_API TeardownStats Teardowns();

} // namespace prism::device
