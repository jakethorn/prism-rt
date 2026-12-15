// BvhBuildMemoryScope (src/scene/bvh_build_memory.h): on Linux, no transparent huge pages while a
// scope is alive, the previous setting back after the outermost one, and a setting that was
// already "disabled" left alone. Elsewhere it does nothing.

#include "scene/bvh_build_memory.h"

#include <cstdio>
#include <cstdlib>

#if defined(__linux__)
#include <sys/prctl.h>
#endif

namespace {

int failures = 0;

void check(bool condition, char const* what)
{
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

} // namespace

int main()
{
#if defined(__linux__)
    auto disabled = [] { return prctl(PR_GET_THP_DISABLE, 0, 0, 0, 0); };
    if (disabled() < 0) {
        std::printf("PR_GET_THP_DISABLE unavailable: nothing to check\n");
        return 0;
    }
    prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
    check(disabled() == 0, "huge pages allowed before the scope");
    {
        prism::BvhBuildMemoryScope outer;
        check(disabled() == 1, "huge pages disabled in the scope");
        {
            prism::BvhBuildMemoryScope inner;
            check(disabled() == 1, "huge pages disabled in a nested scope");
        }
        check(disabled() == 1, "still disabled after the nested scope ends");
    }
    check(disabled() == 0, "allowed again after the outermost scope");

    // Disabled beforehand (by the user or a parent process): the scopes keep it so.
    prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
    {
        prism::BvhBuildMemoryScope scope;
        check(disabled() == 1, "disabled in the scope when it was already");
    }
    check(disabled() == 1, "left disabled after the scope when it was before");
    prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
#else
    { prism::BvhBuildMemoryScope scope; }
#endif
    if (failures) return EXIT_FAILURE;
    std::printf("bvh build memory scope: ok\n");
    return EXIT_SUCCESS;
}
