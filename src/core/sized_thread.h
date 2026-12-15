#pragma once

// A thread with a stack of a given size. std::thread takes the platform's default for secondary
// threads: 512 KB on macOS and 1 MB on Windows, much less than a main thread's 8 MB. Work that
// recurses deeply with large frames (material compiles of big MaterialX graphs) overflows those. Joined like std::thread; joined in the destructor if still running.

#include "core/internal_export.h"

#include <cstddef>
#include <functional>

namespace prism {

class PRISM_INTERNAL_API SizedThread {
public:
    // The stack a material worker gets: the size of a main thread's.
    static constexpr size_t kWorkerStackBytes = size_t(8) << 20;

    SizedThread(std::function<void()> work, size_t stackBytes = kWorkerStackBytes);
    SizedThread(SizedThread&& other) noexcept;
    SizedThread& operator=(SizedThread&&) = delete;
    SizedThread(SizedThread const&) = delete;
    SizedThread& operator=(SizedThread const&) = delete;
    ~SizedThread();

    void join();

private:
    void* m_handle = nullptr;   // pthread_t (boxed) or a Windows thread handle
};

} // namespace prism
