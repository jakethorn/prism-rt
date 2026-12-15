// Shared by the native Hydra task sources (native_tasks.cpp, selection_tasks.cpp,
// pick_task.cpp, presentation_tasks.cpp): the task timer and a factory
// function per task kind, which native_tasks.cpp's task factory calls.
#pragma once

#include "native_tasks.h"

#include <pxr/imaging/hd/task.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>

PXR_NAMESPACE_OPEN_SCOPE

class TaskTimer final {
public:
    TaskTimer(std::atomic<uint64_t> *nanoseconds,
              std::atomic<uint64_t> *calls)
        : nanoseconds(nanoseconds), calls(calls),
          start(std::chrono::steady_clock::now()) {}
    ~TaskTimer()
    {
        nanoseconds->fetch_add(static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count()),
            std::memory_order_relaxed);
        calls->fetch_add(1, std::memory_order_relaxed);
    }
private:
    std::atomic<uint64_t> *nanoseconds;
    std::atomic<uint64_t> *calls;
    std::chrono::steady_clock::time_point start;
};

HdTaskSharedPtr MakeNativeSelectionTask(HdSceneDelegate* delegate, SdfPath const& id,
    HdSceneIndexBaseRefPtr const& scene, std::shared_ptr<prism::hydra::TaskContext> const& context);
HdTaskSharedPtr MakeNativePickTask(HdSceneDelegate* delegate, SdfPath const& id,
    std::shared_ptr<prism::hydra::TaskContext> const& context);
HdTaskSharedPtr MakePresentationInputTask(HdSceneDelegate* delegate, SdfPath const& id,
    std::shared_ptr<prism::hydra::TaskContext> const& context);

PXR_NAMESPACE_CLOSE_SCOPE
