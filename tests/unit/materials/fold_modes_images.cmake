# prism_fold_modes_images_<name>: folding class parameters (PRISM_MDL_FOLD=f, fc, i) bakes constants into the
# program and must not change the image of the class-compiled program (PRISM_MDL_COMPILE_MODE=class). Renders
# on the CPU and compares each folded render with the class render (prism_compare_images, a rounding-level
# tolerance). Scene data lookups name their primvars with string parameters, which must stay constants.
# -DPRISMRT=<exe> -DCOMPARE=<prism_compare_images> -DSCENE=<scene> -DOUTPUT=<dir>
# [-DCAMERA=/World/Camera] [-DWIDTH=64] [-DHEIGHT=64] [-DSPP=8] [-DTOLERANCE=1e-4]
file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}")
foreach(option CAMERA:/World/Camera WIDTH:64 HEIGHT:64 SPP:8 TOLERANCE:1e-4)
    string(REPLACE ":" ";" pair "${option}")
    list(GET pair 0 key)
    list(GET pair 1 default)
    if(NOT DEFINED ${key})
        set(${key} "${default}")
    endif()
endforeach()

function(render name fold)
    set(env "PRISM_CACHE_DIR=${OUTPUT}/cache_${name}" "PRISM_MDL_COMPILE_MODE=class")
    if(fold)
        list(APPEND env "PRISM_MDL_FOLD=${fold}")
    else()
        list(APPEND env "--unset=PRISM_MDL_FOLD")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env ${env}
            "${PRISMRT}" --scene "${SCENE}" --camera "${CAMERA}" --width ${WIDTH} --height ${HEIGHT} --spp ${SPP}
            --device cpu --adaptive-threshold 0 --seed 1 --denoise none --no-progress
            --output "${OUTPUT}/${name}.exr"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${name}: PrismRT exited ${result}:\n${out}\n${err}")
    endif()
    if(fold AND NOT "${out}\n${err}" MATCHES "Folded [0-9]+ of [0-9]+ class parameters")
        message(FATAL_ERROR "${name}: no folded compile reported:\n${err}")
    endif()
endfunction()

render(class "")
foreach(fold f fc i)
    render(${fold} ${fold})
    execute_process(COMMAND "${COMPARE}" "${OUTPUT}/class.exr" "${OUTPUT}/${fold}.exr"
            --tolerance ${TOLERANCE} --mean-tolerance ${TOLERANCE}
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "PRISM_MDL_FOLD=${fold} changed the image:\n${out}${err}")
    endif()
    message(STATUS "${fold}: ${out}")
endforeach()
