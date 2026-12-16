# Supported versions

## Versions in the packages

The packages and wheels are built and tested with these versions:

| Dependency | Version |
| --- | --- |
| OpenUSD | 26.08 |
| MaterialX | 1.39.5 |
| NVIDIA MDL SDK | 2026.0.2 |
| OpenSubdiv | 3.6.1 |
| oneTBB | 2022.2.0 |
| Embree | 4.4.0 |
| Open Image Denoise | 2.5.1 |
| OpenColorIO | 2.6.0 |
| OpenImageIO | 3.1.14.0 |
| libktx | 4.4.2 |
| OpenEXR | 3.5.2 |
| nanobind | 3.1.0 |
| Vulkan SDK | 1.4.321.0 |
| Python (wheels) | 3.12 or later |

The versions come from `tools/deps.json`. [Build PrismRT](../building.md) lists the oldest version of each dependency that a source build accepts.

## Policy

- A patch release (1.0.x) does not change dependency versions, except for security fixes.
- A minor release (1.x) may move to newer OpenUSD and MaterialX releases, after the full tests pass on Windows, macOS and Linux.
- Source builds may use other versions at or above the minimums in [Build PrismRT](../building.md), but only the versions above are tested. Reports are welcome. OpenEXR 3.2 is the oldest version a source build accepts: the prepared-texture reader uses the core API, and `compression=dwaa` and `dwab` need OpenEXR 3.2 or newer.

## Newer versions

- OpenUSD 26.11.1 with MaterialX 1.39.5 builds and passes the test suite on Windows and macOS. Its build needs OpenColorIO on `CMAKE_PREFIX_PATH`, because OpenUSD 26.11 finds it as a CMake config package.
- The text-comparison tests of the pbrt and Mitsuba scene plugins report differences with OpenUSD 26.11, because it writes reference list-ops as `add` instead of `append`. The scenes they produce are equivalent.
- MaterialX 1.39.6 is not supported yet. Some materials compile or render differently, and unknown colour spaces fail. Support is planned for the next minor release.