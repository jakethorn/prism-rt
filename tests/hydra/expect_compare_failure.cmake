# The comparison measures both images and rejects them on their normalized
# RMSE: a test that the bounds of a parity test catch a known wrong image.
# Exit code 1 with the measured line, not an unreadable image or a crash.
# -DCOMPARE=<prism_compare_images> -DREFERENCE=<exr> -DACTUAL=<exr> -DTOLERANCE=<t>
# -DARGS=<further options, separated by |>
string(REPLACE "|" ";" args "${ARGS}")
execute_process(COMMAND "${COMPARE}" "${REFERENCE}" "${ACTUAL}" --tolerance ${TOLERANCE} ${args}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 1)
    message(FATAL_ERROR "the comparison did not reject the image (exit ${result}):\n${out}\n${err}")
endif()
if(NOT out MATCHES "Normalized RMSE: ([0-9.eE+-]+);")
    message(FATAL_ERROR "the comparison measured nothing:\n${out}\n${err}")
endif()
set(nrmse "${CMAKE_MATCH_1}")
if(NOT nrmse GREATER TOLERANCE)
    message(FATAL_ERROR "the image passes the normalized RMSE bound (${nrmse} <= ${TOLERANCE}):\n${out}")
endif()
message(STATUS "rejected: ${out}")
