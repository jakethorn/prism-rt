#pragma once

// The free-space floor and the per-session write cap
// (docs/cache_internals.md, "Disk floor and session cap"): the only limits on
// a running session. Every persistent cache writer asks BeginWrite before it
// writes a file and follows the verdict.
//
// Floor (PolicySettings::minFreeBytes). Before writing X bytes a writer
// reserves X against free space: an in-process tally of bytes in flight,
// with the volume's free space read at most once per kFreeSpaceRefresh, so
// that parallel writers do not cross the floor together. If free - reserved
// - X < floor, at least X bytes of unlocked files are removed first
// (trim_engine.h EvictForSpace, oldest first, budgets ignored). If nothing
// unlocked is left: optional writes are skipped (Skip) and required ones
// continue, with one warning; below hardMinFreeBytes required writes fail
// (Fail). Optional writes resume once free space has recovered by
// kFloorHysteresis.
//
// Session cap (PolicySettings::sessionCapBytes, 0: off). Counts the bytes
// this process writes into the scene pool (cache hits and installation pool
// writes do not count). Once reached: GPU copies are skipped; other scene
// entries are written but listed session-scoped (store.h, S lines: removed
// when the session ends); optional installation entries are skipped (the
// caller keeps them in memory); one warning. The floor still applies.
//
// Classes of writes:
//   required   prepared textures (.tx.exr), generated MDL modules, published
//              material sources and converted documents (read from disk by the
//              MDL SDK and the texture system)
//   optional   GPU copies (.gpu), SPIR-V, pipeline caches (.vkpc), GPU
//              programs, structural keys, link units (each has an in-memory or
//              re-derive path)

#include "core/internal_export.h"

#include "policy.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace prism::cache {

inline constexpr auto kFreeSpaceRefresh = std::chrono::seconds(1);
inline constexpr uint64_t kFloorHysteresis = uint64_t(1) << 30;

enum class WriteClass { Required, Optional };

enum class WriteVerdict {
    Persistent,     // write and list it as usual (Use, Scope::Persistent)
    SessionScoped,  // write it and list it with Scope::Session
    Skip,           // do not write it (optional entries only)
    Fail,           // do not write it; the load reports an unwritable cache
};

// A reservation of free space for one write; released on destruction (the
// file then counts in the volume's free space itself).
class PRISM_INTERNAL_API WriteTicket {
public:
    WriteTicket() = default;
    WriteTicket(WriteVerdict verdict, uint64_t reserved, std::string volume = {}, bool countsToCap = false)
        : m_verdict(verdict), m_reserved(reserved), m_volume(std::move(volume)), m_countsToCap(countsToCap) {}
    WriteTicket(WriteTicket&& other) noexcept;
    WriteTicket& operator=(WriteTicket&& other) noexcept;
    WriteTicket(WriteTicket const&) = delete;
    WriteTicket& operator=(WriteTicket const&) = delete;
    ~WriteTicket();

    WriteVerdict verdict() const noexcept { return m_verdict; }
    bool write() const noexcept { return m_verdict == WriteVerdict::Persistent || m_verdict == WriteVerdict::SessionScoped; }
    // The file was written with `bytes` (counts towards the session cap when
    // it is in the scene pool).
    void Written(uint64_t bytes);

private:
    void release() noexcept;
    WriteVerdict m_verdict = WriteVerdict::Persistent;
    uint64_t m_reserved = 0;
    std::string m_volume;       // the store whose volume holds the reservation
    bool m_countsToCap = false; // a scene-pool write
};

// Asks to write about `bytes` to `destination` (a path inside a store; paths
// outside one, such as the temporary root, always get Persistent).
PRISM_INTERNAL_API WriteTicket BeginWrite(std::filesystem::path const& destination, uint64_t bytes, WriteClass cls);

// BeginWrite, and when the verdict allows the write, lists `destination` in
// this session's manifest (store.h Use) with the scope the verdict names.
PRISM_INTERNAL_API WriteTicket BeginListedWrite(std::filesystem::path const& destination, uint64_t bytes,
                                                WriteClass cls);

// Free bytes on the volume of `path`.
using FreeSpaceProvider = std::function<uint64_t(std::filesystem::path const&)>;

namespace testing {
// Replaces the free-space reading (empty: the file system's).
PRISM_INTERNAL_API void SetFreeSpaceProvider(FreeSpaceProvider provider);
// Forgets the session's written bytes, warnings and floor state.
PRISM_INTERNAL_API void ResetDiskGuard();
// Replaces the resolved policy (empty: CurrentPolicy()).
PRISM_INTERNAL_API void SetPolicy(std::optional<PolicySettings> policy);
// Replaces the removal of unlocked files for the floor (empty:
// EvictForSpace); returns the bytes it removed.
PRISM_INTERNAL_API void SetEvictor(std::function<uint64_t(std::filesystem::path const&, uint64_t)> evictor);
}

} // namespace prism::cache
