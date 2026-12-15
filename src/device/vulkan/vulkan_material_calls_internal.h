#pragma once

// Functions and types the material call sources share (vulkan_material_calls.cpp,
// vulkan_shader_cache.cpp, vulkan_compile_budget.cpp).

#include "vulkan_material_calls.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <thread>

namespace prism::device::vulkan::detail {

// An environment setting, null when unset or empty.
const char* Setting(const char* name);

// A VkPipelineCache with the data of `file` (empty if missing, torn, for
// another device, or rejected by the driver); `extra` is the value stored with it.
VkPipelineCache LoadPipelineCache(VkDevice device, VkPhysicalDeviceProperties const& properties,
                                  std::filesystem::path const& file, size_t* loadedBytes, uint64_t* extra = nullptr);

// Stores `cache` in `file` if it grew, and destroys it.
void StorePipelineCache(VkDevice device, VkPipelineCache cache, std::filesystem::path const& file,
                        size_t loadedBytes, bool succeeded, uint64_t extra = 0);

// The largest growth of the process's committed memory while it lives, for
// the driver's share of pipeline creation (Windows; zero elsewhere).
class CommitSampler {
public:
    CommitSampler();
    ~CommitSampler();
    int64_t stop();

private:
#ifdef _WIN32
    static int64_t Commit();
    int64_t m_base = 0;
    std::atomic<int64_t> m_peak{0};
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
#endif
};

// DXC processes run at once (PRISM_DXC_JOBS).
unsigned DxcJobs();

// Shaders compiled at once, DXC and driver (PRISM_VULKAN_COMPILE_THREADS).
unsigned CompileThreads();

// Limits the DXC processes running at once.
class DxcSlots {
public:
    explicit DxcSlots(unsigned count) : m_free(count) {}
    void acquire()
    {
        std::unique_lock lock(m_mutex);
        m_ready.wait(lock, [&] { return m_free > 0; });
        --m_free;
    }
    void release()
    {
        {
            std::lock_guard lock(m_mutex);
            ++m_free;
        }
        m_ready.notify_one();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_ready;
    unsigned m_free;
};

// The process's DXC slots.
DxcSlots& Dxc();

} // namespace prism::device::vulkan::detail
