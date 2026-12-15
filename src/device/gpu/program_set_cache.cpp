#include "device/gpu/program_set_cache.h"

#include <mutex>
#include <utility>

namespace prism::device::gpu {

namespace {
// The key holds the bindings, so their addresses cannot be reused while cached.
using ShaderCodeKey = std::vector<std::shared_ptr<const void>>;
std::mutex gShaderCodeMutex;
std::vector<std::pair<ShaderCodeKey, std::shared_ptr<const MdlShaderCode>>> gShaderCodeCache;
}

std::shared_ptr<const MdlShaderCode> CachedMdlShaderCode(std::vector<Material const*> const& materials)
{
    // The bindings own MDL interface handles, so the cache must be emptied before the
    // MDL SDK unloads; static destruction would run after libmdl_sdk is gone.
    static std::once_flag hookRegistered;
    std::call_once(hookRegistered, [] {
        prism::material::AddProgramShutdownHook([] {
            std::lock_guard lock(gShaderCodeMutex);
            gShaderCodeCache.clear();
        });
    });
    auto& mutex = gShaderCodeMutex;
    auto& cache = gShaderCodeCache;
    using Key = ShaderCodeKey;
    Key key;
    key.reserve(materials.size());
    for (Material const* material : materials) key.push_back(prism::material::ProgramBindingOf(material));
    {
        std::lock_guard lock(mutex);
        for (auto const& [cachedKey, code] : cache)
            if (cachedKey == key) return code;
    }
    auto code = std::make_shared<const MdlShaderCode>(GenerateMdlShaderCode(materials));
    std::lock_guard lock(mutex);
    constexpr size_t maxEntries = 4;
    if (cache.size() >= maxEntries) cache.erase(cache.begin());
    cache.emplace_back(std::move(key), code);
    return code;
}

std::shared_ptr<const MdlShaderCode> CachedProgramShaderCode(std::vector<Material const*> const& materials)
{
    // The bindings.
    using Key = ShaderCodeKey;
    static std::mutex mutex;
    static auto& cache = *new std::vector<std::pair<Key, std::shared_ptr<const MdlShaderCode>>>();
    static std::once_flag hookRegistered;
    std::call_once(hookRegistered, [] {
        prism::material::AddProgramShutdownHook([] {
            std::lock_guard lock(mutex);
            cache.clear();
        });
    });
    Key key;
    key.reserve(materials.size());
    for (Material const* material : materials) key.push_back(prism::material::ProgramBindingOf(material));
    {
        std::lock_guard lock(mutex);
        for (auto const& [cachedKey, code] : cache)
            if (cachedKey == key) return code;
    }
    auto code = std::make_shared<const MdlShaderCode>(GenerateProgramShaderCode(materials));
    std::lock_guard lock(mutex);
    constexpr size_t maxEntries = 4;
    if (cache.size() >= maxEntries) cache.erase(cache.begin());
    cache.emplace_back(std::move(key), code);
    return code;
}

} // namespace prism::device::gpu
