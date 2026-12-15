# prism_sdk_consumer_test: installs the prism_headers component into WORK, then
# configures and builds tests/sdk_consumer against it.
#   cmake -DBUILD_DIR= -DCONFIG= -DSOURCE= -DWORK= -DGENERATOR= [-DPLATFORM=] [-DTOOLSET=] -DLIBRARY= -P <this>
file(REMOVE_RECURSE "${WORK}")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config "${CONFIG}"
                        --component prism_headers --prefix "${WORK}/install"
                RESULT_VARIABLE _result)
if(_result)
    message(FATAL_ERROR "installing the prism_headers component failed: ${_result}")
endif()
file(GLOB_RECURSE _installed RELATIVE "${WORK}/install" "${WORK}/install/*")
list(FILTER _installed EXCLUDE REGEX "^include/prism/")
if(_installed)
    message(FATAL_ERROR "the prism_headers component installs more than include/prism: ${_installed}")
endif()
set(_generator -G "${GENERATOR}")
if(PLATFORM)
    list(APPEND _generator -A "${PLATFORM}")
endif()
if(TOOLSET)
    list(APPEND _generator -T "${TOOLSET}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${WORK}/build" ${_generator}
                        "-DPRISM_INCLUDE_DIR=${WORK}/install/include" "-DPRISM_LIBRARY=${LIBRARY}"
                        "-DCMAKE_BUILD_TYPE=${CONFIG}"
                RESULT_VARIABLE _result)
if(_result)
    message(FATAL_ERROR "configuring the consumer failed: ${_result}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK}/build" --config "${CONFIG}" RESULT_VARIABLE _result)
if(_result)
    message(FATAL_ERROR "building the consumer failed: ${_result}")
endif()
