# Vulkan on Windows

Notes for developers of the Vulkan device: the tested tools, the MDL SDK build, and the diagnostic switches. [Build PrismRT](building.md) has the build steps.

## Tested tools

| Tool | Version |
| --- | --- |
| Visual Studio 2022 | 17.14, MSVC 14.44, Windows SDK 10.0.26100 |
| Vulkan SDK | 1.4.321.0, with DXC 1.8 |
| Python | 3.12.10, with PySide6 6.7.2, PyOpenGL 3.1.7 and PyOpenColorIO 2.6.0 |

The GPU must support `VK_KHR_ray_query` and `VK_KHR_acceleration_structure`. Use the Python version that OpenUSD was built with.

## Build with Vulkan

```powershell
cmake --preset prism-hydra -DPRISM_ENABLE_VULKAN=ON
cmake --build --preset prism-hydra
. .\prism_env.ps1
.\build\RelWithDebInfo\PrismRT.exe --list-devices
```

The last command prints `vulkan: <GPU name> (Vulkan) (hardware ray tracing)`.

## Why the MDL SDK is built from source

The MDL SDK release for Windows needs `nvcuda.dll`, so it does not load without an NVIDIA driver. `tools/ci/build_mdl_sdk.ps1` builds the same sources without CUDA (`MDL_ENABLE_GPU_BAKER=OFF`).

- The script downloads clang 12.0.1 and the Boost headers. It needs PowerShell 7, Visual Studio 2022, CMake, git, Python 3 and 7-Zip, and about 10 GB in its work folder.
- At run time, use the same SDK that PrismRT was compiled with: the SDK that PrismRT loads (`MDL_SDK_ROOT`, which `prism_env.ps1` sets) must be the one it was compiled against (`PRISM_MDL_SDK_ROOT`, or the CMake variable `MDL_SDK_DIR`). Another version loads without an error but gives wrong materials.

## Validation

| Check | Setting |
| --- | --- |
| Validation layer | `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` |
| GPU-assisted validation | also `VK_LAYER_GPUAV_ENABLE=true` |
| Synchronization validation | `khronos_validation.validate_sync = true` in `vk_layer_settings.txt` |

`PRISM_DISABLE_VULKAN=1` keeps a process, for example a test run, off the Vulkan device.

## Diagnostics

| Variable | Effect |
| --- | --- |
| `PRISM_GPU_VERBOSE=1` | Prints shader compile times and upload times |
| `PRISM_VULKAN_PIPELINE_STATS=1` | Prints the driver's statistics for each pipeline, such as registers and spill memory. Compiles the pipelines again |
| `PRISM_GPU_COST_PROFILE=1` or `=<file>.exr` | Measures the time of each render stage ([below](#cost-profile)) |
| `PRISM_GPU_SCENE_BUFFERS` | Location of the scene buffers: `auto`, `device`, `staging` or `host` |

## Kernel options

These change how the kernels are built, for tests and comparisons. The shader cache does not track `PRISM_DXC_SPIRV_OPT`: run `PrismRT --clear-cache shaders` after you change that variable.

| Variable | Default | Effect |
| --- | --- | --- |
| `PRISM_DXC` | the DXC found by CMake | DXC executable |
| `PRISM_DXC_SPIRV_OPT` | `-O0` | DXC optimisation level |
| `PRISM_DXC_MEMORY_MIB` | the smaller of 8 GiB and a quarter of the RAM | DXC is stopped above this memory |
| `PRISM_VULKAN_RETRY_LARGE=1` | off | Ignores the [`.too-large` marker](#how-kernels-are-compiled) and tries the kernel again |
| `PRISM_VULKAN_CALLABLES=0` | `auto` | Uses one compute kernel instead of [callable shaders](devices.md#shader-compilation) |
| `PRISM_VULKAN_KERNEL_FROM_PROGRAMS=0` | on | By default the compute kernel is built from the per-material programs. `=0` translates all its materials together in one pass |
| `PRISM_VULKAN_RAY_PAYLOAD_BYTES` | automatic | Ray payload size of the pipeline interface |
| `PRISM_VULKAN_SPLIT_CUTOUTS=1` | off | Splits meshes into opaque and cutout parts. The noise can differ |
| `PRISM_VULKAN_HARDWARE_CULLING=0` | on | Culls back faces in the shader |
| `PRISM_GPU_SAMPLE_BATCH` | automatic, at most 16 | Samples per dispatch |
| `PRISM_VULKAN_PERSISTENT_THREADS=1` | off | Threads take pixels from a counter |
| `PRISM_VULKAN_MAX_GROUP_COUNT_X` | device limit | Lowers the workgroups a dispatch may use in x, so dispatches take several rows (tests) |
| `PRISM_MDL_FOLD` | `off` | Overrides the parameter folding of the [compile mode](hydra_settings.md#materials-prismmaterials): `class` folds none; `f` folds booleans, enums, strings and floats that are 0 or 1; `fc` also grey colours of 0 or 1; `i` folds all parameters |
| `PRISM_MDL_HLSL_OPTIONS` | none | `name=value;...` options of the MDL HLSL backend |

## How kernels are compiled

- Most scenes use one callable shader per MDL program and one ray generation shader. Devices without ray tracing pipelines use one compute kernel.
- DXC compiles HLSL to SPIR-V, and the driver compiles the pipeline. Both results are [cached](caches.md).
- Compute kernels above about 1 MB of HLSL are too large for DXC. PrismRT then renders on the CPU, and a `.too-large` file in the cache prevents another attempt.
- If a kernel does not compile, PrismRT prints the DXC error and renders on the CPU.

## Cost profile

`PRISM_GPU_COST_PROFILE` reads the shader clock around each stage. After an image render, it writes `prism_cost_profile.exr` and prints the share of each stage.

| Channels | Contents, per sample |
| --- | --- |
| `ticks.*` | Clock ticks: `total`, `trace`, `cutout_trace`, `shadow_trace`, `prepare`, `sample`, `evaluate`, `cutout_material`, `cutout_opacity`, `light`, `environment`, `medium`, `warp_wait`, `reorder`, `other` |
| `count.*` | Number of traces, shadow rays, material calls and surface hits. `samples` is the sample count |

- The stages do not overlap. `other` is the rest of `total`.
- The ticks are latencies of one thread and include the wait for other threads. Use them as estimates.
- The profiled kernel is slower. Progressive renders are not profiled.
