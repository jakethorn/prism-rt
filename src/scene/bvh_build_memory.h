#pragma once

// The memory policy of a large Embree BVH build (Linux): no transparent huge pages while it runs.

#include <embree4/rtcore.h>

#if defined(__linux__)
#include <mutex>
#include <sys/prctl.h>
#endif

namespace prism {

// While alive, the process takes no transparent huge pages (PR_SET_THP_DISABLE); the previous
// setting is restored when the last of overlapping scopes ends. Embree advises each block of a
// BVH build for huge pages; where the kernel defragments on such faults (THP defrag madvise or
// defer+madvise), every first touch of a block compacts memory synchronously, which mostly fails
// and falls back to 4 KiB pages, with the builder's other threads waiting on the memory map lock.
// A build of several gigabytes then ran on a third of the threads, and twice as long from one
// run to the next. The flag is per process: allocations of other threads in the window also go
// without huge pages. Elsewhere a no-op.
class BvhBuildMemoryScope {
public:
#if defined(__linux__)
    BvhBuildMemoryScope()
    {
        std::lock_guard lock(Mutex());
        if (Depth()++ == 0) {
            const int previous = prctl(PR_GET_THP_DISABLE, 0, 0, 0, 0);
            Previous() = previous < 0 ? -1 : previous;
            if (Previous() == 0) prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
        }
    }
    ~BvhBuildMemoryScope()
    {
        std::lock_guard lock(Mutex());
        if (--Depth() == 0 && Previous() == 0) prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
    }
#else
    BvhBuildMemoryScope() = default;
#endif
    BvhBuildMemoryScope(BvhBuildMemoryScope const&) = delete;
    BvhBuildMemoryScope& operator=(BvhBuildMemoryScope const&) = delete;

private:
#if defined(__linux__)
    static std::mutex& Mutex() { static std::mutex mutex; return mutex; }
    static int& Depth() { static int depth = 0; return depth; }
    // The setting before the outermost scope: 0 allowed (set and restored), 1 already disabled,
    // -1 unknown (left alone).
    static int& Previous() { static int previous = 0; return previous; }
#endif
};

// rtcCommitScene of a scene whose BVH may be large (a top-level scene).
inline void CommitLargeScene(RTCScene scene)
{
    BvhBuildMemoryScope scope;
    rtcCommitScene(scene);
}

} // namespace prism
