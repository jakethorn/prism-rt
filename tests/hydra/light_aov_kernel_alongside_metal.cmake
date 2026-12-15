# A denoising Hydra render on Metal: the light AOV variant of the compute
# kernel compiles alongside the scene's kernel (the delegate asks for the
# light AOVs from its first pass), so when the first denoise needs the
# variant it is already built.
# -DRENDER=<prism_hydra_render> -DSCENE=<scene.usda> -DCACHE=<empty cache directory> -DOUT=<output directory>
file(REMOVE_RECURSE "${CACHE}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "PRISM_CACHE_DIR=${CACHE}" PRISM_LOAD_PROFILE=1 PRISM_DEVICE=metal
        "${RENDER}" "${SCENE}" --render-settings /Render/Settings "${OUT}" --spp 16
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "render failed (${result}):\n${out}\n${err}")
endif()
string(REGEX MATCHALL "mark metal\\.light_aovs wait_s=[0-9.]+ kernel_s=[0-9.]+" variants "${out}${err}")
list(LENGTH variants count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "expected the light AOV variant to be prepared once, got ${count}:\n${out}\n${err}")
endif()
string(REGEX REPLACE ".*kernel_s=" "" seconds "${variants}")
# Built alongside: a lookup of milliseconds. A compile after the kernel's takes seconds.
if(seconds GREATER 0.5)
    message(FATAL_ERROR "the light AOV variant was compiled after the kernel (${seconds} s), not alongside it")
endif()
message(STATUS "light AOV variant built alongside the kernel (${variants})")
