// The caches start on first use (src/cache/cache.h, "First use"). Before it,
// constructing a renderer, a scene and a session, noting a driver tag and the
// trim triggers touch no cache folder. Then many threads (plain threads and
// TBB tasks, as texture preparation and material loads run) use the caches
// for the first time at once: the store gets exactly one manifest, which
// lists every entry once and the driver tag noted before, and the start trim
// asked for before the first use runs. (Exits before a first use: the
// Python test cache_lazy_init_test.py.)
//
//   prism_cache_first_use_test
#include "../scoped_cache_dir.h"

#include "cache/cache.h"
#include "cache/store.h"
#include "cache/trim_engine.h"

#include <prism/options.h>
#include <prism/renderer.h>
#include <prism/scene.h>
#include <prism/session.h>

#include <tbb/parallel_for.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <latch>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

// Every path below `root`, folders included.
std::vector<std::string> Listing(fs::path const& root)
{
    std::vector<std::string> paths;
    std::error_code ec;
    for (auto const& item : fs::recursive_directory_iterator(root, ec))
        paths.push_back(fs::relative(item.path(), root).generic_string());
    return paths;
}

std::string Joined(std::vector<std::string> const& items)
{
    std::string text;
    for (auto const& item : items) text += "\n  " + item;
    return text;
}

constexpr int kThreads = 8;
constexpr int kTasks = 64;
constexpr int kEntriesPerWorker = 16;

std::string EntryName(std::string const& worker, int index)
{
    return "first-use-" + worker + "-" + std::to_string(index) + ".tx.exr";
}

} // namespace

int main()
{
    ScopedCacheDir cache("cache_first_use_test");
    const fs::path root = cache.path();

    // ---- Before the first use -----------------------------------------
    {
        prism::RendererOptions options = prism::RendererOptions::FromEnvironment();
        options.devices.disableVulkan = true;
        prism::Renderer renderer(options);
        (void)renderer.devices();
        prism::Scene scene = renderer.createScene();
        prism::Session session = renderer.createSession(scene);
    }
    const fs::path store = prism::cache::Root();
    check(store == prism::cache::StoreOf(root), "the runtime's store is below the test's cache folder");
    prism::cache::NoteDriverTag(prism::cache::ShaderRoot(), "first-use-driver");
    prism::cache::ScheduleStartTrim();
    prism::cache::LastRendererClosed();
    prism::cache::NoteWritten(prism::cache::Pool::Scene, uint64_t(1) << 40);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    prism::cache::StopBackgroundTrims();
    check(!prism::cache::Started(), "nothing above is a first use");
    const auto before = Listing(root);
    check(before.empty(), "nothing touched the cache folder before the first use:" + Joined(before));

    // A store from an earlier run: the start trim has something to trim and
    // ends by writing the usage index. (With no store yet, a trim that runs
    // before the first use has made it finds nothing and writes nothing; the
    // race between the two decides, and differs between platforms.)
    {
        std::error_code created;
        fs::create_directories(store, created);
        check(!created, "the test makes the store folder: " + created.message());
    }

    // ---- Concurrent first use -------------------------------------------
    std::latch go(kThreads + 1);
    std::atomic<int> temporaryOutside{0};
    auto work = [&](std::string const& worker) {
        for (int i = 0; i < kEntriesPerWorker; ++i) {
            prism::cache::Use(store / EntryName(worker, i));
            if (i == 0 && prism::cache::StoreContaining(prism::cache::TemporaryPath(store / "t.bin")) != store)
                ++temporaryOutside;
        }
    };
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
        threads.emplace_back([&, t] {
            go.arrive_and_wait();
            work("thread" + std::to_string(t));
        });
    std::thread tasks([&] {
        go.arrive_and_wait();
        tbb::parallel_for(0, kTasks, [&](int task) { work("task" + std::to_string(task)); });
    });
    for (auto& thread : threads) thread.join();
    tasks.join();

    check(prism::cache::Started(), "the first use started the caches");
    check(temporaryOutside == 0, "temporary names lie in the store");
    std::vector<fs::path> manifests;
    std::error_code ec;
    for (auto const& item : fs::directory_iterator(store / prism::cache::kSessionsFolder, ec)) manifests.push_back(item.path());
    check(manifests.size() == 1, "one manifest for all first uses, not " + std::to_string(manifests.size()));
    const auto listed = prism::cache::ListManifests(store);
    check(listed.size() == 1 && listed[0].own && listed[0].live, "the manifest is this process's and live");
    if (manifests.size() == 1) {
        std::map<std::string, int> lines;
        std::ifstream in(manifests[0], std::ios::binary);
        for (std::string line; std::getline(in, line);) ++lines[line];
        auto expect = [&](std::string const& worker) {
            for (int i = 0; i < kEntriesPerWorker; ++i) {
                const std::string line = std::string("U ") + EntryName(worker, i);
                check(lines[line] == 1, "listed once: " + line + " (" + std::to_string(lines[line]) + ")");
            }
        };
        for (int t = 0; t < kThreads; ++t) expect("thread" + std::to_string(t));
        for (int task = 0; task < kTasks; ++task) expect("task" + std::to_string(task));
        // Concurrent first writes may each carry it (as a line another
        // thread is writing is written again).
        check(lines["D first-use-driver"] >= 1, "the driver tag noted before the first use is listed");
    }
    // The start trim asked for before the first use runs now; a trim ends by
    // writing the usage index.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!fs::exists(store / prism::cache::kUsageIndexFile) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    check(fs::exists(store / prism::cache::kUsageIndexFile), "the start trim asked for before the first use ran");
    prism::cache::StopBackgroundTrims();

    // ---- After the first use: the release stamps and trims as before -----
    prism::ReleaseCache();
    check(fs::exists(store / prism::cache::kUsageIndexFile), "the usage index stays after the release");
    std::size_t left = 0;
    for (auto const& item : fs::directory_iterator(store / prism::cache::kSessionsFolder, ec)) {
        (void)item;
        ++left;
    }
    check(left == 0, "the release ended the session");

    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "cache first use: ok\n";
    return 0;
}
