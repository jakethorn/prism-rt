# Checks a texture cache for the 16-bit GPU copies a GPU render writes at
# --gpu-texture-precision 16 (<key>.u16.gpu beside the 8-bit <key>.gpu).
# -DDIR=<cache directory> -DEXPECT=present|absent
file(GLOB_RECURSE copies "${DIR}/*.gpu")
file(GLOB_RECURSE wide "${DIR}/*.u16.gpu")
if(NOT copies)
    message(FATAL_ERROR "no GPU texture copy in ${DIR}")
endif()
if(EXPECT STREQUAL "present" AND NOT wide)
    message(FATAL_ERROR "no 16-bit GPU texture copy (.u16.gpu) in ${DIR}: ${copies}")
elseif(EXPECT STREQUAL "absent" AND wide)
    message(FATAL_ERROR "a 16-bit GPU texture copy was written at precision 8: ${wide}")
endif()
