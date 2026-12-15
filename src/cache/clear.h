#pragma once

// Clearing the persistent caches by kind (docs/cache_internals.md): the public prism::ClearCache and the command line's
// --clear-cache.

#include "cache.h"

#include "store.h"

#include <functional>
#include <vector>

namespace prism::cache {

// What a clear removed, and what it left because a running process uses it.
struct PRISM_INTERNAL_API ClearOutcome {
    uint64_t filesRemoved = 0;
    uint64_t bytesRemoved = 0;
    uint64_t skippedInUse = 0;     // files this process itself still uses
    uint64_t skippedLocked = 0;    // files other running processes use
    std::vector<uint64_t> lockingProcesses;  // their process ids, each once
    uint64_t skippedLegacy = 0;    // files of an older layout a running older build still uses
};

// Removes the files of `kind` that no live session lists from the stores of
// `root` (empty: PersistentRoot()) and its shader root, plus the older flat
// layout once no older build uses it. Never refuses: the files running
// processes use are skipped and reported. Deletes like a trim (store.h): in
// short batches under the store's lock, so a file a session lists meanwhile
// stays; a store with a live manifest it cannot read keeps every entry.
PRISM_INTERNAL_API ClearOutcome ClearUnlocked(Kind kind, std::filesystem::path root = {});

namespace testing {
// Replaces the manifest source of ClearUnlocked (empty: ListManifests).
PRISM_INTERNAL_API void SetClearManifests(
    std::function<std::vector<ManifestInfo>(std::filesystem::path const& store)> source);
// Called once per store after ClearUnlocked has walked it and before it
// deletes anything (empty: nothing).
PRISM_INTERNAL_API void SetClearBeforeDeleting(std::function<void(std::filesystem::path const& store)> hook);
} // namespace testing

} // namespace prism::cache
