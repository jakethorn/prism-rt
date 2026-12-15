# A CLI run whose materials fail on purpose (docs/hydra_settings.md, "Strict mode"):
# it still writes its image, prints the diagnostic matching EXPECT, and exits 1
# with the final line that says how many materials failed.
# -DPRISMRT=<exe> -DOUTPUT=<image> -DEXPECT=<regex> -DARGS=<arguments, ; separated>
# [-DUNSET=<variables to remove from the environment, comma separated>]
# [-DSTRICT_MATERIAL=<text>]: also run with --strict, which must fail, name the material and
# write no image.
# (PRISM_MATERIALX_LIBRARY_PATH is cleared by the test's environment.)
if(UNSET)
    string(REPLACE "," ";" _unset "${UNSET}")
    foreach(_variable IN LISTS _unset)
        unset(ENV{${_variable}})
    endforeach()
endif()
separate_arguments(args NATIVE_COMMAND "${ARGS}")
file(REMOVE "${OUTPUT}")
execute_process(COMMAND "${PRISMRT}" ${args} --output "${OUTPUT}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
set(all "${out}\n${err}")
if(NOT result EQUAL 1)
    message(FATAL_ERROR "expected exit status 1, got ${result}:\n${all}")
endif()
if(NOT all MATCHES "${EXPECT}")
    message(FATAL_ERROR "the diagnostic '${EXPECT}' is missing:\n${all}")
endif()
if(NOT all MATCHES "exit code is 1 because ([0-9]+ materials? failed|materials could not be compiled)")
    message(FATAL_ERROR "the final failed-materials line is missing:\n${all}")
endif()
if(NOT EXISTS "${OUTPUT}")
    message(FATAL_ERROR "no image was written")
endif()
if(STRICT_MATERIAL)
    set(strict "${OUTPUT}.strict.exr")
    file(REMOVE "${strict}")
    execute_process(COMMAND "${PRISMRT}" ${args} --strict --output "${strict}"
        RESULT_VARIABLE strictResult OUTPUT_VARIABLE strictOut ERROR_VARIABLE strictErr)
    if(strictResult EQUAL 0 OR EXISTS "${strict}")
        message(FATAL_ERROR "--strict must fail the run and write no image (${strictResult}):\n${strictOut}\n${strictErr}")
    endif()
    if(NOT strictErr MATCHES "strict mode: [0-9]+ material problem")
        message(FATAL_ERROR "--strict gave no strict mode message:\n${strictErr}")
    endif()
    string(FIND "${strictErr}" "${STRICT_MATERIAL}" materialAt)
    if(materialAt EQUAL -1)
        message(FATAL_ERROR "the strict message must name the material '${STRICT_MATERIAL}':\n${strictErr}")
    endif()
endif()
