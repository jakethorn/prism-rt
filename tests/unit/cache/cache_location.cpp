// The platform's default cache locations (src/cache/cache.h, docs/caches.md):
// the per-user folder per platform, its fallbacks, and PRISM_CACHE_DIR over
// all of them.
#include "cache/cache.h"
#include "renderer/renderer_options.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>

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

using Environment = std::map<std::string, std::string>;

const fs::path kTemporary = fs::path("/temporary");

fs::path Cache(Environment const& environment)
{
    return prism::cache::PlatformCacheDirectory(
        [&](const char* name) -> const char* {
            const auto it = environment.find(name);
            return it == environment.end() ? nullptr : it->second.c_str();
        },
        [] { return kTemporary; });
}

fs::path Shaders(Environment const& environment)
{
    return prism::cache::PlatformShaderDirectory(
        [&](const char* name) -> const char* {
            const auto it = environment.find(name);
            return it == environment.end() ? nullptr : it->second.c_str();
        },
        [] { return kTemporary; });
}

void checkBoth(Environment const& environment, fs::path const& base, std::string const& message)
{
    check(Cache(environment) == base / "cache", message + ": cache root " + Cache(environment).string());
    check(Shaders(environment) == base, message + ": shader root " + Shaders(environment).string());
}

// Sets (or, with no value, unsets) a variable of the process and restores it.
class ScopedVariable {
public:
    ScopedVariable(const char* name, std::optional<std::string> const& value) : m_name(name)
    {
        if (const char* old = std::getenv(name)) m_old = old;
        set(value);
    }
    ~ScopedVariable() { set(m_old); }
    ScopedVariable(ScopedVariable const&) = delete;
    ScopedVariable& operator=(ScopedVariable const&) = delete;

private:
    void set(std::optional<std::string> const& value)
    {
#ifdef _WIN32
        _putenv_s(m_name, value ? value->c_str() : "");
#else
        if (value) setenv(m_name, value->c_str(), 1);
        else unsetenv(m_name);
#endif
    }
    const char* m_name;
    std::optional<std::string> m_old;
};

} // namespace

int main()
{
    const fs::path temporary = kTemporary / "PrismRT";
#if defined(_WIN32)
    checkBoth({{"LOCALAPPDATA", "C:/u/AppData/Local"}, {"HOME", "C:/h"}},
              fs::path("C:/u/AppData/Local") / "PrismRT", "LOCALAPPDATA");
    check(Cache({}) == temporary / "cache", "no LOCALAPPDATA: the temporary directory");
    check(Cache({{"LOCALAPPDATA", ""}}) == temporary / "cache", "empty LOCALAPPDATA: the temporary directory");
    check(Shaders({{"HOME", "C:/h"}}) == fs::path("C:/h") / ".cache/PrismRT",
          "no LOCALAPPDATA: the shaders in HOME");
    check(Shaders({}) == temporary, "no LOCALAPPDATA or HOME: the shaders in the temporary directory");
#elif defined(__APPLE__)
    const fs::path library = fs::path("/u") / "Library" / "Caches" / "PrismRT";
    checkBoth({{"HOME", "/u"}}, library, "HOME");
    checkBoth({{"HOME", "/u"}, {"XDG_CACHE_HOME", "/xdg"}}, library, "XDG_CACHE_HOME is not read");
    checkBoth({}, temporary, "no HOME: the temporary directory");
    checkBoth({{"HOME", ""}}, temporary, "empty HOME: the temporary directory");
#else
    const Environment home{{"HOME", "/u"}};
    const fs::path dotCache = fs::path("/u") / ".cache" / "PrismRT";
    checkBoth({{"HOME", "/u"}, {"XDG_CACHE_HOME", "/xdg"}}, fs::path("/xdg") / "PrismRT",
              "an absolute XDG_CACHE_HOME");
    checkBoth({{"XDG_CACHE_HOME", "/xdg"}}, fs::path("/xdg") / "PrismRT", "XDG_CACHE_HOME without HOME");
    checkBoth(home, dotCache, "no XDG_CACHE_HOME: ~/.cache");
    checkBoth({{"HOME", "/u"}, {"XDG_CACHE_HOME", ""}}, dotCache, "an empty XDG_CACHE_HOME is ignored");
    checkBoth({{"HOME", "/u"}, {"XDG_CACHE_HOME", "relative/cache"}}, dotCache,
              "a relative XDG_CACHE_HOME is ignored");
    checkBoth({{"HOME", "/u"}, {"LOCALAPPDATA", "/local"}}, dotCache, "LOCALAPPDATA is not read");
    checkBoth({}, temporary, "no HOME: the temporary directory");
    checkBoth({{"HOME", ""}, {"XDG_CACHE_HOME", "relative"}}, temporary,
              "empty HOME, relative XDG_CACHE_HOME: the temporary directory");
#endif

    // The process environment: DefaultCacheDirectory reads it, and
    // PRISM_CACHE_DIR takes precedence over it.
    {
        ScopedVariable cacheDir("PRISM_CACHE_DIR", std::nullopt);
#if !defined(_WIN32) && !defined(__APPLE__)
        ScopedVariable xdg("XDG_CACHE_HOME", "/prism-xdg-test");
        check(prism::DefaultCacheDirectory() == fs::path("/prism-xdg-test") / "PrismRT" / "cache",
              "DefaultCacheDirectory reads XDG_CACHE_HOME");
#endif
        const auto options = prism::RendererOptions::FromEnvironment();
        check(options.cacheDirectory.empty() && options.CacheRoot() == prism::DefaultCacheDirectory(),
              "without PRISM_CACHE_DIR the cache root is the default");
    }
    {
        ScopedVariable cacheDir("PRISM_CACHE_DIR", "/prism-cache-dir-test");
        const auto options = prism::RendererOptions::FromEnvironment();
        check(options.CacheRoot() == fs::path("/prism-cache-dir-test"), "PRISM_CACHE_DIR is the cache root");
    }

    if (failures) return 1;
    std::cout << "cache location: ok\n";
    return 0;
}
