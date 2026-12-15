#pragma once

// The trim engine (docs/cache_internals.md, "Trims"): what is removed, in
// which order, and when trims run.
//
// A trim covers a cache store and its shader store (store.h; one store when
// they coincide) and both pools (policy.h):
//  1. Scan, without any lock, at background I/O priority and within
//     PolicyTrimRequest::scanBudget: every file's size and modification time, the
//     usage index, the manifests. Files a live manifest lists are locked:
//     never removed and not counted.
//  2. Under the store's lock held exclusively, in batches of at most
//     kExclusiveBatch (store.h) with kBatchYield between them: read what
//     live manifests appended since (ManifestFollower), drop candidates a
//     live manifest now lists, stat each victim again and skip it when its
//     modification time changed since the scan, delete, release; repeat. A
//     store with a live manifest it cannot read loses no entry. The texture
//     system forgets victims before the lock is taken. Temporaries and the
//     older layout, which no manifest lists, go without the store's lock.
//  3. Fold dead manifests into the usage index, remove them, write the index.
// Order of removal, unlocked files only: dead sessions' temporaries and
// session-scoped entries; files unused for longer than their pool's maximum
// age (unless the absence guard is on, usage_index.h); pipeline caches whose
// driver tag no device used for driverTagUnseenDays; then, per pool while
// over its budget, GPU copies first, then the least recently used, skipping
// files used within recentUseHours. A floor eviction (disk_guard.h) removes
// at least the requested bytes, oldest first, ignoring budgets and the grace.
//
// When trims run (the triggers below):
//  - start: after the first scene load of the process has listed its
//    entries, on a background task; skipped when another process holds
//    .trim.lock or the last full trim is younger than kStartTrimSpacing;
//  - while adding: after the process wrote another eighth of a pool's budget
//    (at least kPeriodicMinBytes) since its last trim;
//  - last renderer closed: background trim of other processes' unlocked
//    files; this process keeps its manifests;
//  - release (ReleaseCache): stamps and unlocks this process's entries, then
//    trims within kReleaseTimeLimit;
//  - manual: TrimCache (PrismRT --cache-trim, prismrt.trim_cache()).
// Never once exit_guard::Exiting(), never from static destructors or
// DllMain, never after Release(); StopBackgroundTrims() joins the background
// task at explicit exit points. Background trims are bounded
// (kBackgroundScanBudget, kBackgroundTimeLimit) and stop early when a floor
// eviction of the same process waits. On a network file system
// (store.h OnNetworkFileSystem) only manual trims run.

#include "core/internal_export.h"

#include "policy.h"
#include "store.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace prism::cache {

inline constexpr auto kReleaseTimeLimit = std::chrono::seconds(2);
inline constexpr auto kBackgroundScanBudget = std::chrono::seconds(10);
inline constexpr auto kBackgroundTimeLimit = std::chrono::seconds(60);
inline constexpr uint64_t kPeriodicMinBytes = uint64_t(256) << 20;

enum class TrimTrigger { Start, Periodic, LastRenderer, Release, Manual, Floor };

// Seconds since the Unix epoch; injected by tests.
using Clock = std::function<int64_t()>;

struct PRISM_INTERNAL_API PolicyTrimRequest {
    std::filesystem::path cacheStore;
    std::filesystem::path shaderStore;   // empty or equal: one store
    PolicySettings settings;
    TrimTrigger trigger = TrimTrigger::Manual;
    Clock now;                            // empty: the system clock
    // Stop scanning or deleting after this long (zero: no limit); the next
    // trim finishes.
    std::chrono::milliseconds timeLimit{0};
    std::chrono::milliseconds scanBudget{0};
    // Floor eviction: remove at least this many bytes of unlocked files,
    // oldest first, whatever the budgets (0: a normal trim).
    uint64_t evictAtLeastBytes = 0;
    // Called before a file is removed (the texture system forgets it).
    std::function<void(std::filesystem::path const&)> evicting;
};

struct PRISM_INTERNAL_API TrimReport {
    std::array<uint64_t, kPoolCount> bytesBefore{}, bytesAfter{}, lockedBytes{};
    uint64_t filesRemoved = 0, bytesRemoved = 0;
    uint64_t expiredRemoved = 0, staleDriverRemoved = 0, gpuCopiesRemoved = 0;
    uint64_t deadManifests = 0, liveManifests = 0;
    bool skipped = false;       // could not take .trim.lock or the store lock
    bool ageExpiry = true;      // false: the absence guard was on
    bool timedOut = false;
};

// Runs one trim now on the calling thread.
PRISM_INTERNAL_API TrimReport RunTrim(PolicyTrimRequest const& request);

// ---- Triggers -------------------------------------------------------------

// The first scene load of the process has listed its entries: start the
// background start trim (once per process).
// Before the first use of a cache (cache.h Start) the request waits for it.
PRISM_INTERNAL_API void ScheduleStartTrim();
// Called by cache::Start(): starts the start trim a load asked for before
// the first use.
PRISM_INTERNAL_API void StartRequestedTrim();
// This process wrote `bytes` of new entries into `pool`; trims in the
// background once enough accumulated.
PRISM_INTERNAL_API void NoteWritten(Pool pool, uint64_t bytes);
// The last renderer context of the process was destroyed.
PRISM_INTERNAL_API void LastRendererClosed();
// The body of prism::ReleaseCache().
PRISM_INTERNAL_API void Release();
// Stops and joins background trims (explicit exit points before Release).
PRISM_INTERNAL_API void StopBackgroundTrims();
// Removes at least `bytes` of unlocked files from the stores of `path`'s
// cache for the free-space floor (disk_guard.h); returns the bytes removed.
// `exhausted` (optional) tells whether every unlocked file was tried, so that
// nothing more can be removed now; false when the eviction was cut short (a
// time limit, another trimmer holding the store) or did not run (a network
// file system: store.h OnNetworkFileSystem).
PRISM_INTERNAL_API uint64_t EvictForSpace(std::filesystem::path const& path, uint64_t bytes,
                                          bool* exhausted = nullptr);

// The process's resolved policy (Runtime's first renderer's Limits and the
// cache root's volume).
PRISM_INTERNAL_API PolicySettings CurrentPolicy();

// Called before a trigger's trim removes a file (the texture system forgets
// it). Returns an id for RemoveEvictionListener. Thread-safe.
PRISM_INTERNAL_API uint64_t AddEvictionListener(std::function<void(std::filesystem::path const&)> listener);
PRISM_INTERNAL_API void RemoveEvictionListener(uint64_t id);

namespace testing {
// Replaces the clock of every trim (empty: the system clock).
PRISM_INTERNAL_API void SetClock(Clock clock);

// What a trim asks of the stores (store.h), replaceable by tests. A lock is
// held while the returned token lives; null: not taken. Empty members use
// store.h.
struct StoreAccess {
    std::function<std::shared_ptr<void>(std::filesystem::path const& store)> tryTrimLock;
    std::function<std::shared_ptr<void>(std::filesystem::path const& store, std::chrono::milliseconds timeout)>
        exclusiveLock;
    std::function<std::vector<ManifestInfo>(std::filesystem::path const& store)> listManifests;
    std::function<bool(ManifestInfo const& manifest)> removeDeadManifest;
    std::function<std::vector<std::filesystem::path>(std::filesystem::path const& root)> legacyEntries;
    std::function<bool(std::filesystem::path const& root)> legacyLayoutInUse;
    std::function<void(ReleaseCallback const&)> releaseSessions;
};
PRISM_INTERNAL_API void SetStoreAccess(StoreAccess access);
}

} // namespace prism::cache
