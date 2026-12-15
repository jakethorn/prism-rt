# Compares two images (prism_compare_images) unless the Vulkan device is a CPU implementation
# (PrismRT --list-devices shows it without "(hardware ray tracing)", e.g. lavapipe), where the
# comparison is skipped (SKIP_REGULAR_EXPRESSION "skipped:") for REASON: lavapipe's anisotropic
# texture filtering differs from the Vulkan LOD rule the CPU device and GPUs follow, and its
# traversal of split instances (inactive triangles, facing culling) differs from the GPUs'.
# -DPRISMRT=<exe> -DCOMPARE=<prism_compare_images> -DA=<image> -DB=<image> -DARGS="<compare arguments>"
# -DREASON=<what differs there>
execute_process(COMMAND "${PRISMRT}" --list-devices OUTPUT_VARIABLE devices ERROR_QUIET)
string(REGEX MATCH "vulkan: [^\n]*" vulkan "${devices}")
if(vulkan AND NOT vulkan MATCHES "\\(hardware ray tracing\\)")
    message(STATUS "skipped: ${vulkan} is a CPU implementation; ${REASON}")
    return()
endif()
separate_arguments(args NATIVE_COMMAND "${ARGS}")
execute_process(COMMAND "${COMPARE}" "${A}" "${B}" ${args} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the images differ (${result})")
endif()
