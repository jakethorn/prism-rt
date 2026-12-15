# cmake -DCOMPARE=<prism_compare_images> -DREPAIRED=<exr> -DUNREPAIRED=<exr> -DFLOOR=<exr>
#       -P repair_effect.cmake
# Passes when a repair changes the render: the comparison of the repaired and
# the unrepaired image must fail on its tolerances (exit code 1). Exit code 0
# (the repair had no effect) and any other code (an image that could not be read,
# a crash) fail the test, so only a real difference passes.
execute_process(
    COMMAND "${COMPARE}" "${REPAIRED}" "${UNREPAIRED}" --floor "${FLOOR}" 0.25 --mean-tolerance 3e-4
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
message("${out}${err}")
if(result STREQUAL "0")
    message(FATAL_ERROR "the repair did not change the render beyond the noise floor")
elseif(NOT result STREQUAL "1")
    message(FATAL_ERROR "the comparison did not run (exit ${result})")
endif()
