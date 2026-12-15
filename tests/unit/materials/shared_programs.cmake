# prism_shared_programs_<name>: PRISM_MDL_COMPILE_MODE=shared compiles one program per MDL class
# (material/class_sharing.h). Renders on the CPU in the modes auto and shared, checks how many
# programs each generated native code for (PRISM_LOAD_PROFILE: "program=jit") and how many materials
# a template bound, and compares the images: the modes differ by rounding, which can move single
# samples, so the tolerance lies below the noise between two seeds.
# With CLASS, the mode class (nothing folded) is the reference image and also counted: the glTF and OBJ
# loaders' materials compile as shared in the mode auto.
# -DPRISMRT=<exe> -DCOMPARE=<prism_compare_images> -DARGS=<scene arguments> -DOUTPUT=<dir>
# -DAUTO=<programs> -DSHARED=<programs> -DTOLERANCE=<nrmse> [-DCLASS=<programs>] [-DBINDINGS=<template bindings>] [-DSPP=64]
file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}")
if(NOT DEFINED SPP)
    set(SPP 64)
endif()
separate_arguments(args NATIVE_COMMAND "${ARGS}")
set(modes auto shared)
set(reference auto)
if(DEFINED CLASS)
    set(modes class auto shared)
    set(reference class)
endif()
foreach(mode ${modes})
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "PRISM_CACHE_DIR=${OUTPUT}/cache_${mode}" PRISM_LOAD_PROFILE=1
            --unset=PRISM_MDL_FOLD --unset=PRISM_MDL_COMPILE_MODE
            "${PRISMRT}" ${args} --compile-mode ${mode} --width 64 --height 64 --spp ${SPP} --device cpu
            --adaptive-threshold 0 --seed 1 --denoise none --no-progress --output "${OUTPUT}/${mode}.exr"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${mode}: PrismRT exited ${result}:\n${out}\n${err}")
    endif()
    string(REGEX MATCHALL "program=jit" programs "${out}${err}")
    list(LENGTH programs count)
    string(TOUPPER ${mode} key)
    if(NOT count EQUAL ${${key}})
        message(FATAL_ERROR "${mode}: ${count} programs, not ${${key}}:\n${out}\n${err}")
    endif()
    if(DEFINED BINDINGS AND NOT "${out}${err}" MATCHES " ${BINDINGS} template bindings")
        message(FATAL_ERROR "${mode}: not ${BINDINGS} template bindings:\n${out}\n${err}")
    endif()
    message(STATUS "${mode}: ${count} programs")
endforeach()
foreach(mode ${modes})
    if(mode STREQUAL reference)
        continue()
    endif()
    execute_process(COMMAND "${COMPARE}" "${OUTPUT}/${reference}.exr" "${OUTPUT}/${mode}.exr"
            --tolerance ${TOLERANCE} --mean-tolerance ${TOLERANCE}
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "compile mode ${mode} changed the image of ${reference}:\n${out}${err}")
    endif()
    message(STATUS "${mode}: ${out}")
endforeach()
