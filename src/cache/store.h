#pragma once

// Cache stores, their locks and the sessions that use them
// (docs/cache_internals.md, "Locks and sessions").
//
// A store is the versioned folder below a cache root that holds the entries
// and the housekeeping of one independent cache: Root() and ShaderRoot()
// (cache.h) return stores. With the default layout the cache root's store
// (<cache root>/v2) and the shader root's (<shader root>/v2, beside the cache
// root) are two stores; with an explicit cache directory both are
// <directory>/v2. Each store has its own lock, sessions and usage index; a
// trim covers a cache store and its shader store together (trim_engine.h).
//
// On-disk layout of a store (format versions: cache_formats.h kCacheLayout,
// kSessionManifest):
//
//   <root>/v2/                       the store (kStoreFolder)
//     .lock                          root lock: shared while a session lists
//                                    entries, exclusive while a trim deletes
//     .trim.lock                     try-lock: at most one trimmer per store
//     .sessions/<id>.manifest        one per process per store (id: 16 random
//                                    hex digits, not the process id)
//     usage.idx                      last use per entry (usage_index.h)
//     <entries>                      pools: policy.h
//
// Locks. Lock files are opened non-inheritable (Windows: no handle
// inheritance; POSIX: O_CLOEXEC) and locked whole:
//  - Windows: LockFileEx on one byte at offset kLockByte (far past the end
//    of the file); shared or exclusive; LOCKFILE_FAIL_IMMEDIATELY for tries.
//    Byte-range locks are mandatory on Windows, so a lock on the data would
//    stop other processes from reading a manifest.
//  - POSIX: flock (LOCK_SH, LOCK_EX, LOCK_NB). Not fcntl locks, which drop
//    when any descriptor of the file in the process closes.
// The operating system releases every lock when the process exits, crashes
// or is killed; nothing depends on process ids. A trim holds .lock
// exclusively for at most kExclusiveBatch at a time and then leaves it free
// for kBatchYield, several times a waiting session's longest pause between
// tries, so sessions that list entries never wait for a whole trim. Every
// wait is bounded: a trim gives up and skips; a load that finds the lock held
// for kListLockTimeout (a holder that is suspended) warns once and lists
// without it, then waits only briefly until it gets the lock again. No thread
// waits for a file lock while it holds a mutex of the store layer.
//
// Session manifest. On first use of a store a process creates
// .sessions/<id>.manifest while holding .lock exclusively, then locks the
// manifest exclusively and keeps it open until ReleaseSessions() or the
// process ends. A manifest whose lock can be taken belongs to a dead
// session; it is folded into the usage index and deleted only under .lock.
// A child after fork (getpid() changed) opens its own manifest. Text, UTF-8,
// LF; paths relative to the store with '/' separators; the path is the rest
// of the line:
//
//   prism-cache-manifest 1           header (kSessionManifest)
//   pid <process id>                 for --cache-info only, never for liveness
//   started <Unix seconds>
//   U <relative path>                the session uses this entry
//   S <relative path>                the session wrote this entry for itself
//                                    only (session cap): removed when the
//                                    session ends unless a live manifest
//                                    lists it with U
//   D <driver tag>                   a device of the session uses pipeline
//                                    caches of this driver (policy.h)
//
// Lines are appended and flushed before the entry is opened (write-ahead),
// under .lock in shared mode, batched per load stage; each entry once per
// manifest. A trim never deletes an entry a live manifest lists, so files the
// texture system closes and opens again stay. Temporary files carry the
// session id: <name>.<id>.<n>.tmp.

#include "core/internal_export.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace prism::cache {

// PRISM_CACHE_FORMAT(cache.layout) begin
inline constexpr char kStoreFolder[] = "v2";
inline constexpr char kLockFile[] = ".lock";
inline constexpr char kTrimLockFile[] = ".trim.lock";
inline constexpr char kSessionsFolder[] = ".sessions";
inline constexpr char kManifestExtension[] = ".manifest";
inline constexpr char kUsageIndexFile[] = "usage.idx";
inline constexpr uint64_t kLockByte = uint64_t(1) << 62;
// PRISM_CACHE_FORMAT(cache.layout) end

// PRISM_CACHE_FORMAT(cache.session-manifest) begin
inline constexpr char kManifestHeader[] = "prism-cache-manifest 1";
inline constexpr char kManifestUse = 'U';
inline constexpr char kManifestSessionScoped = 'S';
inline constexpr char kManifestDriverTag = 'D';
// PRISM_CACHE_FORMAT(cache.session-manifest) end

inline constexpr auto kListLockTimeout = std::chrono::seconds(5);
// Longest pause between two tries for a lock.
inline constexpr auto kLockPollPause = std::chrono::milliseconds(10);
// How long a trim or a clear holds a store's lock exclusively at a time, and
// how long it then leaves it free (several poll pauses, so that every waiting
// session gets its turn even with a coarse sleep timer).
inline constexpr auto kExclusiveBatch = std::chrono::milliseconds(100);
inline constexpr auto kBatchYield = std::chrono::milliseconds(50);

// The store below a cache root: root / kStoreFolder.
PRISM_INTERNAL_API std::filesystem::path StoreOf(std::filesystem::path const& root);
// The store that contains `path`, empty when it lies in none (the temporary
// root of a run with the caches off, a session folder).
PRISM_INTERNAL_API std::filesystem::path StoreContaining(std::filesystem::path const& path);

// A held lock on a store's .lock or .trim.lock file; released on destruction.
class PRISM_INTERNAL_API StoreLock {
public:
    enum class Mode { Shared, Exclusive };
    // Waits at most `timeout` (zero: one try). owns() tells whether it got it.
    static StoreLock Root(std::filesystem::path const& store, Mode mode, std::chrono::milliseconds timeout);
    // A non-blocking exclusive try on .trim.lock.
    static StoreLock TryTrim(std::filesystem::path const& store);

    StoreLock();
    StoreLock(StoreLock&&) noexcept;
    StoreLock& operator=(StoreLock&&) noexcept;
    ~StoreLock();
    bool owns() const noexcept;
    void release();

private:
    struct Handle;
    std::unique_ptr<Handle> m_handle;
};

enum class Scope {
    Persistent,  // a normal cache entry (U)
    Session,     // written for this session only (S; disk_guard.h's session cap)
};

// Lists cache files in this process's manifest of their store before they are
// opened or written, under the store's lock in shared mode (one acquisition
// per call). Paths outside a store are ignored. Each entry is written once per
// manifest. Thread-safe.
PRISM_INTERNAL_API void Use(std::filesystem::path const& path, Scope scope = Scope::Persistent);
PRISM_INTERNAL_API void Use(std::span<std::filesystem::path const> paths, Scope scope = Scope::Persistent);
// Records that a device of this process uses pipeline caches with
// `driverTag` (policy.h PipelineCacheTag) in `store`. Written to the
// manifest with the first entry the process lists in `store`: noting a tag
// opens no session (cache.h, "First use").
PRISM_INTERNAL_API void NoteDriverTag(std::filesystem::path const& store, std::string const& driverTag);
// Opens this process's manifest of `store` now (Use() opens it on first use)
// and makes `store` one StoreContaining() knows besides the runtime's two.
// False when the manifest cannot be made (a read-only folder).
PRISM_INTERNAL_API bool OpenSession(std::filesystem::path const& store);

// This process's session id (the manifest's name), stable until
// ReleaseSessions(); used in temporary file names.
PRISM_INTERNAL_API std::string const& SessionId();
// A temporary name beside `destination` that carries the session id.
PRISM_INTERNAL_API std::filesystem::path TemporaryPath(std::filesystem::path const& destination);
// The session id in a temporary file name; empty when it carries none.
PRISM_INTERNAL_API std::string TemporarySession(std::string const& filename);

// A manifest of a store as a trim or --cache-info reads it.
struct PRISM_INTERNAL_API ManifestInfo {
    std::filesystem::path file;
    std::string id;
    uint64_t processId = 0;
    int64_t startedSeconds = 0;
    bool live = false;                       // its lock is held
    // False for a live manifest that cannot be read or has a header this
    // build does not know: it may list anything, so its store keeps every
    // entry.
    bool readable = true;
    bool own = false;                        // this process's
    std::vector<std::string> used;           // U lines, relative paths
    std::vector<std::string> sessionScoped;  // S lines
    std::vector<std::string> driverTags;     // D lines
};

// The manifests of `store`, each tested for liveness with a non-blocking lock
// attempt; `contents` false reads only the header lines.
PRISM_INTERNAL_API std::vector<ManifestInfo> ListManifests(std::filesystem::path const& store, bool contents = true);
// Reads a store's manifests again and again while its lock is held
// exclusively (the batches of a trim or a clear): each Refresh() lists the
// manifests again, tests the lock of those not yet seen live, and reads only
// what live ones appended since the last call (everything the first time).
// Manifests are append-only and their ids are never reused. This process's
// own manifest is never opened: it comes from memory.
class PRISM_INTERNAL_API ManifestFollower {
public:
    explicit ManifestFollower(std::filesystem::path store);
    ~ManifestFollower();
    ManifestFollower(ManifestFollower const&) = delete;
    ManifestFollower& operator=(ManifestFollower const&) = delete;
    // Adds the U and S entries of live manifests to `entries`. A manifest
    // once seen live keeps protecting its entries. False when a live
    // manifest cannot be read or has an unknown header: nothing may go.
    bool Refresh(std::unordered_set<std::string>* entries);

private:
    struct State;
    std::unique_ptr<State> m_state;
};

// Deletes the manifest of a dead session (its lock taken first). The caller
// holds the store's lock exclusively. False when it is live.
PRISM_INTERNAL_API bool RemoveDeadManifest(ManifestInfo const& manifest);

// Ends this process's sessions in every store: `beforeUnlock` runs for each
// own manifest while it is still locked (usage stamping), then the manifests
// are deleted and their locks released. When `beforeUnlock` returns false
// (the stamps could not be written) the manifest stays on disk, unlocked and
// dated now, for the next trim to fold. Later cache use opens new ones.
// `beforeUnlock` runs without any mutex of the store layer held.
using ReleaseCallback = std::function<bool(std::filesystem::path const& store, ManifestInfo const& own)>;
PRISM_INTERNAL_API void ReleaseSessions(ReleaseCallback const& beforeUnlock = {});

// Whether `path` lies on a network file system (a share, a mapped network
// drive). Locks there cannot be relied on (NFS emulates flock with
// per-process locks), so nothing is deleted there automatically. Cached.
PRISM_INTERNAL_API bool OnNetworkFileSystem(std::filesystem::path const& path);

// ---- Older layout ---------------------------------------------------------

// The files of the flat layout older builds wrote directly below `root`
// (<hex key>.tx.exr, <hex key>.pin.<pid>.<n>, .sessions/<pid>[.used],
// materials/, fingerprints/, gpu-*, generated-mdl/, vulkan/, metal/,
// report/; never unknown folders and never kStoreFolder). Only below the
// platform's default cache and shader folders, which PrismRT names and owns:
// a folder the user chose (a cache directory setting) may hold folders and
// files of these names that PrismRT did not write, so it has none. Symbolic
// links and junctions are neither listed nor followed.
PRISM_INTERNAL_API std::vector<std::filesystem::path> LegacyEntries(std::filesystem::path const& root);
// Whether the older layout may be removed from `root` (above).
PRISM_INTERNAL_API bool LegacyRootOwned(std::filesystem::path const& root);
// Whether a folder the user chose looks like it holds an older cache (a
// hint names it; nothing there is removed).
PRISM_INTERNAL_API bool LegacyLayoutLeftOver(std::filesystem::path const& root);
// The folders of the older layout below an owned `root` that hold no file,
// deepest first.
PRISM_INTERNAL_API std::vector<std::filesystem::path> LegacyEmptyFolders(std::filesystem::path const& root);
// Whether a live process of an older build still uses the flat layout of
// `root` (a live legacy pin or .sessions/<pid>; process-id liveness,
// OwnerAlive). While it does, the flat layout stays.
PRISM_INTERNAL_API bool LegacyLayoutInUse(std::filesystem::path const& root);

namespace testing {
// Called at the start of every Use() with each path, before it is listed.
PRISM_INTERNAL_API void SetUseHook(std::function<void(std::filesystem::path const&)> hook);
// Replaces the default roots LegacyRootOwned() accepts (empty: the
// platform's).
PRISM_INTERNAL_API void SetLegacyDefaultRoots(std::vector<std::filesystem::path> roots);
// Replaces OnNetworkFileSystem() (empty: the file system's answer).
PRISM_INTERNAL_API void SetNetworkFileSystem(std::function<bool(std::filesystem::path const&)> test);
} // namespace testing

} // namespace prism::cache
