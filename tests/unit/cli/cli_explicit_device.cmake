# A device named by --device or PRISM_DEVICE that cannot be created stops the CLI with an error
# and no image; auto warns and renders on the CPU.
# -DPRISMRT=<exe> -DSCENE=<usda> -DOUTPUT=<exr>
set(ENV{PRISM_DISABLE_VULKAN} 1)
set(ENV{PRISM_DISABLE_METAL} 1)
foreach(how flag variable auto)
    file(REMOVE "${OUTPUT}")
    unset(ENV{PRISM_DEVICE})
    set(device)
    if(how STREQUAL "flag")
        set(device --device metal)
    elseif(how STREQUAL "variable")
        set(ENV{PRISM_DEVICE} metal)
    endif()
    execute_process(
        COMMAND "${PRISMRT}" --scene "${SCENE}" --camera /World/Camera --width 16 --height 16 --spp 1
                --adaptive-threshold 0 --denoise none ${device} --output "${OUTPUT}"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(how STREQUAL "auto")
        if(NOT result EQUAL 0 OR NOT EXISTS "${OUTPUT}" OR NOT "${out}${err}" MATCHES "using the CPU device")
            message(FATAL_ERROR "auto must warn and render on the CPU (${result}):\n${out}\n${err}")
        endif()
        string(REGEX MATCHALL "using the CPU device" warnings "${out}${err}")
        list(LENGTH warnings count)
        if(NOT count EQUAL 1)
            message(FATAL_ERROR "the fallback is reported ${count} times:\n${out}\n${err}")
        endif()
        # The standard log sink adds the "PrismRT: " prefix; the message itself carries none.
        if(NOT "${out}${err}" MATCHES "(^|\n)PrismRT: no GPU device available \\(" OR "${out}${err}" MATCHES "PrismRT: PrismRT:")
            message(FATAL_ERROR "the fallback warning must carry one \"PrismRT: \" prefix:\n${out}\n${err}")
        endif()
    elseif(result EQUAL 0 OR EXISTS "${OUTPUT}" OR NOT err MATCHES "the metal device was requested: no GPU device available \\(metal: ")
        message(FATAL_ERROR "${how}: a missing device must stop the CLI with an error (${result}):\n${out}\n${err}")
    endif()
endforeach()
