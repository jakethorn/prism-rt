"""Every test CTest registers, of every directory, names a PRISM_CACHE_DIR inside
the build tree, so that no test reads, fills or trims the user's own cache.

    check_test_caches.py <ctest> <build dir> <config>
"""
import json
import os
import subprocess
import sys


def inside(path, folder):
    path, folder = (os.path.normcase(os.path.abspath(p)) for p in (path, folder))
    return path.startswith(folder + os.sep)


def unisolated(tests, build):
    """The tests without a cache directory of the build tree, with the reason."""
    found = []
    for test in tests:
        environment = []
        for item in test.get("properties", []):
            if item["name"] == "ENVIRONMENT":
                environment = item["value"]
        # The last one is the one the test gets.
        values = [v.split("=", 1)[1] for v in environment if v.startswith("PRISM_CACHE_DIR=")]
        if not values:
            found.append(f"{test['name']}: no PRISM_CACHE_DIR")
        elif not os.path.isabs(values[-1]) or not inside(values[-1], build):
            found.append(f"{test['name']}: PRISM_CACHE_DIR={values[-1]} is outside the build tree")
    return found


def entry(name, *environment):
    return {"name": name, "properties": [{"name": "ENVIRONMENT", "value": list(environment)}]}


ctest, build, config = sys.argv[1:4]

# The check itself: a missing, an outside and an isolated one.
sample = [{"name": "none"}, entry("other", "A=1"), entry("outside", "PRISM_CACHE_DIR=" + os.path.dirname(build)),
          entry("good", "PRISM_CACHE_DIR=" + os.path.join(build, "cache"))]
assert [line.split(":")[0] for line in unisolated(sample, build)] == ["none", "other", "outside"]

result = subprocess.run([ctest, "--test-dir", build, "-C", config, "--show-only=json-v1"],
                        check=True, stdout=subprocess.PIPE, encoding="utf-8")
tests = json.loads(result.stdout)["tests"]
assert tests, "CTest lists no tests"
found = unisolated(tests, build)
if found:
    sys.exit("tests without an isolated cache (cmake/PrismTestCache.cmake):\n  " + "\n  ".join(found))
print(f"{len(tests)} tests have a cache directory inside the build tree")
