#pragma once

// The usage index of a store (docs/cache_internals.md, "Usage index"): when
// each entry was last used, so that age expiry and least-recently-used
// eviction need neither access times (often off, or updated by indexers and
// virus scanners) nor modification times (the material sources' times are
// the publish stamps their digest records vouch for).
//
// Last use of an entry = max(modification time, index stamp); a modification
// time in the future counts as now. Fingerprint records are aged by their own
// modification time only. A missing or damaged index falls back to
// modification times.
//
// Only trims and releases write it, from the session manifests (store.h):
// entries of live manifests are stamped with the trim's time, a releasing
// session stamps its own entries just before it unlocks, and a dead
// manifest's entries are stamped with the manifest's modification time before
// it is deleted. Written to a temporary file and renamed, under the store's
// lock held exclusively. Text, UTF-8, LF; the path is the rest of the line:
//
//   prism-usage-index 1              header (cache_formats.h kUsageIndex)
//   run <Unix seconds>               the last trim here: when it is older
//                                    than kAbsenceDays, or in the future (the
//                                    clock moved back), the next trim does no
//                                    age expiry (budgets still apply)
//   absent <start> <end>             an absence: no trim ran between these
//                                    Unix seconds for longer than
//                                    kAbsenceDays. Time inside an absence does
//                                    not count toward an entry's age, so the
//                                    trims after it do not expire what was in
//                                    use just before it either
//   full-trim <Unix seconds>         the last full trim: start trims of other
//                                    processes within kStartTrimSpacing skip
//   driver <tag> <Unix seconds>      the last time a device used the driver
//   <Unix seconds> <relative path>   the last use of an entry

#include "core/internal_export.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace prism::cache {

struct ManifestInfo;

// PRISM_CACHE_FORMAT(cache.usage-index) begin
inline constexpr char kUsageIndexHeader[] = "prism-usage-index 1";
inline constexpr char kUsageRunKey[] = "run";
inline constexpr char kUsageFullTrimKey[] = "full-trim";
inline constexpr char kUsageDriverKey[] = "driver";
inline constexpr char kUsageAbsenceKey[] = "absent";
// PRISM_CACHE_FORMAT(cache.usage-index) end

// No age expiry after an absence this long (the machine or PrismRT unused).
inline constexpr int kAbsenceDays = 14;
// Absences kept in the index: the most recent ones, ended within a year.
inline constexpr size_t kMaxAbsences = 8;
inline constexpr int kAbsenceForgetDays = 365;
inline constexpr auto kStartTrimSpacing = std::chrono::seconds(60);

struct PRISM_INTERNAL_API UsageIndex {
    int64_t lastRunSeconds = 0;
    int64_t lastFullTrimSeconds = 0;
    std::map<std::string, int64_t> drivers;               // tag -> last seen
    std::unordered_map<std::string, int64_t> lastUse;     // relative path -> last use
    std::vector<std::pair<int64_t, int64_t>> absences;    // [start, end] Unix seconds, sorted

    // Records the absence since the last run when it is longer than
    // kAbsenceDays (nothing when there was no run or the clock moved back),
    // and forgets absences beyond kMaxAbsences or kAbsenceForgetDays.
    void NoteAbsence(int64_t now);
    // The seconds from `from` to `to` that lie outside every absence: an
    // entry's age for expiry.
    int64_t ActiveSeconds(int64_t from, int64_t to) const;

    // Stamps every entry and driver tag of `manifest` with `seconds` (newer
    // stamps win).
    void Fold(ManifestInfo const& manifest, int64_t seconds);
    // Drops the entries `present(relative path)` reports gone (the trim,
    // after its scan).
    template <class Contains> void Prune(Contains const& present)
    {
        for (auto it = lastUse.begin(); it != lastUse.end();)
            it = present(it->first) ? std::next(it) : lastUse.erase(it);
    }
};

// Reads `store`/usage.idx; false (and an empty index) when missing or damaged.
PRISM_INTERNAL_API bool ReadUsageIndex(std::filesystem::path const& store, UsageIndex* index);
// Writes it (temporary file + rename). The caller holds the store's lock
// exclusively.
PRISM_INTERNAL_API bool WriteUsageIndex(std::filesystem::path const& store, UsageIndex const& index);

} // namespace prism::cache
