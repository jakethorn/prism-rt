# Runs a renderer and checks that a text is in its log exactly COUNT times
# (stdout and stderr together): the load-time warnings are logged once.
# -DEXE=<exe> -DARGS=<options, ;-separated> -DNEEDLE=<text> -DCOUNT=<n>
# [-DOUTPUT=<dir made before the run>]
if(OUTPUT)
    file(MAKE_DIRECTORY "${OUTPUT}")
endif()
execute_process(COMMAND "${EXE}" ${ARGS}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${EXE} exited ${result}:\n${out}\n${err}")
endif()
string(CONCAT log "${out}" "${err}")
# A control character as the marker: CMake has no \x escapes.
string(ASCII 1 marker)
string(REPLACE "${NEEDLE}" "${NEEDLE}${marker}" marked "${log}")
string(REGEX MATCHALL "${marker}" found "${marked}")
list(LENGTH found count)
if(NOT count EQUAL COUNT)
    message(FATAL_ERROR "\"${NEEDLE}\" is in the log ${count} times, expected ${COUNT}:\n${log}")
endif()
