#include "device_teardown.h"

#include "core/load_profile.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <format>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include "core/numeric_locale.h"

namespace prism::device {
namespace {

struct Registry {
    std::mutex mutex;
    std::condition_variable changed;
    uint64_t started = 0, completed = 0, holdingMemory = 0;
    bool exiting = false; // FinishTeardownsAtExit ran
};

// Never destroyed: a teardown thread may end while the process exits.
Registry& State()
{
    static Registry* registry = new Registry;
    return *registry;
}

bool BackgroundSetting()
{
    static const bool enabled = [] {
        const char* value = std::getenv("PRISM_GPU_BACKGROUND_TEARDOWN");
        return !(value && std::string_view(value) == "0");
    }();
    return enabled;
}

std::chrono::milliseconds ExitWait()
{
    prism::ScopedCNumericLocale numericLocale;
    const char* value = std::getenv("PRISM_GPU_TEARDOWN_EXIT_SECONDS");
    const double seconds = value && *value ? std::atof(value) : 60.0;
    return std::chrono::milliseconds(int64_t(std::max(0.0, seconds) * 1000.0));
}

void RunInline(TeardownWork const& work)
{
    try {
        work([] {});
    } catch (...) {}
}

} // namespace

void RunTeardown(TeardownWork work, const char* label)
{
    Registry& r = State();
    bool background = BackgroundSetting();
    {
        std::lock_guard lock(r.mutex);
        background = background && !r.exiting;
        if (background) {
            ++r.started;
            ++r.holdingMemory;
        }
    }
    if (!background) {
        RunInline(work);
        return;
    }
    auto body = [work = std::move(work), name = std::string(label)] {
        Registry& r = State();
        bool released = false;
        auto release = [&] {
            std::lock_guard lock(r.mutex);
            if (released) return;
            released = true;
            --r.holdingMemory;
            r.changed.notify_all();
        };
        {
            prism::load_profile::Scope profile(name);
            // Test hook: a teardown that takes this long (a compile still
            // running), for the exit tests.
            if (const char* delay = std::getenv("PRISM_TEST_GPU_TEARDOWN_DELAY_MS"); delay && *delay)
                std::this_thread::sleep_for(std::chrono::milliseconds(std::max(0, std::atoi(delay))));
            try {
                work(release);
            } catch (...) {}
        }
        release();
        std::lock_guard lock(r.mutex);
        ++r.completed;
        r.changed.notify_all();
    };
    try {
        std::thread(std::move(body)).detach();
    } catch (...) {
        // No thread: the caller destroys it.
        body();
    }
}

bool WaitForReleasedMemory(std::chrono::milliseconds timeout)
{
    Registry& r = State();
    std::unique_lock lock(r.mutex);
    return r.changed.wait_for(lock, timeout, [&] { return r.holdingMemory == 0; });
}

bool WaitForTeardowns(std::chrono::milliseconds timeout)
{
    Registry& r = State();
    std::unique_lock lock(r.mutex);
    return r.changed.wait_for(lock, timeout, [&] { return r.completed == r.started; });
}

bool FinishTeardownsAtExit()
{
    Registry& r = State();
    uint64_t running = 0;
    {
        std::lock_guard lock(r.mutex);
        r.exiting = true;
        running = r.started - r.completed;
    }
    if (running == 0) return true;
    const auto start = std::chrono::steady_clock::now();
    const auto wait = ExitWait();
    const bool finished = WaitForTeardowns(wait);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (prism::load_profile::Enabled())
        prism::load_profile::Mark("teardown.exit_wait", std::format("devices={} seconds={:.3f} finished={}",
                                                                    running, seconds, finished ? 1 : 0));
    if (!finished)
        std::cerr << std::format("PrismRT: a GPU device was still being destroyed after {:.1f} s "
                                 "(PRISM_GPU_TEARDOWN_EXIT_SECONDS); exiting without it\n",
                                 std::chrono::duration<double>(wait).count());
    return finished;
}

void WaitForTeardownsAtExit()
{
#if defined(__linux__)
    // Exit handlers run last registered first, and a driver that loads for a
    // later device registers its own then: the wait is registered again for
    // every device, so that it runs before the libraries are shut down. Only
    // the first to run does anything (FinishTeardownsAtExit sets exiting).
    std::atexit([] {
        {
            Registry& r = State();
            std::lock_guard lock(r.mutex);
            if (r.exiting) return;
        }
        FinishTeardownsAtExit();
    });
#endif
}

TeardownStats Teardowns()
{
    Registry& r = State();
    std::lock_guard lock(r.mutex);
    TeardownStats stats;
    stats.started = r.started;
    stats.completed = r.completed;
    stats.running = r.started - r.completed;
    stats.holdingMemory = r.holdingMemory;
    return stats;
}

} // namespace prism::device
