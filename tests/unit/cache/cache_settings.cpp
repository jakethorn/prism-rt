// The cache policy's settings in every front end (src/cache/policy.h
// kPolicySettings, docs/cache_internals.md): the environment variables and
// their invalid values, the defaults every front end shares, the names in the
// render settings table and in the documentation, and clearing and reporting
// with other processes' sessions (a manifest seam stands for them).
//
//   cache_settings_test REPOSITORY_ROOT
#include "../scoped_cache_dir.h"

#include "cache/cache.h"
#include "cache/clear.h"
#include "cache/policy.h"
#include "cache/store.h"
#include "renderer/render_setting_table.h"
#include "renderer/renderer_options.h"

#include "prism/defaults.h"
#include "prism/options.h"
#include "prism/types.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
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

void setEnv(const char* name, const char* value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    if (*value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

void clearEnvironment()
{
    for (auto const* setting : prism::cache::kPolicySettings) setEnv(setting->env, "");
}

std::string readFile(fs::path const& path)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void write(fs::path const& path, uint64_t bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << std::string(bytes, 'x');
}

constexpr uint64_t kKiB = 1024;
constexpr uint64_t kGiB = uint64_t(1) << 30;

// ---- Names ------------------------------------------------------------------

void TestNames(fs::path const& root)
{
    using namespace prism::cache;
    std::set<std::string> seen;
    for (auto const* setting : kPolicySettings) {
        for (const char* name : {setting->env, setting->cli, setting->hydra, setting->sdk, setting->python})
            check(name && *name && seen.insert(name).second, std::string(name ? name : "(null)") + ": named once");
        check(prism::settings::Find(setting->hydra) != nullptr, std::string(setting->hydra) + ": in the settings table");
    }
    const std::string internals = readFile(root / "docs" / "cache_internals.md");
    const std::string cli = readFile(root / "docs" / "site" / "cli.md");
    const std::string hydra = readFile(root / "docs" / "hydra_settings.md");
    const std::string sdk = readFile(root / "docs" / "sdk.md");
    const std::string python = readFile(root / "docs" / "python.md");
    check(!internals.empty() && !cli.empty() && !hydra.empty() && !sdk.empty() && !python.empty(),
          "the documentation is readable from " + root.string());
    for (auto const* setting : kPolicySettings) {
        for (const char* name : {setting->env, setting->cli, setting->hydra, setting->sdk, setting->python})
            check(internals.find(name) != std::string::npos, std::string(name) + ": in docs/cache_internals.md");
        check(cli.find(setting->cli) != std::string::npos, std::string(setting->cli) + ": in docs/site/cli.md");
        check(cli.find(setting->env) != std::string::npos, std::string(setting->env) + ": in docs/site/cli.md");
        check(hydra.find(setting->hydra) != std::string::npos, std::string(setting->hydra) + ": in docs/hydra_settings.md");
        check(sdk.find(setting->sdk) != std::string::npos, std::string(setting->sdk) + ": in docs/sdk.md");
        check(python.find(setting->python) != std::string::npos, std::string(setting->python) + ": in docs/python.md");
    }
    for (const char* flag : {"--cache-dir", "--cache-info", "--cache-trim", "--clear-cache"})
        check(cli.find(flag) != std::string::npos, std::string(flag) + ": in docs/site/cli.md");
}

// ---- Defaults and the environment --------------------------------------------

void TestDefaults()
{
    using namespace prism;
    clearEnvironment();
    const Limits none;
    check(none.diskCacheGiB == 0 && none.shaderCacheGiB == 0 && none.sessionCacheGiB == 0 &&
              none.cacheMinFreeGiB == 0 && none.cacheMaxAgeDays == -1 && none.shaderCacheMaxAgeDays == -1 &&
              none.cacheRecentUseHours == -1,
          "Limits starts at the defaults (0, and -1 for ages and grace)");
    const Limits env = RendererOptions::FromEnvironment().limits;
    check(env.diskCacheGiB == 0 && env.shaderCacheGiB == 0 && env.sessionCacheGiB == 0 && env.cacheMinFreeGiB == 0 &&
              env.cacheMaxAgeDays == -1 && env.shaderCacheMaxAgeDays == -1 && env.cacheRecentUseHours == -1,
          "an empty environment leaves the defaults");
    const auto policy = cache::ResolvePolicy(none, uint64_t(1000) * kGiB);
    check(policy.budgetBytes[0] == uint64_t(16) * kGiB && policy.budgetBytes[1] == uint64_t(8) * kGiB &&
              policy.maxAgeDays[0] == defaults::kCacheMaxAgeDays &&
              policy.maxAgeDays[1] == defaults::kShaderCacheMaxAgeDays &&
              policy.recentUseHours == defaults::kCacheRecentUseHours && policy.sessionCapBytes == 0 &&
              policy.minFreeBytes == uint64_t(10) * kGiB,
          "the defaults on a large volume");
}

void TestEnvironment()
{
    using namespace prism;
    using namespace prism::cache;
    clearEnvironment();
    setEnv(kSceneBudgetSetting.env, "3.5");
    setEnv(kInstallationBudgetSetting.env, "1.25");
    setEnv(kSessionCapSetting.env, "0.5");
    setEnv(kSceneMaxAgeSetting.env, "11");
    setEnv(kInstallationMaxAgeSetting.env, "0");
    setEnv(kRecentUseSetting.env, "6");
    setEnv(kMinFreeSetting.env, "7");
    Limits limits = RendererOptions::FromEnvironment().limits;
    check(limits.diskCacheGiB == 3.5 && limits.shaderCacheGiB == 1.25 && limits.sessionCacheGiB == 0.5 &&
              limits.cacheMaxAgeDays == 11 && limits.shaderCacheMaxAgeDays == 0 && limits.cacheRecentUseHours == 6 &&
              limits.cacheMinFreeGiB == 7,
          "every variable sets its Limits field");
    check(CachePolicyFromEnvironment().diskCacheGiB == 3.5 && CachePolicyFromEnvironment().cacheMaxAgeDays == 11,
          "the Hydra defaults read the same variables");
    // Invalid values take the default, the others stay.
    setEnv(kSceneBudgetSetting.env, "lots");
    setEnv(kInstallationBudgetSetting.env, "-1");
    setEnv(kSceneMaxAgeSetting.env, "1.5");
    setEnv(kInstallationMaxAgeSetting.env, "-2");
    setEnv(kRecentUseSetting.env, "");
    limits = RendererOptions::FromEnvironment().limits;
    check(limits.diskCacheGiB == 0 && limits.shaderCacheGiB == 0 && limits.cacheMaxAgeDays == -1 &&
              limits.shaderCacheMaxAgeDays == -1 && limits.cacheRecentUseHours == -1,
          "invalid values take the default");
    check(limits.sessionCacheGiB == 0.5 && limits.cacheMinFreeGiB == 7, "valid values beside them stay");
    clearEnvironment();
}

// ---- Clearing and reporting ----------------------------------------------------

prism::cache::ManifestInfo Manifest(std::string id, uint64_t pid, bool live, bool own, std::vector<std::string> used)
{
    prism::cache::ManifestInfo manifest;
    manifest.id = std::move(id);
    manifest.processId = pid;
    manifest.live = live;
    manifest.own = own;
    manifest.used = std::move(used);
    return manifest;
}

void TestClear(fs::path const& base)
{
    using namespace prism::cache;
    const auto root = base / "clear";
    const auto store = StoreOf(root);
    auto populate = [&] {
        write(store / "A.tx.exr", 4 * kKiB);
        write(store / "A.gpu", 4 * kKiB);
        write(store / "B.tx.exr", 4 * kKiB);
        write(store / "fingerprints" / "r1", 100);
        write(store / "materials" / "m.mtlx", 4 * kKiB);
        write(store / "materials" / "sub" / "p.png", 4 * kKiB);
        write(store / "generated-mdl" / "ab" / "k.bin", 4 * kKiB);
        write(store / "gpu-programs" / "p.prog", 4 * kKiB);
        write(store / "vulkan" / "x.spv", 4 * kKiB);
        write(store / "vulkan" / "x.vkpc", 4 * kKiB);
        write(store / "notes" / "unknown.txt", 10);
    };
    populate();
    // This process uses A.tx.exr, another one (4242) B.tx.exr and a SPIR-V
    // file; a dead session listed the material source.
    testing::SetClearManifests([&](fs::path const& s) {
        std::vector<ManifestInfo> manifests;
        if (s != store) return manifests;
        manifests.push_back(Manifest("own", 1, true, true, {"A.tx.exr"}));
        manifests.push_back(Manifest("other", 4242, true, false, {"B.tx.exr", "vulkan/x.spv"}));
        manifests.push_back(Manifest("dead", 77, false, false, {"materials/m.mtlx"}));
        return manifests;
    });

    auto outcome = ClearUnlocked(Kind::Textures, root);
    check(!fs::exists(store / "A.gpu") && !fs::exists(store / "fingerprints" / "r1"), "unlocked textures cleared");
    check(fs::exists(store / "A.tx.exr") && outcome.skippedInUse == 1, "a file this process uses stays, counted");
    check(fs::exists(store / "B.tx.exr") && outcome.skippedLocked == 1 &&
              outcome.lockingProcesses == std::vector<uint64_t>{4242},
          "a file another process uses stays, with its process id");
    check(fs::exists(store / "materials" / "m.mtlx") && fs::exists(store / "gpu-programs" / "p.prog"),
          "clearing textures leaves materials and shaders");

    outcome = ClearUnlocked(Kind::Materials, root);
    check(!fs::exists(store / "materials" / "m.mtlx") && !fs::exists(store / "generated-mdl" / "ab" / "k.bin"),
          "materials (a dead session's too) and generated MDL cleared");
    check(!fs::exists(store / "materials" / "sub"), "empty folders below an entry folder go");
    check(fs::exists(store / "materials") && fs::exists(store / "gpu-programs" / "p.prog"),
          "the entry folder and the shaders stay");

    outcome = ClearUnlocked(Kind::Shaders, root);
    check(!fs::exists(store / "gpu-programs" / "p.prog") && !fs::exists(store / "vulkan" / "x.vkpc"),
          "unlocked shaders cleared");
    check(fs::exists(store / "vulkan" / "x.spv") && outcome.skippedLocked == 1, "a locked shader file stays");
    check(fs::exists(store / "notes" / "unknown.txt"), "unknown folders are never removed");

    populate();
    outcome = ClearUnlocked(Kind::All, root);
    check(fs::exists(store / "A.tx.exr") && fs::exists(store / "B.tx.exr") && fs::exists(store / "vulkan" / "x.spv"),
          "all keeps the used files");
    check(!fs::exists(store / "A.gpu") && !fs::exists(store / "materials" / "m.mtlx"), "all clears the rest");
    check(outcome.skippedLocked == 2 && outcome.lockingProcesses == std::vector<uint64_t>{4242},
          "the skipped files and the process are reported once each");

    // The public entry point never refuses and reports the skipped files.
    populate();
    bool threw = false;
    try {
        (void)prism::ClearCache("everything", root);
    } catch (prism::Error const& error) {
        threw = error.code() == prism::ErrorCode::InvalidArgument;
    }
    check(threw, "ClearCache rejects an unknown kind");
    const auto cleared = prism::ClearCache("", root);
    check(!cleared.refused && cleared.filesRemoved > 0 && cleared.skippedLocked == 2 &&
              cleared.lockingProcesses == std::vector<uint64_t>{4242} && cleared.skippedInUse == 1,
          "ClearCache('') skips and reports");
    testing::SetClearManifests({});
}

void TestInfo(fs::path const& base)
{
    using namespace prism::cache;
    const auto root = base / "info";
    const auto store = StoreOf(root);
    write(store / "A.tx.exr", 4 * kKiB);
    write(store / "A.gpu", 2 * kKiB);
    write(store / "materials" / "m.mtlx", kKiB);
    write(store / "vulkan" / "x.spv", 3 * kKiB);
    write(store / ".sessions" / "x.manifest", 10);
    write(store / "notes" / "unknown.txt", 10);
    const prism::CacheInfo info = prism::GetCacheInfo(root);
    check(info.cacheRoot == root && info.shaderRoot == root, "an explicit directory is both roots");
    check(info.pools.size() == 2 && info.pools[0].name == "scene" && info.pools[1].name == "installation",
          "two pools");
    if (info.pools.size() == 2) {
        check(info.pools[0].files == 3 && info.pools[0].bytes == 7 * kKiB, "the scene pool counts its files");
        check(info.pools[1].files == 1 && info.pools[1].bytes == 3 * kKiB, "the installation pool counts its files");
        check(info.pools[0].budgetBytes == uint64_t(2) * kGiB, "the budget follows PRISM_DISK_CACHE_GB");
        check(info.pools[0].maxAgeDays == prism::defaults::kCacheMaxAgeDays &&
                  info.pools[1].maxAgeDays == prism::defaults::kShaderCacheMaxAgeDays,
              "the ages are the defaults");
        check(info.pools[0].oldestUseSeconds > 0 && info.pools[0].lockedBytes == 0, "oldest use and locked bytes");
    }
    check(info.freeBytes > 0 && info.minFreeBytes > 0, "free space and the floor");
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "usage: cache_settings_test REPOSITORY_ROOT\n";
        return 2;
    }
    // The runtime reads the environment at its first use (TestInfo).
    ScopedCacheDir scoped("cache-settings");
    clearEnvironment();
    setEnv(prism::cache::kSceneBudgetSetting.env, "2");
    TestNames(argv[1]);
    TestDefaults();
    TestEnvironment();
    setEnv(prism::cache::kSceneBudgetSetting.env, "2");
    TestClear(scoped.path());
    TestInfo(scoped.path());
    clearEnvironment();
    if (failures == 0) std::cout << "cache settings: ok\n";
    return failures == 0 ? 0 : 1;
}
