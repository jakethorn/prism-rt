# The [PrismProfile] line is opt-in: absent by default, printed with --profile or
# PRISM_PROFILE=1.
# -DPRISMRT=<exe> -DSCENE=<scene> -DCAMERA="<camera arguments>" -DOUTPUT=<dir>
separate_arguments(camera NATIVE_COMMAND "${CAMERA}")
set(common --scene "${SCENE}" ${camera} --width 32 --height 24 --spp 2 --adaptive-threshold 0 --seed 1
           --device cpu --no-progress --no-banner)
file(REMOVE_RECURSE "${OUTPUT}")
unset(ENV{PRISM_PROFILE})
function(render name expect)
    execute_process(COMMAND "${PRISMRT}" ${common} ${ARGN} --output "${OUTPUT}/${name}.exr"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "the ${name} run exited ${result}:\n${out}\n${err}")
    endif()
    string(FIND "${out}" "[PrismProfile] {" at)
    if(expect AND at EQUAL -1)
        message(FATAL_ERROR "the ${name} run printed no [PrismProfile] line:\n${out}")
    elseif(NOT expect AND NOT at EQUAL -1)
        message(FATAL_ERROR "the ${name} run printed a [PrismProfile] line:\n${out}")
    endif()
endfunction()
render(default FALSE)
render(flag TRUE --profile)
set(ENV{PRISM_PROFILE} 1)
render(env TRUE)
unset(ENV{PRISM_PROFILE})
