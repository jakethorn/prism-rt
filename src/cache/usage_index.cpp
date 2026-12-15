#include "usage_index.h"

#include "store.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <string_view>
#include <system_error>
#include <vector>

namespace prism::cache {

namespace {

bool ParseSeconds(std::string_view text, int64_t* seconds)
{
    if (text.empty()) return false;
    const char* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, *seconds);
    return parsed.ec == std::errc() && parsed.ptr == end;
}

void Stamp(int64_t& slot, int64_t seconds)
{
    slot = std::max(slot, seconds);
}

// The whole file, read through a handle that lets others delete or replace
// it meanwhile (on Windows a plain stream would make the index's replacing
// rename fail). False when it cannot be opened.
bool ReadShared(std::filesystem::path const& path, std::string* text)
{
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    char buffer[64 * 1024];
    bool ok = true;
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) { ok = false; break; }
        if (read == 0) break;
        text->append(buffer, read);
    }
    CloseHandle(file);
    return ok;
#else
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    text->assign(std::istreambuf_iterator<char>(in), {});
    return !in.bad();
#endif
}

// Replaces `to` with `from`; retried for a moment, since a reader or a
// virus scanner may hold `to` without sharing deletion.
bool ReplaceIndexFile(std::filesystem::path const& from, std::filesystem::path const& to)
{
    for (int attempt = 0;; ++attempt) {
        std::error_code ec;
        std::filesystem::rename(from, to, ec);
        if (!ec) return true;
        if (attempt >= 20) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

} // namespace

void UsageIndex::NoteAbsence(int64_t now)
{
    constexpr int64_t kDay = 24 * 3600;
    if (lastRunSeconds > 0 && now - lastRunSeconds > int64_t(kAbsenceDays) * kDay) {
        const std::pair<int64_t, int64_t> gap{lastRunSeconds, now};
        if (std::find(absences.begin(), absences.end(), gap) == absences.end()) absences.push_back(gap);
    }
    std::sort(absences.begin(), absences.end());
    std::erase_if(absences, [&](auto const& gap) {
        return gap.second <= gap.first || now - gap.second > int64_t(kAbsenceForgetDays) * kDay;
    });
    if (absences.size() > kMaxAbsences) absences.erase(absences.begin(), absences.end() - kMaxAbsences);
}

int64_t UsageIndex::ActiveSeconds(int64_t from, int64_t to) const
{
    if (to <= from) return to - from;
    int64_t active = to - from;
    // Overlapping absences (two processes noting one gap differently) count once.
    int64_t coveredUntil = from;
    for (auto const& [start, end] : absences) {
        const int64_t a = std::max({start, from, coveredUntil}), b = std::min(end, to);
        if (b > a) active -= b - a;
        coveredUntil = std::max(coveredUntil, std::min(end, to));
    }
    return active;
}

void UsageIndex::Fold(ManifestInfo const& manifest, int64_t seconds)
{
    for (auto const& path : manifest.used) Stamp(lastUse[path], seconds);
    for (auto const& path : manifest.sessionScoped) Stamp(lastUse[path], seconds);
    for (auto const& tag : manifest.driverTags) Stamp(drivers[tag], seconds);
}

bool ReadUsageIndex(std::filesystem::path const& store, UsageIndex* index)
{
    UsageIndex result;
    std::string content;
    if (!ReadShared(store / kUsageIndexFile, &content)) {
        if (index) *index = UsageIndex{};
        return false;
    }
    std::istringstream in(std::move(content));
    std::string line;
    auto next = [&]() -> bool {
        if (!std::getline(in, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    if (!next() || line != kUsageIndexHeader) {
        if (index) *index = UsageIndex{};
        return false;
    }
    const std::string_view runKey = kUsageRunKey, fullTrimKey = kUsageFullTrimKey, driverKey = kUsageDriverKey,
                           absenceKey = kUsageAbsenceKey;
    while (next()) {
        if (line.empty()) continue;
        const std::string_view text = line;
        const size_t space = text.find(' ');
        if (space == std::string_view::npos) continue;
        const std::string_view first = text.substr(0, space);
        const std::string_view rest = text.substr(space + 1);
        int64_t seconds = 0;
        if (first == runKey) {
            if (ParseSeconds(rest, &seconds)) result.lastRunSeconds = seconds;
        } else if (first == fullTrimKey) {
            if (ParseSeconds(rest, &seconds)) result.lastFullTrimSeconds = seconds;
        } else if (first == absenceKey) {
            const size_t split = rest.find(' ');
            int64_t end = 0;
            if (split != std::string_view::npos && ParseSeconds(rest.substr(0, split), &seconds) &&
                ParseSeconds(rest.substr(split + 1), &end) && end > seconds)
                result.absences.emplace_back(seconds, end);
        } else if (first == driverKey) {
            const size_t split = rest.rfind(' ');
            if (split == std::string_view::npos || split == 0) continue;
            if (ParseSeconds(rest.substr(split + 1), &seconds))
                Stamp(result.drivers[std::string(rest.substr(0, split))], seconds);
        } else if (ParseSeconds(first, &seconds) && !rest.empty()) {
            Stamp(result.lastUse[std::string(rest)], seconds);
        }
        // Any other line is skipped: its entry falls back to its
        // modification time.
    }
    std::sort(result.absences.begin(), result.absences.end());
    if (index) *index = std::move(result);
    return true;
}

bool WriteUsageIndex(std::filesystem::path const& store, UsageIndex const& index)
{
    const auto destination = store / kUsageIndexFile;
    // One fixed temporary name: the caller holds the store's lock
    // exclusively, so no other writer can use it meanwhile. A session-named
    // temporary (TemporaryPath) would open a manifest, which needs that same
    // lock, and would undo a release that is trimming.
    const auto temporary = std::filesystem::path(destination.native() + std::filesystem::path(".tmp").native());
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << kUsageIndexHeader << '\n';
        out << kUsageRunKey << ' ' << index.lastRunSeconds << '\n';
        out << kUsageFullTrimKey << ' ' << index.lastFullTrimSeconds << '\n';
        for (auto const& [tag, seconds] : index.drivers) out << kUsageDriverKey << ' ' << tag << ' ' << seconds << '\n';
        for (auto const& [start, end] : index.absences) out << kUsageAbsenceKey << ' ' << start << ' ' << end << '\n';
        // Sorted, so that the same index writes the same file.
        std::vector<std::pair<std::string_view, int64_t>> entries(index.lastUse.begin(), index.lastUse.end());
        std::sort(entries.begin(), entries.end());
        for (auto const& [path, seconds] : entries) out << seconds << ' ' << path << '\n';
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
    }
    if (!ReplaceIndexFile(temporary, destination)) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    return true;
}

} // namespace prism::cache
