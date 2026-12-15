#pragma once

#include <algorithm>
#include <condition_variable>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "cache/cache.h"
#include "cache/trim_engine.h"
#include "internal_export.h"
#include "renderer/runtime.h"

namespace prism {

// The root the caches use now (src/cache/cache.h): the runtime's (the first
// renderer's RendererOptions::cacheDirectory, else the platform's cache
// directory), or this process's temporary folder while the caches are off.
inline std::filesystem::path PersistentCacheRoot() {
    return cache::Root();
}

// A disk budget of `gib` GiB in bytes (at least one).
inline uint64_t PersistentDiskBudgetBytes(double gib) {
    return std::max<uint64_t>(1, static_cast<uint64_t>(gib * 1024.0 * 1024.0 * 1024.0));
}
// The scene pool's budget (src/cache/policy.h): prepared textures, GPU
// copies, published material sources and their fingerprint records.
inline uint64_t PersistentDiskBudgetBytes() {
    return std::max<uint64_t>(1, cache::CurrentPolicy().budgetBytes[size_t(cache::Pool::Scene)]);
}

// The prepared textures share the scene pool's budget with the material
// sources; the trims (src/cache/trim_engine.h) apply it to the pool as a
// whole.
inline uint64_t TextureArtifactBudgetBytes(uint64_t diskBudget) {
    return diskBudget;
}
// Generated MDL is in the installation pool and shares its budget.
inline uint64_t GeneratedArtifactBudgetBytes() {
    return std::max<uint64_t>(1, cache::CurrentPolicy().budgetBytes[size_t(cache::Pool::Installation)]);
}

// Admission accounting is deliberately separate from actual resident memory.
// SDK allocations are opaque; these reservations limit simultaneous expensive
// work, not the geometry and resources already pinned by a published scene.
class PreparationAdmission {
public:
    class Reservation {
    public:
        Reservation(PreparationAdmission& owner, uint64_t estimate) : owner(owner) {
            const auto started = std::chrono::steady_clock::now();
            std::unique_lock lock(owner.mutex);
            bytes = std::max(estimate, owner.observedEstimate);
            owner.changed.wait(lock, [&] {
                return owner.active == 0 ||
                    (bytes <= owner.limit && owner.used <= owner.limit - bytes);
            });
            owner.waitNanoseconds += static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - started).count());
            if (bytes > owner.limit)
                std::cerr << "PrismRT: preparation job exceeds admission budget; running alone\n";
            ++owner.active;
            owner.used += bytes;
            owner.peak = std::max(owner.peak, owner.used);
        }
        ~Reservation() {
            { std::lock_guard lock(owner.mutex); owner.used -= bytes; --owner.active; }
            owner.changed.notify_all();
        }
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        void observe(uint64_t measuredBytes) {
            std::lock_guard lock(owner.mutex);
            owner.observedEstimate = std::max(owner.observedEstimate, measuredBytes);
        }
    private:
        PreparationAdmission& owner;
        uint64_t bytes = 0;
    };
    // Process-wide (the runtime's): its budget is the largest any renderer
    // asked for (Limits::preparationMiB).
    // One per process, in the core library (src/core/module_state.cpp).
    PRISM_INTERNAL_API static PreparationAdmission& Shared();
    uint64_t peakReservedBytes() const { std::lock_guard lock(mutex); return peak; }
    uint64_t admissionWaitNanoseconds() const {
        std::lock_guard lock(mutex); return waitNanoseconds;
    }
    // Raises the budget to `bytes` if it is lower.
    void RaiseLimit(uint64_t bytes) {
        { std::lock_guard lock(mutex); limit = std::max(limit, bytes); }
        changed.notify_all();
    }
private:
    PreparationAdmission() : limit(Runtime::Instance().settings().preparationMiB * 1024 * 1024) {}
    mutable std::mutex mutex;
    std::condition_variable changed;
    uint64_t limit, used = 0, peak = 0, active = 0, observedEstimate = 0;
    uint64_t waitNanoseconds = 0;
};

// Reservations per material compile and template bind, sized to their observed use.
inline constexpr uint64_t kMaterialCompileReservationBytes = 192ull * 1024ull * 1024ull;
// A template bind performs no native JIT, so it needs far less than a full compile.
inline constexpr uint64_t kMaterialBindReservationBytes = 64ull * 1024ull * 1024ull;

// Material compile workers and texture preparation threads per batch:
// Limits::MaterialWorkers and Limits::TexturePreparationThreads
// (renderer/renderer_options.h). One preparation of a W x H image with C
// channels holds the decoded pixels as floats (4WHC bytes), a second such
// buffer while a per-pixel conversion runs, and make_texture's mip chain (a
// third more) plus tile buffers: at most about 2.5 x 4WHC. That is ~120 MiB
// for a 2048x2048 RGB texture (~1 GiB for eight) and ~640 MiB for a
// 4096x4096 RGBA one. The source file copy made while materializing it is
// small by comparison.

} // namespace prism
