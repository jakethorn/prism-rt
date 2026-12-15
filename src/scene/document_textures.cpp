#include "document_textures.h"

#include "material/materialx/material_udim.h"

#include <MaterialXFormat/File.h>

#include <algorithm>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace prism::scene_detail {

namespace {

namespace fs = std::filesystem;

// A name with a resolver scheme ("memtex:/x"), not a Windows drive.
bool HasScheme(std::string const& name)
{
    const size_t colon = name.find(':');
    return colon != std::string::npos && colon > 1 && name.find_first_of("/\\") > colon;
}

bool IsUdim(std::string const& name) { return name.find("<UDIM>") != std::string::npos; }

// The places a name is looked for, in order.
std::vector<fs::path> Candidates(std::string const& name, std::string const& source, std::string const& document,
                                 std::vector<fs::path> const& searchPaths)
{
    std::vector<fs::path> result;
    const fs::path path(name);
    if (path.is_absolute()) result.push_back(path.lexically_normal());
    const fs::path below = path.relative_path();
    auto add = [&](fs::path const& directory) {
        std::error_code error;
        fs::path candidate = (fs::absolute(directory, error) / below).lexically_normal();
        if (std::find(result.begin(), result.end(), candidate) == result.end()) result.push_back(std::move(candidate));
    };
    if (path.has_root_name() && !path.is_absolute()) return result;
    if (!source.empty()) add(fs::path(source).parent_path());
    add(fs::path(document).parent_path());
    for (auto const& directory : searchPaths) add(directory);
    for (auto const& directory : MaterialX::getEnvironmentPath()) add(directory.asString());
    return result;
}

bool Inside(fs::path const& file, fs::path const& directory)
{
    std::error_code error;
    const fs::path relative = fs::weakly_canonical(file, error).lexically_relative(fs::weakly_canonical(directory, error));
    return !relative.empty() && *relative.begin() != "..";
}

ResolvedMaterialTexture Missing(std::string reason)
{
    ResolvedMaterialTexture result;
    result.problem = std::move(reason);
    return result;
}

ResolvedMaterialTexture ResolveUdim(std::vector<fs::path> const& candidates, fs::path const& cache)
{
    for (auto const& pattern : candidates) {
        const auto tiles = materialx::FindUdimFiles(pattern.string());
        if (tiles.empty()) continue;
        if (Inside(pattern.parent_path(), cache)) return {.keep = true};
        std::vector<std::pair<int, std::shared_ptr<const materialx::ResolvedMaterialResource>>> prepared;
        for (auto const& [tile, file] : tiles) {
            auto resource = materialx::PrepareMaterialResource(materialx::FileResourceReader(file), "", cache,
                                                               pattern.extension().string()).resource;
            if (!resource) return Missing("cannot read the UDIM tile " + file.string());
            prepared.emplace_back(tile, std::move(resource));
        }
        const auto family = materialx::PublishMaterialUdim(std::move(prepared), cache);
        if (family.mdlPath.empty()) return Missing("cannot publish the UDIM tiles of " + pattern.string());
        return {.file = family.mdlPath.substr(1)};
    }
    return Missing("no UDIM tiles found; the texture is skipped (looked for " + candidates.front().string() + ")");
}

} // namespace

MaterialTextureResolver DocumentTextureResolver(fs::path cache, std::vector<fs::path> searchPaths)
{
    return [cache = std::move(cache), searchPaths = std::move(searchPaths)](
               std::string const& authored, std::string const& source,
               std::string const& document) -> ResolvedMaterialTexture {
        std::string name = authored;
        std::replace(name.begin(), name.end(), '\\', '/');
        if (HasScheme(name)) return {.keep = true};
        const std::vector<fs::path> candidates = Candidates(name, source, document, searchPaths);
        if (candidates.empty()) return {.keep = true};
        try {
            if (IsUdim(name)) return ResolveUdim(candidates, cache);
            // Another token: the SDK expands it.
            if (name.find('<') != std::string::npos) return {.keep = true};
            for (auto const& file : candidates) {
                std::error_code error;
                if (!fs::is_regular_file(file, error)) continue;
                if (Inside(file, cache)) return {.keep = true};
                const auto resource = materialx::PrepareMaterialResource(
                    materialx::FileResourceReader(file), "", cache, file.extension().string()).resource;
                if (!resource) return Missing("cannot read the file " + file.string());
                return {.file = resource->path.filename().generic_string()};
            }
        } catch (std::exception const& error) {
            return Missing(std::string("cannot read the file: ") + error.what());
        }
        std::string tried;
        for (auto const& file : candidates) tried += (tried.empty() ? "" : ", ") + file.string();
        return Missing("texture file not found (looked for " + tried + ")");
    };
}

} // namespace prism::scene_detail
