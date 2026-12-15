# The CLI exits while its Vulkan device is still being destroyed on a
# teardown thread:
# PRISM_TEST_GPU_TEARDOWN_DELAY_MS makes that teardown take 3 s.
# 1. The exit waits for it (finishDeviceTeardowns), then exits 0.
# 2. With PRISM_GPU_TEARDOWN_EXIT_SECONDS=0.5 it stops waiting, warns and
#    still exits 0 by itself (the teardown thread ends with the process).
# -DPRISMRT=<exe> -DSCENE=<usda> -DOUTPUT=<png>
set(ENV{PRISM_TEST_GPU_TEARDOWN_DELAY_MS} 3000)
set(ENV{PRISM_LOAD_PROFILE} 1)
foreach(_case wait timeout)
    file(REMOVE "${OUTPUT}")
    if(_case STREQUAL "timeout")
        set(ENV{PRISM_GPU_TEARDOWN_EXIT_SECONDS} 0.5)
    endif()
    string(TIMESTAMP _start "%s")
    execute_process(
        COMMAND "${PRISMRT}" --scene "${SCENE}" --camera /World/Camera --width 32 --height 32 --spp 4
                --adaptive-threshold 0 --seed 0 --device vulkan --output "${OUTPUT}"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 120)
    string(TIMESTAMP _end "%s")
    math(EXPR _seconds "${_end} - ${_start}")
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${_case}: PrismRT exited with ${result}:\n${out}\n${err}")
    endif()
    if(NOT EXISTS "${OUTPUT}")
        message(FATAL_ERROR "${_case}: PrismRT wrote no image")
    endif()
    if(NOT "${out}${err}" MATCHES "span vulkan\\.teardown ")
        message(FATAL_ERROR "${_case}: no Vulkan device was destroyed:\n${out}\n${err}")
    endif()
    if(_case STREQUAL "wait")
        if(NOT "${out}${err}" MATCHES "mark teardown\\.exit_wait devices=1 seconds=([0-9.]+) finished=1")
            message(FATAL_ERROR "wait: the exit did not wait for the device teardown:\n${out}\n${err}")
        endif()
        if(CMAKE_MATCH_1 LESS 2.5)
            message(FATAL_ERROR "wait: the exit waited only ${CMAKE_MATCH_1} s for a 3 s teardown")
        endif()
    else()
        if(NOT err MATCHES "a GPU device was still being destroyed after 0\\.5 s \\(PRISM_GPU_TEARDOWN_EXIT_SECONDS\\); exiting without it")
            message(FATAL_ERROR "timeout: no warning about the teardown left running:\n${out}\n${err}")
        endif()
        if(NOT "${out}${err}" MATCHES "finished=0")
            message(FATAL_ERROR "timeout: the exit wait did not time out:\n${out}\n${err}")
        endif()
    endif()
    message(STATUS "${_case}: exit 0 after ${_seconds} s")
endforeach()
