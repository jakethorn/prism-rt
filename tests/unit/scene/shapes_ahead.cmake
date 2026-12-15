# prism_shapes_ahead_<name>: the shapes a commit converts beside the material compiles (ahead
# of them) are the conversions it then takes. A pending material's tangent independence is read
# from its network when it is added, so the shapes planned ahead get the commit's keys
# (prism:geometry:sharedTangents auto) instead of being converted twice. Renders on the CPU with
# PRISM_LOAD_PROFILE and reads its "scene.commit.shapes_ahead converted= taken= converted_now=" mark.
# -DPRISMRT=<exe> -DARGS=<scene arguments> -DOUTPUT=<dir> -DCONVERTED=<shapes converted ahead>
file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}")
separate_arguments(args NATIVE_COMMAND "${ARGS}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "PRISM_CACHE_DIR=${OUTPUT}/cache" PRISM_LOAD_PROFILE=1
        "${PRISMRT}" ${args} --width 32 --height 32 --spp 1 --device cpu --adaptive-threshold 0 --seed 1
        --denoise none --no-progress --output "${OUTPUT}/image.exr"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "PrismRT exited ${result}:\n${out}\n${err}")
endif()
if(NOT "${out}${err}" MATCHES "scene\\.commit\\.shapes_ahead converted=([0-9]+) taken=([0-9]+) converted_now=([0-9]+)")
    message(FATAL_ERROR "no shapes_ahead mark (were the shapes converted ahead?):\n${out}\n${err}")
endif()
set(converted ${CMAKE_MATCH_1})
set(taken ${CMAKE_MATCH_2})
set(now ${CMAKE_MATCH_3})
message(STATUS "converted ahead ${converted}, taken ${taken}, converted at the commit ${now}")
if(NOT converted EQUAL ${CONVERTED} OR NOT taken EQUAL converted OR NOT now EQUAL 0)
    message(FATAL_ERROR "expected ${CONVERTED} shapes converted ahead and all of them taken, "
        "none converted again: converted=${converted} taken=${taken} converted_now=${now}")
endif()
