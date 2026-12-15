// PrismRT --clear-cache [textures|materials|shaders|all].
#pragma once

#include <string>

// Clears the cache of `kind` (empty: all) of the process's cache root and
// prints what was removed and what running processes keep; the exit status.
int RunClearCache(std::string const& kind);
