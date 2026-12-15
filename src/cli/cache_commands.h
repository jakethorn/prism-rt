// The command line's cache settings and commands: --cache-dir and the policy
// flags (cache::kPolicySettings), shared by renders and the commands, and
// PrismRT --cache-info, --cache-trim and --clear-cache, which run alone.
#pragma once

#include <prism/options.h>

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

namespace cli {

// "1.5 GiB", "12.0 MiB", "300 B".
std::string formatBytes(uint64_t bytes);

// --cache-dir and the policy flags given on the command line; they take
// precedence over the environment (the scene's RenderSettings never set them).
struct CacheFlags {
    std::filesystem::path directory;
    prism::Limits limits;           // only the policy fields
    std::set<std::string> given;    // the flags

    // Takes `flag` with its `value` when it is one of the above; false for any
    // other flag. Throws std::runtime_error for an invalid value.
    bool parse(std::string const& flag, std::string const& value);
    // Puts the given flags into `options` (over the environment's values).
    void applyTo(prism::RendererOptions& options) const;
};

struct CacheCommand {
    enum class Action { None, Trim, Info, Clear };
    Action action = Action::None;
    std::string clearKind;
    CacheFlags flags;
};

// Finds a cache command in argv. The commands take no render options: only
// --cache-dir and the policy flags (and the kind of --clear-cache). Throws
// std::runtime_error for anything else.
CacheCommand parseCacheCommand(int argc, char** argv);

// Runs the command with `options` (the environment's, which the flags
// override); the exit status.
int runCacheCommand(CacheCommand const& command, prism::RendererOptions options);

} // namespace cli
