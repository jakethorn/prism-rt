if(NOT "$ENV{PRISM_CACHE_DIR}" STREQUAL "${EXPECT}")
    message(FATAL_ERROR "PRISM_CACHE_DIR is \"$ENV{PRISM_CACHE_DIR}\", expected \"${EXPECT}\"")
endif()
