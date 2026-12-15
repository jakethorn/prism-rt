#pragma once

// Internal symbols exported from the shared libraries (include/prism/export.h)
// because the front ends and tests still use them: hdPrism builds its own
// SceneManager and renders it through a hosted session
// (src/session/session_internal.h), the CLI parses device and denoise names,
// and the tests reach into materials, devices and caches. They are not API:
// this header is not installed.
//
// Header-only code that holds state (function-local statics, inline or
// thread_local variables) must not live in these headers: each module would
// get its own copy. Such state is defined in the library's .cpp files
// (src/core/module_state.cpp, src/usd/usd_module_state.cpp) and reached through
// exported functions.

#include "prism/export.h"

#if defined(PRISM_BUILDING_CORE)
#define PRISM_INTERNAL_API PRISM_EXPORT_SYMBOL
#else
#define PRISM_INTERNAL_API PRISM_IMPORT_SYMBOL
#endif

#if defined(PRISM_BUILDING_USD)
#define PRISM_USD_INTERNAL_API PRISM_EXPORT_SYMBOL
#else
#define PRISM_USD_INTERNAL_API PRISM_IMPORT_SYMBOL
#endif

// An internal class that another module dynamic_casts to. Once the class has a
// key function (a virtual member declared, not defined, in the class), GCC and
// clang emit its typeinfo and vtable only beside that function, in the core,
// where -fvisibility=hidden keeps them local: the other module then fails to
// link. Windows exports per member and needs nothing here.
#if !defined(PRISM_STATIC) && !defined(_WIN32) && (defined(__GNUC__) || defined(__clang__))
#define PRISM_INTERNAL_CLASS __attribute__((visibility("default")))
#else
#define PRISM_INTERNAL_CLASS
#endif
