// The free-space floor and the per-session write cap (src/cache/disk_guard.h):
// reservations, eviction per byte written, optional and required writes below
// the floor, the hard stop, hysteresis, the one-time warnings and the cap's
// treatment of scene and installation entries. Free space is injected; the
// removal of unlocked files is injected too, except in the end-to-end group,
// which goes through the real store layer (manifests) and trim engine.
#include "../scoped_cache_dir.h"

#include "cache/disk_guard.h"

#include "cache/policy.h"
#include "cache/store.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace prism::cache;

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

constexpr uint64_t kMiB = uint64_t(1) << 20;
constexpr uint64_t kGiB = uint64_t(1) << 30;
constexpr uint64_t kFloor = 10 * kGiB;
constexpr uint64_t kHard = 1 * kGiB;

std::atomic<uint64_t> gFree{0};
std::atomic<uint64_t> gEvictCalls{0};
std::atomic<uint64_t> gEvicted{0};
std::atomic<uint64_t> gEvictable{0};  // bytes of unlocked files left to remove

// A fresh guard with the free space `free`, `evictable` bytes removable and a
// session cap of `cap` bytes.
void Setup(uint64_t free, uint64_t evictable, uint64_t cap = 0)
{
    testing::ResetDiskGuard();
    gFree = free;
    gEvictCalls = 0;
    gEvicted = 0;
    gEvictable = evictable;
    PolicySettings policy;
    policy.minFreeBytes = kFloor;
    policy.hardMinFreeBytes = kHard;
    policy.sessionCapBytes = cap;
    testing::SetPolicy(policy);
    testing::SetFreeSpaceProvider([](std::filesystem::path const&) -> uint64_t { return gFree; });
    testing::SetEvictor([](std::filesystem::path const&, uint64_t wanted) -> uint64_t {
        ++gEvictCalls;
        const uint64_t freed = std::min<uint64_t>(wanted, gEvictable);
        gEvictable -= freed;
        gEvicted += freed;
        gFree += freed;
        return freed;
    });
}

class CaptureStderr {
public:
    CaptureStderr() : m_old(std::cerr.rdbuf(m_buffer.rdbuf())) {}
    ~CaptureStderr() { std::cerr.rdbuf(m_old); }
    size_t count(std::string const& text) const
    {
        size_t n = 0;
        const std::string all = m_buffer.str();
        for (size_t at = all.find(text); at != std::string::npos; at = all.find(text, at + 1)) ++n;
        return n;
    }

private:
    std::ostringstream m_buffer;
    std::streambuf* m_old;
};

// A store below the test's cache folder, opened with OpenSession so that the
// store layer knows it (main).
std::filesystem::path kStore;
std::filesystem::path Scene(std::string const& name) { return kStore / name; }
std::filesystem::path Installation(std::string const& name) { return kStore / name; }

} // namespace

// A file of `bytes` whose last write was `hoursAgo` hours ago.
void WriteFile(std::filesystem::path const& path, uint64_t bytes, int hoursAgo)
{
    std::filesystem::create_directories(path.parent_path());
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        const std::string block(64 * 1024, 'x');
        for (uint64_t written = 0; written < bytes; written += block.size())
            out.write(block.data(), std::streamsize(std::min<uint64_t>(block.size(), bytes - written)));
    }
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::hours(hoursAgo));
}

bool Lists(std::vector<std::string> const& lines, std::string const& entry)
{
    return std::find(lines.begin(), lines.end(), entry) != lines.end();
}

ManifestInfo OwnManifest(std::filesystem::path const& store)
{
    for (auto const& manifest : ListManifests(store))
        if (manifest.own) return manifest;
    return {};
}

int main()
{
    ScopedCacheDir cacheDir("cache-disk-guard");
    kStore = cacheDir.path() / "guard-test-root" / kStoreFolder;
    std::filesystem::create_directories(kStore);
    check(OpenSession(kStore), "the test's store opens a session");
    // Plenty of free space: every write is persistent and nothing is removed.
    {
        Setup(100 * kGiB, 100 * kGiB);
        auto a = BeginWrite(Scene("a.tx.exr"), 50 * kMiB, WriteClass::Required);
        auto b = BeginWrite(Scene("b.gpu"), 50 * kMiB, WriteClass::Optional);
        check(a.verdict() == WriteVerdict::Persistent && b.verdict() == WriteVerdict::Persistent, "plenty: persistent");
        check(gEvictCalls == 0, "plenty: nothing evicted");
    }
    // A path outside a store (the temporary root of a run without caches).
    {
        Setup(1 * kMiB, 0);
        auto t = BeginWrite(std::filesystem::path("elsewhere") / "a.tx.exr", 50 * kMiB, WriteClass::Required);
        check(t.verdict() == WriteVerdict::Persistent && gEvictCalls == 0, "outside a store: persistent, no floor");
    }
    // Parallel writers reserve against the same free space: together they
    // never cross the floor. 10 MiB of headroom, 4 MiB writes, nothing to evict.
    {
        CaptureStderr quiet;
        Setup(kFloor + 10 * kMiB, 0);
        std::mutex held;
        std::vector<WriteTicket> tickets;
        std::vector<std::thread> threads;
        std::atomic<int> granted{0};
        for (int i = 0; i < 8; ++i)
            threads.emplace_back([&, i] {
                auto ticket = BeginWrite(Scene("p" + std::to_string(i) + ".gpu"), 4 * kMiB, WriteClass::Optional);
                if (ticket.write()) {
                    ++granted;
                    std::lock_guard lock(held);
                    tickets.push_back(std::move(ticket));
                }
            });
        for (auto& thread : threads) thread.join();
        check(granted == 2, "parallel writers: only what fits above the floor is granted (" +
                                std::to_string(granted.load()) + ")");
        tickets.clear();
        auto again = BeginWrite(Scene("again.gpu"), 4 * kMiB, WriteClass::Optional);
        // The stopped state needs recovery by the hysteresis first.
        check(again.verdict() == WriteVerdict::Skip, "released reservations do not resume a stopped optional class");
    }
    // Evict X per X written, with the reservations of writers in flight.
    {
        Setup(kFloor, 100 * kGiB);
        auto a = BeginWrite(Scene("a.tx.exr"), 5 * kMiB, WriteClass::Required);
        auto b = BeginWrite(Scene("b.tx.exr"), 3 * kMiB, WriteClass::Required);
        check(a.verdict() == WriteVerdict::Persistent && b.verdict() == WriteVerdict::Persistent,
              "evict-to-write: persistent");
        check(gEvicted == 8 * kMiB, "evict-to-write: bytes removed equal bytes to write (" +
                                        std::to_string(gEvicted.load()) + ")");
        check(gEvictCalls == 2, "evict-to-write: one removal per write");
        // Written bytes move from the reservation to the reading: no double count.
        a.Written(5 * kMiB);
        gFree -= 5 * kMiB;  // the volume now has the file
        auto c = BeginWrite(Scene("c.tx.exr"), 2 * kMiB, WriteClass::Required);
        check(c.verdict() == WriteVerdict::Persistent && gEvicted == 10 * kMiB,
              "evict-to-write: a written ticket counts once");
    }
    // Nothing left to remove: optional skipped, required continue, one warning.
    {
        CaptureStderr output;
        Setup(kFloor - 1 * kMiB, 0);
        auto optional = BeginWrite(Scene("x.gpu"), 4 * kMiB, WriteClass::Optional);
        auto required = BeginWrite(Scene("x.tx.exr"), 4 * kMiB, WriteClass::Required);
        auto optional2 = BeginWrite(Installation("vulkan/x.spv"), 4 * kMiB, WriteClass::Optional);
        check(optional.verdict() == WriteVerdict::Skip, "floor: optional skipped");
        check(required.verdict() == WriteVerdict::Persistent, "floor: required continues above the hard limit");
        check(optional2.verdict() == WriteVerdict::Skip, "floor: every optional class is stopped");
        check(output.count("free disk space") == 1, "floor: one warning");
    }
    // Hard stop: required writes fail below the hard limit.
    {
        CaptureStderr quiet;
        Setup(kHard - 100 * kMiB, 0);
        auto required = BeginWrite(Scene("y.tx.exr"), 4 * kMiB, WriteClass::Required);
        check(required.verdict() == WriteVerdict::Fail, "hard stop: required fails below the hard limit");
        check(!required.write(), "hard stop: a failed ticket does not write");
    }
    // Hysteresis: optional writes resume only once free space recovered.
    {
        CaptureStderr quiet;
        Setup(kFloor, 0);
        check(BeginWrite(Scene("h.gpu"), 4 * kMiB, WriteClass::Optional).verdict() == WriteVerdict::Skip,
              "hysteresis: stopped at the floor");
        gFree = kFloor + 500 * kMiB;
        check(BeginWrite(Scene("h.gpu"), 4 * kMiB, WriteClass::Optional).verdict() == WriteVerdict::Skip,
              "hysteresis: still stopped just above the floor");
        gFree = kFloor + kFloorHysteresis + 10 * kMiB;
        check(BeginWrite(Scene("h.gpu"), 4 * kMiB, WriteClass::Optional).verdict() == WriteVerdict::Persistent,
              "hysteresis: resumed after the recovery");
    }
    // Session cap: scene writes count, hits do not, installation writes do not.
    {
        CaptureStderr output;
        Setup(100 * kGiB, 0, 10 * kMiB);
        // Tickets that are never written (hits, skipped files) count nothing.
        { auto unused = BeginWrite(Scene("u.tx.exr"), 100 * kMiB, WriteClass::Required); }
        {
            auto spv = BeginWrite(Installation("vulkan/a.spv"), 50 * kMiB, WriteClass::Optional);
            spv.Written(50 * kMiB);
        }
        auto a = BeginWrite(Scene("a.tx.exr"), 6 * kMiB, WriteClass::Required);
        check(a.verdict() == WriteVerdict::Persistent, "cap: below it, persistent");
        a.Written(6 * kMiB);
        auto b = BeginWrite(Scene("b.tx.exr"), 6 * kMiB, WriteClass::Required);
        check(b.verdict() == WriteVerdict::Persistent, "cap: the write that reaches it is persistent");
        b.Written(6 * kMiB);
        check(BeginWrite(Scene("c.gpu"), 1 * kMiB, WriteClass::Optional).verdict() == WriteVerdict::Skip,
              "cap: GPU copies are skipped first");
        check(BeginWrite(Scene("c.tx.exr"), 1 * kMiB, WriteClass::Required).verdict() == WriteVerdict::SessionScoped,
              "cap: scene entries are session-scoped");
        check(BeginWrite(Scene("materials/m.mtlx"), 1 * kMiB, WriteClass::Required).verdict() ==
                  WriteVerdict::SessionScoped,
              "cap: material sources are session-scoped");
        check(BeginWrite(Installation("vulkan/b.spv"), 1 * kMiB, WriteClass::Optional).verdict() == WriteVerdict::Skip,
              "cap: optional installation entries are skipped");
        check(BeginWrite(Installation("generated-mdl/m.mdl"), 1 * kMiB, WriteClass::Required).verdict() ==
                  WriteVerdict::Persistent,
              "cap: required installation entries are written");
        check(output.count("cache limit") == 1, "cap: one warning");
    }
    // The floor still applies once the cap is reached.
    {
        CaptureStderr quiet;
        Setup(kHard - 100 * kMiB, 0, 1 * kMiB);
        auto a = BeginWrite(Scene("a.tx.exr"), 2 * kMiB, WriteClass::Required);
        check(a.verdict() == WriteVerdict::Fail, "floor with cap: the hard stop still fails");
    }
    // Cap off: nothing is session-scoped however much is written.
    {
        Setup(100 * kGiB, 0, 0);
        auto a = BeginWrite(Scene("a.tx.exr"), 6 * kMiB, WriteClass::Required);
        a.Written(6 * kGiB);
        check(BeginWrite(Scene("b.tx.exr"), 1 * kMiB, WriteClass::Required).verdict() == WriteVerdict::Persistent,
              "cap off: persistent");
    }
    // End to end, through the store layer and the trim engine: below the floor
    // a write removes at least its own size of unlocked files, oldest first;
    // files this session lists stay. Free space stays injected.
    {
        Setup(kFloor + 512 * 1024, 0);
        testing::SetEvictor({});
        WriteFile(kStore / "locked.tx.exr", 1 * kMiB, 20);
        WriteFile(kStore / "old1.tx.exr", 1 * kMiB, 10);
        WriteFile(kStore / "old2.tx.exr", 1 * kMiB, 9);
        WriteFile(kStore / "old3.tx.exr", 1 * kMiB, 8);
        WriteFile(kStore / "old4.tx.exr", 1 * kMiB, 7);
        Use(kStore / "locked.tx.exr");
        auto ticket = BeginListedWrite(kStore / "new.tx.exr", 2 * kMiB, WriteClass::Required);
        check(ticket.verdict() == WriteVerdict::Persistent, "end to end: the write proceeds after eviction");
        check(std::filesystem::exists(kStore / "locked.tx.exr"), "end to end: a listed file stays below the floor");
        check(!std::filesystem::exists(kStore / "old1.tx.exr") && !std::filesystem::exists(kStore / "old2.tx.exr"),
              "end to end: the oldest unlocked files go");
        check(std::filesystem::exists(kStore / "old3.tx.exr") && std::filesystem::exists(kStore / "old4.tx.exr"),
              "end to end: only about the write's size is removed");
        check(Lists(OwnManifest(kStore).used, "new.tx.exr"), "end to end: the written file is listed before it exists");
    }
    // End to end, nothing unlocked left: an optional write is skipped and not
    // listed; files the session lists are never removed for it.
    {
        CaptureStderr quiet;
        Setup(kFloor + 512 * 1024, 0);
        testing::SetEvictor({});
        Use(std::vector<std::filesystem::path>{kStore / "old3.tx.exr", kStore / "old4.tx.exr"});
        auto ticket = BeginListedWrite(kStore / "skipped.gpu", 2 * kMiB, WriteClass::Optional);
        check(ticket.verdict() == WriteVerdict::Skip, "end to end: optional write skipped when nothing can go");
        check(std::filesystem::exists(kStore / "old3.tx.exr") && std::filesystem::exists(kStore / "old4.tx.exr") &&
                  std::filesystem::exists(kStore / "locked.tx.exr"),
              "end to end: listed files stay");
        check(!Lists(OwnManifest(kStore).used, "skipped.gpu"), "end to end: a skipped write is not listed");
    }
    // End to end, the session cap: past it, scene entries are listed
    // session-scoped (S) in the manifest and GPU copies are not written.
    {
        CaptureStderr quiet;
        Setup(100 * kGiB, 0, 1 * kMiB);
        auto first = BeginListedWrite(kStore / "c1.tx.exr", 2 * kMiB, WriteClass::Required);
        first.Written(2 * kMiB);
        auto second = BeginListedWrite(kStore / "c2.tx.exr", 2 * kMiB, WriteClass::Required);
        auto copy = BeginListedWrite(kStore / "c2.gpu", 2 * kMiB, WriteClass::Optional);
        const auto own = OwnManifest(kStore);
        check(second.verdict() == WriteVerdict::SessionScoped && Lists(own.sessionScoped, "c2.tx.exr"),
              "end to end: past the cap a scene entry is listed session-scoped");
        check(Lists(own.used, "c1.tx.exr") && !Lists(own.sessionScoped, "c1.tx.exr"),
              "end to end: before the cap an entry is listed normally");
        check(copy.verdict() == WriteVerdict::Skip && !Lists(own.used, "c2.gpu") && !Lists(own.sessionScoped, "c2.gpu"),
              "end to end: past the cap a GPU copy is neither written nor listed");
    }
    // At the floor with nothing to remove, many writes look for victims once,
    // not once each; a rise of the free space by the hysteresis, or a write
    // that would otherwise fail, looks again.
    {
        CaptureStderr quiet;
        Setup(kHard + 2 * kGiB, 0);
        bool persistent = true;
        for (int i = 0; i < 100; ++i)
            persistent = persistent && BeginWrite(Scene("n" + std::to_string(i) + ".tx.exr"), 1 * kMiB,
                                                  WriteClass::Required).verdict() == WriteVerdict::Persistent;
        check(persistent, "nothing evictable: required writes above the hard limit go on");
        check(gEvictCalls == 1, "nothing evictable: one search for victims for 100 writes (" +
                                    std::to_string(gEvictCalls.load()) + ")");
        gFree += kFloorHysteresis + 1 * kMiB;
        BeginWrite(Scene("m.tx.exr"), 1 * kMiB, WriteClass::Required);
        check(gEvictCalls == 2, "nothing evictable: more free space looks again");
        gFree = kHard + 1 * kMiB;
        const auto failing = BeginWrite(Scene("f.tx.exr"), 4 * kMiB, WriteClass::Required);
        check(gEvictCalls == 3 && failing.verdict() == WriteVerdict::Fail,
              "nothing evictable: a write that would fail looks again");
    }
    // A writer that needs no eviction is not held up by one that does.
    {
        CaptureStderr quiet;
        Setup(kFloor + 10 * kMiB, 0);
        std::atomic<bool> inside{false};
        testing::SetEvictor([&](std::filesystem::path const&, uint64_t) -> uint64_t {
            inside = true;
            std::this_thread::sleep_for(std::chrono::seconds(2));
            return 0;
        });
        std::thread slow([] { BeginWrite(Scene("big.tx.exr"), 100 * kMiB, WriteClass::Required); });
        while (!inside) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const auto start = std::chrono::steady_clock::now();
        const auto small = BeginWrite(Scene("small.tx.exr"), 1 * kMiB, WriteClass::Required);
        const auto waited = std::chrono::steady_clock::now() - start;
        check(small.verdict() == WriteVerdict::Persistent && waited < std::chrono::seconds(1),
              "a write with room to spare does not wait for another writer's eviction (" +
                  std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(waited).count()) + " ms)");
        slow.join();
    }
    ReleaseSessions();

    testing::SetFreeSpaceProvider({});
    testing::SetEvictor({});
    testing::SetPolicy(std::nullopt);
    testing::ResetDiskGuard();

    if (failures) return 1;
    std::cout << "cache disk guard: ok\n";
    return 0;
}
