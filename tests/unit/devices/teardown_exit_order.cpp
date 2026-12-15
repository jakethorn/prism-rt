// The exit wait for background device teardowns runs before the libraries a
// later device loads are shut down: their exit handlers are registered after
// the first device's wait, and exit handlers run last registered first. A
// process that ended a first device, then a second one, must wait for the
// second one's teardown before the second one's driver is gone.
#include "device/device_teardown.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <unistd.h>

namespace {
std::atomic<bool> gDriverGone{false};
}

int main()
{
#if defined(__linux__)
    // The first device's teardown.
    prism::device::WaitForTeardownsAtExit();
    // The driver of a later device, loaded after that.
    std::atexit([] { gDriverGone = true; });
    // The later device's teardown, still running when the process exits.
    prism::device::WaitForTeardownsAtExit();
    prism::device::RunTeardown([](std::function<void()> const&) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        if (gDriverGone) {
            std::fprintf(stderr, "FAILED: the driver was shut down before the teardown ended\n");
            std::fflush(stderr);
            _exit(1);
        }
    }, "test");
    return 0;
#else
    return 77;
#endif
}
