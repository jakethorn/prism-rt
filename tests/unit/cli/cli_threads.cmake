# --threads (docs/hydra_settings.md, "Thread count"): the limit changes the speed, never
# the image. A fixed-sample CPU render at --threads 1 and 2, and with
# PRISM_THREADS, equals the default render bit for bit.
# -DPRISMRT=<exe> -DSCENE=<scene> -DCAMERA="<camera arguments>" -DOUTPUT=<dir>
# -DCOMPARE=<prism_compare_images>
separate_arguments(camera NATIVE_COMMAND "${CAMERA}")
set(common --scene "${SCENE}" ${camera} --width 64 --height 48 --spp 8 --adaptive-threshold 0 --seed 1
           --device cpu --no-progress)
file(REMOVE_RECURSE "${OUTPUT}")
function(render name)
    execute_process(COMMAND "${PRISMRT}" ${common} ${ARGN} --output "${OUTPUT}/${name}.exr"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0 OR NOT EXISTS "${OUTPUT}/${name}.exr")
        message(FATAL_ERROR "the ${name} run exited ${result}:\n${out}\n${err}")
    endif()
endfunction()
render(default)
render(one --threads 1)
render(two --threads 2)
set(ENV{PRISM_THREADS} 3)
render(env)
render(flag_over_env --threads 1)
unset(ENV{PRISM_THREADS})
foreach(name one two env flag_over_env)
    execute_process(COMMAND "${COMPARE}" "${OUTPUT}/default.exr" "${OUTPUT}/${name}.exr" --exact
        RESULT_VARIABLE same OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT same EQUAL 0)
        message(FATAL_ERROR "the ${name} image differs from the default's:\n${out}\n${err}")
    endif()
endforeach()
# A bad value is an error.
execute_process(COMMAND "${PRISMRT}" ${common} --threads 0 --output "${OUTPUT}/bad.exr"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(result EQUAL 0)
    message(FATAL_ERROR "--threads 0 must fail")
endif()
