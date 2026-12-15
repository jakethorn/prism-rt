#include "exit_guard.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#if defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <pthread.h>
#endif

namespace prism::exit_guard {
namespace {

// Leaked: used while the process exits.
struct State {
    std::atomic<bool> exiting{false};
    std::mutex mutex;
    std::condition_variable ended;
    int64_t running = 0;
};
State& Shared()
{
    static State& state = *new State();
    return state;
}

#if defined(__linux__) || defined(__APPLE__)
bool OnMainThread()
{
#if defined(__linux__)
    return static_cast<pid_t>(syscall(SYS_gettid)) == getpid();
#else
    return pthread_main_np() != 0;
#endif
}

void OnExit()
{
    State& state = Shared();
    if (state.exiting.exchange(true)) return;
    std::unique_lock lock(state.mutex);
    if (state.ended.wait_for(lock, kExitWait, [&] { return state.running == 0; })) return;
    std::fputs("PrismRT: background work still running at exit; exiting without "
               "static destruction\n", stderr);
    std::fflush(nullptr);
    std::_Exit(0);
}

// Destroyed first when the main thread calls exit(): before the exit handlers
// and the static destructors. A main thread that ends otherwise ends the process.
struct MainThreadGuard {
    ~MainThreadGuard() { OnExit(); }
};
#endif

} // namespace

bool Exiting()
{
    return Shared().exiting.load(std::memory_order_relaxed);
}

void Arm()
{
#if defined(__linux__) || defined(__APPLE__)
    static std::once_flag registered;
    std::call_once(registered, [] { std::atexit(OnExit); });
    if (OnMainThread()) {
        thread_local MainThreadGuard guard;
        (void)guard;
    }
#endif
}

void BeginWork()
{
    State& state = Shared();
    std::lock_guard lock(state.mutex);
    ++state.running;
}

void EndWork()
{
    State& state = Shared();
    std::lock_guard lock(state.mutex);
    if (--state.running == 0) state.ended.notify_all();
}

} // namespace prism::exit_guard
